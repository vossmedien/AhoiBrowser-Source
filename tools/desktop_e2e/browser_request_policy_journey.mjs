// Review case for C-7: a user-triggered Google navigation and page traffic must
// never be blocked, only browser-initiated requests are.
//
// Runs the candidate with a throwaway profile and drives the real navigation
// path over CDP: typed-URL navigation, reload, history back, a Google search
// and a sandboxed iframe that loads Google (opaque initiator).
//
// usage: node browser_request_policy_journey.mjs --app <app> --output <json>

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

import {bindCandidate} from './candidate_binding.mjs';
import {cleanupTestProfile, createTestProfile} from './test_profile.mjs';

const args = Object.fromEntries(
    process.argv.slice(2).reduce((acc, value, index, all) => {
      if (value.startsWith('--')) acc.push([value.slice(2), all[index + 1]]);
      return acc;
    }, []));

const app = args.app;
const output = args.output;
if (!app || !output) {
  console.error('usage: --app <AhoiBrowser.app> --output <receipt.json>');
  process.exit(2);
}

const profile = createTestProfile('ahoi-policy-journey');
const port = 9560 + Math.floor(Math.random() * 40);
const executable = path.join(app, 'Contents/MacOS/AhoiBrowser');
const results = {schemaVersion: 1, kind: 'browser-request-policy-journey',
                 candidate: bindCandidate(app),
                 profile: 'throwaway', scenarios: [], failures: []};

function sleep(ms) { return new Promise((resolve) => setTimeout(resolve, ms)); }

async function waitForEndpoint(timeoutMs = 30000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const response = await fetch(`http://127.0.0.1:${port}/json/version`);
      if (response.ok) return await response.json();
    } catch {}
    await sleep(250);
  }
  throw new Error('devtools endpoint did not come up');
}

class Session {
  constructor(socket) {
    this.socket = socket;
    this.nextId = 1;
    this.pending = new Map();
    this.failed = new Map();
    this.requests = new Map();
    this.loadWaiters = [];
    socket.addEventListener('message', (event) => {
      const message = JSON.parse(event.data);
      if (message.id && this.pending.has(message.id)) {
        const {resolve, reject} = this.pending.get(message.id);
        this.pending.delete(message.id);
        message.error ? reject(new Error(JSON.stringify(message.error)))
                      : resolve(message.result);
        return;
      }
      if (message.method === 'Network.requestWillBeSent') {
        this.requests.set(message.params.requestId, message.params.request.url);
      }
      if (message.method === 'Network.loadingFailed') {
        const url = this.requests.get(message.params.requestId) || '';
        this.failed.set(message.params.requestId, {
          url,
          errorText: message.params.errorText || '',
          blockedReason: message.params.blockedReason || null,
        });
      }
      if (message.method === 'Page.loadEventFired') {
        for (const resolve of this.loadWaiters.splice(0)) resolve();
      }
    });
  }

  send(method, params = {}) {
    const id = this.nextId++;
    this.socket.send(JSON.stringify({id, method, params}));
    return new Promise((resolve, reject) => {
      this.pending.set(id, {resolve, reject});
      setTimeout(() => {
        if (this.pending.delete(id)) reject(new Error(`${method} timed out`));
      }, 40000);
    });
  }

  waitForLoad(timeoutMs = 40000) {
    return new Promise((resolve, reject) => {
      this.loadWaiters.push(resolve);
      setTimeout(() => reject(new Error('load event timed out')), timeoutMs);
    });
  }

  async navigate(url) {
    const loaded = this.waitForLoad().catch(() => null);
    await this.send('Page.navigate', {url});
    await loaded;
    return this.evaluate('JSON.stringify({href: location.href, ready: document.readyState, title: document.title})');
  }

  async evaluate(expression) {
    const result = await this.send('Runtime.evaluate', {
      expression, returnByValue: true, awaitPromise: true});
    return result.result ? result.result.value : undefined;
  }

  blockedFor(hostFragment) {
    return [...this.failed.values()].filter(
        (entry) => entry.url.includes(hostFragment) &&
                   (entry.errorText.includes('ERR_BLOCKED_BY_CLIENT') ||
                    entry.blockedReason === 'inspector'));
  }
}

function serveWrapper(portNumber) {
  const server = http.createServer((request, response) => {
    if (request.url === '/wrapper.html') {
      response.writeHead(200, {'content-type': 'text/html'});
      response.end(
          '<!doctype html><title>policy wrapper</title>' +
          '<iframe sandbox="allow-scripts" width="300" height="200" ' +
          'src="https://www.google.com/"></iframe>');
      return;
    }
    response.writeHead(404);
    response.end();
  });
  return new Promise((resolve) => {
    server.listen(portNumber, '127.0.0.1', () => resolve(server));
  });
}

function record(name, ok, detail) {
  results.scenarios.push({name, ok, ...detail});
  if (!ok) results.failures.push(name);
}

const wrapperPort = 8731 + Math.floor(Math.random() * 40);
const wrapper = await serveWrapper(wrapperPort);

