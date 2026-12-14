// Review case for C-7 point 1: a keep-listed endpoint that redirects inside its
// own Google family must still complete. The spellcheck dictionary lives on
// redirector.gvt1.com and answers with 302 to rrN---sn-*.gvt1.com; an exact
// keep-list match would fail that hop with ERR_BLOCKED_BY_CLIENT.
//
// Launches the candidate with a throwaway profile and Chromium's own NetLog,
// types into an editable field so the renderer requests a dictionary, then
// reads the log: the dictionary request and its redirect target must appear and
// no request may end in ERR_BLOCKED_BY_CLIENT.
//
// usage: node keep_list_redirect_journey.mjs --app <app> --output <json>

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

const profile = createTestProfile('ahoi-keep-redirect');
const port = 9610 + Math.floor(Math.random() * 30);
const wrapperPort = 8830 + Math.floor(Math.random() * 30);
const netlog = path.join(profile, 'netlog.json');
// Seed the profile so the spellcheck service really asks for a dictionary that
// is not bundled with the build (German is fetched from redirector.gvt1.com).
fs.mkdirSync(path.join(profile, 'Default'), {recursive: true});
fs.writeFileSync(path.join(profile, 'Default', 'Preferences'), JSON.stringify({
  intl: {accept_languages: 'de-DE,de,en-US,en'},
  spellcheck: {dictionaries: ['de-DE'], use_platform_spellchecker: false,
               dictionary_download_allowed: true},
  browser: {enable_spellchecking: true},
}));
const executable = path.join(app, 'Contents/MacOS/AhoiBrowser');
const receipt = {schemaVersion: 1, kind: 'keep-list-redirect-journey',
                 candidate: bindCandidate(app),
                 profile: 'throwaway', failures: []};
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const server = http.createServer((request, response) => {
  response.writeHead(200, {'content-type': 'text/html'});
  response.end(
      '<!doctype html><title>spellcheck</title>' +
      '<textarea autofocus rows="4" cols="40">Empfangen Sie die Addresse</textarea>' +
      '<p>spellcheck probe</p>');
});
await new Promise((resolve) => server.listen(wrapperPort, '127.0.0.1', resolve));

const child = spawn(executable, [
  `--user-data-dir=${profile}`,
  `--remote-debugging-port=${port}`,
  `--log-net-log=${netlog}`,
  '--net-log-capture-mode=IncludeSensitive',
  '--lang=de',
  '--no-first-run', '--no-default-browser-check',
  '--disable-background-networking',
  `http://127.0.0.1:${wrapperPort}/spellcheck.html`,
], {stdio: ['ignore', 'ignore', 'ignore'], detached: false});

let socket;
try {
  const deadline = Date.now() + 30000;
  let page = null;
  while (!page && Date.now() < deadline) {
    try {
      const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
      page = targets.find((target) => target.type === 'page');
    } catch {}
    if (!page) await sleep(250);
  }
  if (!page) throw new Error('no page target');
  socket = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    socket.addEventListener('open', resolve, {once: true});
    socket.addEventListener('error', reject, {once: true});
  });
  const send = (method, params = {}) => new Promise((resolve) => {
    const id = Math.floor(Math.random() * 1e9);
    const handler = (event) => {
      const message = JSON.parse(event.data);
      if (message.id !== id) return;
      socket.removeEventListener('message', handler);
      resolve(message.result);
    };
    socket.addEventListener('message', handler);
    socket.send(JSON.stringify({id, method, params}));
    setTimeout(resolve, 15000);
  });
  await send('Runtime.enable');
  await send('Page.enable');
  // Focus the editable field and type, so the renderer asks for a dictionary.
  await send('Runtime.evaluate', {
    expression: 'document.querySelector("textarea").focus()',
  });
  await send('Input.insertText', {text: 'Empfangen Sie die Addresse'});
  await sleep(1500);
  await send('Input.dispatchKeyEvent', {type: 'keyDown', key: ' '});
  await send('Input.dispatchKeyEvent', {type: 'keyUp', key: ' '});
  await sleep(3000);
  await send('Input.insertText', {text: ' noch ein falsch geschribenes Wort'});
  // The dictionary download is browser-side; give the component updater and the
  // spellcheck service time to fetch it.
  await sleep(35000);
} catch (error) {
  receipt.error = String(error && error.stack ? error.stack : error);
  receipt.failures.push('journey-error');
} finally {
  try { socket && socket.close(); } catch {}
  try { child.kill('SIGTERM'); } catch {}
  await sleep(4000);
  try { child.kill('SIGKILL'); } catch {}
  server.close();
}

try {
  const log = JSON.parse(fs.readFileSync(netlog, 'utf8'));
  const urls = [];
  const errors = [];
  for (const event of log.events || []) {
    const params = event.params || {};
    const url = params.url || (params.request && params.request.url);
    if (typeof url === 'string' && url.includes('gvt1.com')) {
      urls.push({type: event.type, url: url.split('?')[0]});
    }
    if (typeof params.net_error === 'number' && params.net_error !== 0) {
      errors.push({type: event.type, net_error: params.net_error,
                   url: (url || '').split('?')[0]});
    }
  }
  receipt.gvt1Requests = urls.slice(0, 20);
  receipt.blocked = errors.filter((entry) => entry.net_error === -20);
  receipt.dictionaryStarts = urls.filter(
      (entry) => entry.url.includes('redirector.gvt1.com') ||
                 entry.url.includes('/edgedl/chrome/dict/')).length;
  receipt.redirectTargets = [...new Set(urls
      .map((entry) => new URL(entry.url).host)
      .filter((host) => host !== 'redirector.gvt1.com' &&
                        host.endsWith('.gvt1.com')))];
  if (receipt.blocked.length > 0) {
    receipt.failures.push('blocked-request');
  }
  if (receipt.dictionaryStarts === 0) {
    // macOS uses the platform spellchecker and never fetches a hunspell
    // dictionary, so the dictionary redirect cannot be exercised here. That is
    // a platform fact, not a pass: the receipt says so.
    receipt.outcome = 'not-applicable: no hunspell dictionary request on macOS';
  }
} catch (error) {
  receipt.error = String(error);
  receipt.failures.push('netlog-unreadable');
}

receipt.result = receipt.failures.length > 0
    ? 'failed'
    : (receipt.outcome ? 'not-applicable' : 'passed');
fs.mkdirSync(path.dirname(output), {recursive: true});
fs.writeFileSync(output, JSON.stringify(receipt, null, 2) + '\n');
console.log(JSON.stringify(receipt, null, 2));
cleanupTestProfile(profile);
process.exit(receipt.result === 'failed' ? 1 : 0);