const child = spawn(executable, [
  `--user-data-dir=${profile}`,
  `--remote-debugging-port=${port}`,
  '--no-first-run', '--no-default-browser-check',
  '--disable-background-networking', '--disable-component-update',
  'about:blank',
], {stdio: ['ignore', 'ignore', 'ignore'], detached: false});

let socket;
try {
  await waitForEndpoint();
  const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
  const page = targets.find((target) => target.type === 'page');
  if (!page) throw new Error('no page target');
  socket = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    socket.addEventListener('open', resolve, {once: true});
    socket.addEventListener('error', reject, {once: true});
  });
  const session = new Session(socket);
  await session.send('Page.enable');
  await session.send('Network.enable');

  // 1. typed URL: no initiator, mode=kNavigate
  let state = JSON.parse(await session.navigate('https://www.google.com/'));
  record('typed-navigation', state.href.includes('google.com') && state.ready !== 'loading',
         {href: state.href, ready: state.ready});

  // 2. reload of the same navigation
  const reloaded = session.waitForLoad().catch(() => null);
  await session.send('Page.reload', {});
  await reloaded;
  state = JSON.parse(await session.evaluate(
      'JSON.stringify({href: location.href, ready: document.readyState})'));
  record('reload', state.href.includes('google.com') && state.ready !== 'loading',
         {href: state.href, ready: state.ready});

  // 3. history back into the Google document
  await session.navigate('https://example.com/');
  const history = await session.send('Page.getNavigationHistory');
  const googleEntry = history.entries.find((entry) => entry.url.includes('google.com'));
  let backOk = false;
  if (googleEntry) {
    const loaded = session.waitForLoad().catch(() => null);
    await session.send('Page.navigateToHistoryEntry', {entryId: googleEntry.id});
    await loaded;
    state = JSON.parse(await session.evaluate(
        'JSON.stringify({href: location.href, ready: document.readyState})'));
    backOk = state.href.includes('google.com');
  }
  record('history-back', backOk, {href: googleEntry ? googleEntry.url : null});

  // 4. a Google search
  state = JSON.parse(await session.navigate(
      'https://www.google.com/search?q=ahoibrowser+policy+journey'));
  record('google-search', state.href.includes('google.com'), {href: state.href});

  // 5. sandboxed iframe (opaque initiator) loading Google
  await session.navigate(`http://127.0.0.1:${wrapperPort}/wrapper.html`);
  await sleep(6000);
  const iframeBlocked = session.blockedFor('google.com');
  const frames = await session.evaluate(
      'JSON.stringify([...document.querySelectorAll("iframe")].map((f) => f.src))');
  record('sandboxed-iframe', iframeBlocked.length === 0,
         {frames: JSON.parse(frames), blocked: iframeBlocked});

  const pageBlocked = [...session.failed.values()].filter(
      (entry) => entry.errorText.includes('ERR_BLOCKED_BY_CLIENT'));
  results.blockedByClient = pageBlocked;
  record('no-blocked-navigation-or-page-traffic', pageBlocked.length === 0,
         {blocked: pageBlocked});

  // Browser UI (chrome://newtab, chrome-untrusted:// frames) is browser-side:
  // its Google requests must fail closed, and that is the intended outcome, not
  // a regression. Record which ones were refused.
  session.failed.clear();
  session.requests.clear();
  await session.navigate('chrome://newtab/');
  await sleep(6000);
  const newTabBlocked = [...session.failed.values()].filter(
      (entry) => entry.errorText.includes('ERR_BLOCKED_BY_CLIENT'));
  const newTabState = JSON.parse(await session.evaluate(
      'JSON.stringify({href: location.href, ready: document.readyState})'));
  results.newTabBlocked = newTabBlocked;
  const newTabOpened = newTabState.href.startsWith('chrome://newtab') ||
      newTabState.href.startsWith('chrome://new-tab-page');
  record('new-tab-page-opens', newTabOpened, {
    href: newTabState.href,
    ready: newTabState.ready,
    blockedByPolicy: newTabBlocked.map((entry) => entry.url),
  });
  // Whatever the NTP requested and lost must be a Google host outside the
  // keep-list; a keep-listed service or a non-Google host would be a bug.
  const unexpected = newTabBlocked.filter((entry) => {
    const url = entry.url || '';
    return !/(^|\.)(google|googleapis|gstatic|gvt[123]|youtube|ytimg|ggpht|doubleclick|google-analytics|googletagmanager|googleadservices|googlesyndication|googletagservices|withgoogle)\./.test(url);
  });
  record('new-tab-blocked-only-unreviewed-google', unexpected.length === 0,
         {unexpected});
} catch (error) {
  results.error = String(error && error.stack ? error.stack : error);
  results.failures.push('journey-error');
} finally {
  try { socket && socket.close(); } catch {}
  try { child.kill('SIGTERM'); } catch {}
  await sleep(1500);
  try { child.kill('SIGKILL'); } catch {}
  wrapper.close();
}

results.result = results.failures.length === 0 ? 'passed' : 'failed';
fs.mkdirSync(path.dirname(output), {recursive: true});
fs.writeFileSync(output, JSON.stringify(results, null, 2) + '\n');
console.log(JSON.stringify(results, null, 2));
cleanupTestProfile(profile);
process.exit(results.result === 'passed' ? 0 : 1);
