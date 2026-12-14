#!/usr/bin/env node
// Raw ACP/1 probe for the criteria that the MCP bridge cannot express: the
// protocol's own error answers (AC-04) and parameter fuzzing (AC-56).
//
//   node tools/ahoi-mcp/scripts/protocol-probe.mjs --socket <control.sock> \
//       --token-file <file> [--iterations 10000] [--out <dir>]
//
// With --review <downloadFolder> it runs the acceptance of the review packages
// instead. It needs a token with all scopes on a disposable profile whose
// download folder is that directory, because it writes and refuses files there.
//
// The bridge validates and normalises before it talks to the socket, so a
// malformed frame or an unknown method never reaches the browser through it.
// This script speaks NDJSON to the socket directly and records one evidence
// line per criterion.
import { spawn } from 'node:child_process';
import { randomUUID } from 'node:crypto';
import { createServer } from 'node:http';
import { createConnection } from 'node:net';
import {
  existsSync, mkdirSync, readFileSync, statSync, symlinkSync, writeFileSync,
} from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import process from 'node:process';

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const index = args.indexOf(`--${name}`);
  return index >= 0 && args[index + 1] ? args[index + 1] : fallback;
};
const socketPath = option('socket', process.env.AHOI_CONTROL_SOCKET);
const tokenFile = option('token-file');
const outDir = path.resolve(option('out', 'artifacts/tests/control-probe'));
const iterations = Number(option('iterations', '10000'));
if (!socketPath || !tokenFile) {
  console.error('usage: protocol-probe.mjs --socket <path> --token-file <path>');
  process.exit(2);
}
mkdirSync(outDir, { recursive: true });
const token = readFileSync(tokenFile, 'utf8').trim();
// Optional scope-limited tokens: the boundary checks below need a token that
// is valid but lacks the scope of the tool they call.
const readTokenFile = option('read-token-file');
const controlTokenFile = option('control-token-file');
const readOnlyToken = readTokenFile
    ? readFileSync(readTokenFile, 'utf8').trim()
    : null;
const controlToken = controlTokenFile
    ? readFileSync(controlTokenFile, 'utf8').trim()
    : null;

const results = [];
const record = (ac, name, passed, observed) => {
  results.push({ ac, name, passed, observed });
  console.log(`${passed ? 'PASS' : 'FAIL'}  ${ac.padEnd(7)} ${name}  ` +
              `${JSON.stringify(observed)}`);
};

/** One connection with a line-oriented reader and a promise per request id. */
class Connection {
  constructor() {
    this.socket = createConnection(socketPath);
    this.socket.setEncoding('utf8');
    this.pending = new Map();
    this.nextId = 1;
    this.buffer = '';
    this.closed = false;
    this.socket.on('data', (chunk) => this.#onData(chunk));
    this.socket.on('error', () => {});
    this.socket.on('close', () => {
      this.closed = true;
      for (const entry of this.pending.values()) entry.resolve(null);
      this.pending.clear();
    });
  }

  ready() {
    if (this.closed) return Promise.reject(new Error('socket closed'));
    return new Promise((resolve, reject) => {
      this.socket.once('connect', resolve);
      this.socket.once('error', reject);
    });
  }

  #onData(chunk) {
    this.buffer += chunk;
    let index = this.buffer.indexOf('\n');
    while (index >= 0) {
      const line = this.buffer.slice(0, index);
      this.buffer = this.buffer.slice(index + 1);
      if (line.trim()) {
        let message = null;
        try {
          message = JSON.parse(line);
        } catch {
          message = null;
        }
        if (message && message.id != null) {
          const entry = this.pending.get(String(message.id));
          if (entry) {
            this.pending.delete(String(message.id));
            entry.resolve(message);
          }
        }
      }
      index = this.buffer.indexOf('\n');
    }
  }

  sendRaw(text) {
    this.socket.write(text);
  }

  request(method, params = {}, { requestId = null, timeoutMs = 20000 } = {}) {
    const id = this.nextId++;
    return new Promise((resolve) => {
      const timer = setTimeout(() => {
        this.pending.delete(String(id));
        resolve(null);
      }, timeoutMs);
      this.pending.set(String(id), {
        resolve: (message) => {
          clearTimeout(timer);
          resolve(message);
        },
      });
      const envelope = { jsonrpc: '2.0', id, method, params };
      if (requestId) envelope.request_id = requestId;
      this.socket.write(`${JSON.stringify(envelope)}\n`);
    });
  }

  close() {
    this.socket.destroy();
  }
}

const code = (message) => message?.error?.code ?? null;
// Mutations answer `changed`, reads `result`; `revision` sits beside them.
const revisionOf = (message) =>
    message?.revision ?? message?.changed?.revision ??
    message?.result?.revision ?? null;

const main = async () => {
  // AC-04: an unknown method is refused by name, not by closing the socket.
  const unknown = new Connection();
  await unknown.ready();
  await unknown.request('session.hello', { token, client: 'probe' });
  const unknownAnswer = await unknown.request('ahoi.no_such_method', {});
  record('AC-04a', 'unknown method answers method_not_found',
         code(unknownAnswer) === 'method_not_found',
         { code: code(unknownAnswer), closed: unknown.closed });

  // AC-04: broken JSON is a parse error and leaves the connection usable.
  unknown.sendRaw('{"jsonrpc":"2.0","id":9001,\n');
  const parseAnswer = await new Promise((resolve) => {
    const timer = setTimeout(() => resolve(null), 5000);
    const onData = (chunk) => {
      for (const line of String(chunk).split('\n')) {
        if (!line.trim()) continue;
        let message = null;
        try {
          message = JSON.parse(line);
        } catch {
          continue;
        }
        if (message.id === 9001 || message.error?.code === 'parse_error') {
          clearTimeout(timer);
          unknown.socket.off('data', onData);
          resolve(message);
          return;
        }
      }
    };
    unknown.socket.on('data', onData);
  });
  const stillAlive = await unknown.request('window.list', {});
  record('AC-04b', 'broken JSON answers parse_error and keeps the connection',
         code(parseAnswer) === 'parse_error' && Boolean(stillAlive),
         { code: code(parseAnswer), usableAfter: Boolean(stillAlive) });

  // AC-04: a frame above 4 MiB is refused before it is parsed.
  unknown.sendRaw(`${JSON.stringify({
    jsonrpc: '2.0', id: 9002, method: 'window.list',
    params: { padding: 'x'.repeat(4 * 1024 * 1024 + 1024) },
  })}\n`);
  const oversized = await new Promise((resolve) => {
    const timer = setTimeout(() => resolve(null), 20000);
    const onData = (chunk) => {
      for (const line of String(chunk).split('\n')) {
        if (!line.trim()) continue;
        let message = null;
        try {
          message = JSON.parse(line);
        } catch {
          continue;
        }
        if (message.id === 9002 || message.error?.code === 'message_too_large') {
          clearTimeout(timer);
          unknown.socket.off('data', onData);
          resolve(message);
          return;
        }
      }
    };
    unknown.socket.on('data', onData);
  });
  record('AC-04c', 'a frame above 4 MiB answers message_too_large',
         code(oversized) === 'message_too_large',
         { code: code(oversized), closed: unknown.closed });
  unknown.close();

  // AC-02: a wrong token is refused with `unauthorized` and the connection
  // ends promptly.
  const wrong = new Connection();
  await wrong.ready();
  const wrongStarted = Date.now();
  const wrongAnswer = await wrong.request('session.hello',
                                          { token: 'wrong-' + token, client: 'probe' });
  const wrongClosed = await new Promise((resolve) => {
    if (wrong.closed) return resolve(true);
    const timer = setTimeout(() => resolve(false), 5000);
    wrong.socket.once('close', () => { clearTimeout(timer); resolve(true); });
  });
  record('AC-02', 'a wrong token answers unauthorized and closes the connection',
         code(wrongAnswer) === 'unauthorized' && wrongClosed &&
             Date.now() - wrongStarted < 1000,
         { code: code(wrongAnswer), closed: wrongClosed,
           elapsedMs: Date.now() - wrongStarted });
  wrong.close();

  if (readOnlyToken || controlToken) {
    // AC-06: the same request_id replays the first answer, revision included,
    // and does not apply the mutation a second time.
    const idem = new Connection();
    await idem.ready();
    await idem.request('session.hello', { token, client: 'probe-idem' });
    const windows = await idem.request('window.list', {});
    const windowId = windows?.result?.windows?.[0]?.id;
    const workspaces = await idem.request('workspace.list', { windowId });
    const workspaceId = workspaces?.result?.workspaces?.[0]?.id;
    const requestId = `probe-idem-${Date.now()}`;
    const first = await idem.request(
        'workspace.rename',
        { windowId, workspaceId, name: 'Idempotent A' }, { requestId });
    const second = await idem.request(
        'workspace.rename',
        { windowId, workspaceId, name: 'Idempotent B' }, { requestId });
    const after = await idem.request('workspace.list', { windowId });
    const name = (after?.result?.workspaces ?? [])
        .find((entry) => entry.id === workspaceId)?.name;
    record('AC-06', 'the same request_id replays one revision and one effect',
           Boolean(revisionOf(first)) &&
               revisionOf(second) === revisionOf(first) &&
               name === 'Idempotent A',
           { firstRevision: revisionOf(first), secondRevision: revisionOf(second),
             name, firstCode: code(first), secondCode: code(second) });
    idem.close();
  }

  if (readOnlyToken) {
    // AC-07: a private window is listed with `is_private` for a token that has
    // `read_private`, and does not appear at all for one that lacks it.
    const owner = new Connection();
    await owner.ready();
    await owner.request('session.hello', { token, client: 'probe-owner' });
    const privateWindow = await owner.request('window.create',
                                             { incognito: true });
    const privateId = privateWindow?.changed?.windowId ??
        privateWindow?.result?.windowId;
    const ownerList = await owner.request('window.list', {});
    const limited = new Connection();
    await limited.ready();
    await limited.request('session.hello', { token: readOnlyToken,
                                             client: 'probe-read' });
    const limitedList = await limited.request('window.list', {});
    const ownerSees = (ownerList?.result?.windows ?? [])
        .some((entry) => entry.isPrivate === true);
    const limitedSees = (limitedList?.result?.windows ?? [])
        .some((entry) => entry.id === privateId || entry.isPrivate === true);
    record('AC-07', 'private windows need read_private; others see none',
           Boolean(privateId) && ownerSees && !limitedSees,
           { privateWindow: Boolean(privateId), createCode: code(privateWindow),
             createMessage: privateWindow?.error?.message ?? null,
             ownerSees, limitedSees,
             limitedCount: (limitedList?.result?.windows ?? []).length });
    if (privateId) {
      await owner.request('window.close', { windowId: privateId });
    }
    owner.close();
    limited.close();
  }

  if (readOnlyToken) {
    // AC-11: a token with read_structure alone is refused by every mutating
    // tool it calls, with `scope_denied` and no state change.
    const limited = new Connection();
    await limited.ready();
    await limited.request('session.hello', { token: readOnlyToken,
                                             client: 'probe-read' });
    const windows = await limited.request('window.list', {});
    const windowId = windows?.result?.windows?.[0]?.id;
    const workspaces = await limited.request('workspace.list', { windowId });
    const workspaceId = workspaces?.result?.workspaces?.[0]?.id;
    const mutations = [
      ['workspace.rename', { windowId, workspaceId, name: 'Denied' }],
      ['workspace.delete', { windowId, workspaceId, confirm: true }],
      ['tab.open', { url: 'https://example.com/', workspaceId }],
      ['settings.set', { key: 'ahoi.privacy.global_mode', value: 'standard' }],
      ['extension.disable', { extensionId: 'fkgkibajhfbepljeaefdnfnegdcjomkh' }],
      ['window.create', {}],
      ['app.activate', {}],
    ];
    const codes = {};
    for (const [method, params] of mutations) {
      const answer = await limited.request(method, params);
      codes[method] = code(answer);
    }
    const allDenied = Object.values(codes).every((entry) => entry === 'scope_denied');
    record('AC-11', 'a read-only token is refused by every mutating tool',
           allDenied, { codes });
    limited.close();
  }

  if (controlToken) {
    // AC-23/AC-41: `control` covers workspace.rename but not workspace.delete
    // (manage) or extension.* (admin).
    const scoped = new Connection();
    await scoped.ready();
    await scoped.request('session.hello', { token: controlToken,
                                            client: 'probe-control' });
    const windows = await scoped.request('window.list', {});
    const windowId = windows?.result?.windows?.[0]?.id;
    const workspaces = await scoped.request('workspace.list', { windowId });
    const workspaceId = workspaces?.result?.workspaces?.[0]?.id;
    const rename = await scoped.request(
        'workspace.rename', { windowId, workspaceId, name: 'Control Allowed' });
    const remove = await scoped.request(
        'workspace.delete', { windowId, workspaceId, confirm: true });
    record('AC-23', 'control renames a workspace; delete needs manage',
           Boolean(revisionOf(rename)) && code(remove) === 'scope_denied',
           { renameRevision: revisionOf(rename), renameCode: code(rename),
             deleteCode: code(remove) });
    // extension.list is a read tool (read_structure); the admin-scoped
    // operations are the ones a control token must not reach.
    const enable = await scoped.request(
        'extension.enable', { extensionId: 'fkgkibajhfbepljeaefdnfnegdcjomkh' });
    const install = await scoped.request(
        'extension.install', { source: 'verified_ubo_classic', confirm: true });
    const uninstall = await scoped.request(
        'extension.uninstall', { extensionId: 'fkgkibajhfbepljeaefdnfnegdcjomkh',
                                 confirm: true });
    record('AC-41', 'admin-scoped extension.* needs admin, not control',
           [enable, install, uninstall].every(
               (answer) => code(answer) === 'scope_denied'),
           { enable: code(enable), install: code(install),
             uninstall: code(uninstall) });
    scoped.close();
  }

  // AC-56: random parameters must not crash the browser. Every iteration is a
  // read-only call with junk of the wrong shape; the server has to answer or
  // refuse, never die.
  const fuzz = new Connection();
  await fuzz.ready();
  await fuzz.request('session.hello', { token, client: 'probe-fuzz' });
  const reads = ['window.list', 'workspace.list', 'tab.list', 'app.info',
                 'session.list', 'download.list', 'settings.get', 'privacy.mode'];
  const junk = () => {
    const kind = Math.floor(Math.random() * 6);
    if (kind === 0) return {};
    if (kind === 1) return { windowId: 'nope-' + Math.random() };
    if (kind === 2) return { tabId: 42, workspaceId: null };
    if (kind === 3) return { key: 'x'.repeat(4096) };
    if (kind === 4) return { limit: -1, query: ['not', 'a', 'string'] };
    return { mode: 'nonsense', confirm: 'yes' };
  };
  let answered = 0;
  for (let index = 0; index < iterations; index += 1) {
    const method = reads[Math.floor(Math.random() * reads.length)];
    const message = await fuzz.request(method, junk());
    if (message) answered += 1;
  }
  const aliveAfterFuzz = await fuzz.request('window.list', {});
  fuzz.close();
  record('AC-56', `${iterations} random calls leave the browser answering`,
         answered === iterations && Boolean(aliveAfterFuzz),
         { answered, iterations, aliveAfterFuzz: Boolean(aliveAfterFuzz) });
};

// The pages the review acceptance drives, on a local server of this process.
const startFixtures = () => new Promise((resolve) => {
  const page = (body) => `<!doctype html><title>Probe</title><body>${body}`;
  const server = createServer((request, response) => {
    if (request.url === '/redirect') {
      response.writeHead(302, { Location: '/target' });
      response.end();
    } else if (request.url === '/slow-download') {
      response.writeHead(200, {
        'Content-Type': 'application/octet-stream',
        'Content-Disposition': 'attachment; filename="probe.bin"',
        'Content-Length': '100000000',
      });
      const timer = setInterval(() => response.write('x'.repeat(4096)), 200);
      response.on('close', () => clearInterval(timer));
    } else {
      response.writeHead(200, { 'Content-Type': 'text/html' });
      response.end(page({
        '/late': `<script>
          setTimeout(() => document.body.append(
              Object.assign(document.createElement('div'), {id: 'late'})), 400);
          setInterval(() => { const end = performance.now() + 150;
                              while (performance.now() < end); }, 10);
        </script>`,
        '/form': '<input id="field" value="abc">',
      }[request.url] ?? 'target'));
    }
  });
  server.listen(0, '127.0.0.1', () => resolve(server));
});

const reviewProbe = async (downloadFolder) => {
  const server = await startFixtures();
  const base = `http://127.0.0.1:${server.address().port}`;
  const acp = new Connection();
  await acp.ready();
  await acp.request('session.hello', { token, client: 'review-probe' });
  const windows = await acp.request('window.list', {});
  const windowId = windows?.result?.windows?.[0]?.id;
  const open = async (url) => {
    const answer = await acp.request('tab.open', { url });
    return answer?.changed?.tabId;
  };
  // tab.open answers before its navigation, so a page is reached through a
  // navigation that reports its load.
  const openLoaded = async (url) => {
    const tabId = await open(url);
    await acp.request('tab.navigate', { tabId, url, wait: 'load' },
                      { timeoutMs: 35000 });
    return tabId;
  };
  const stamp = Date.now();

  // FP-1: what an unauthenticated client claims stays bounded in the audit.
  const stranger = new Connection();
  await stranger.ready();
  const longName = 'p'.repeat(500);
  const refused = await stranger.request(
      'm'.repeat(500),
      Object.fromEntries(Array.from({ length: 100 },
                                    (_, i) => [`${longName}${i}`, 1])));
  record('FP-1', 'an unauthenticated client gets unauthorized',
         code(refused) === 'unauthorized', { code: code(refused) });

  // FP-2: a slow page still matches, and empty text deletes nothing.
  const late = await openLoaded(`${base}/late`);
  const lateWait = await acp.request(
      'page.wait_for', { tabId: late, selector: '#late', timeoutMs: 10000 },
      { timeoutMs: 15000 });
  record('FP-2', 'a page blocking over 100 ms per probe still matches',
         lateWait?.result?.matched === true, { result: lateWait?.result });
  await acp.request('tab.close', { tabId: late });

  const form = await openLoaded(`${base}/form`);
  const fieldValue = async () => (await acp.request('page.evaluate', {
    tabId: form,
    expression: "document.querySelector('#field').value",
  }))?.result?.value;
  await acp.request('page.evaluate', {
    tabId: form,
    expression: "const f = document.querySelector('#field');" +
                'f.focus(); f.setSelectionRange(3, 3); true',
  });
  await acp.request('page.type', { tabId: form, selector: '#field', text: '' });
  const untouched = await fieldValue();
  record('FP-2', 'page.type with empty text and no clear deletes nothing',
         untouched === 'abc', { value: untouched });
  await acp.request('page.type',
                    { tabId: form, selector: '#field', text: '', clear: true });
  const printable = Array.from({ length: 95 },
                               (_, i) => String.fromCharCode(32 + i));
  const keyErrors = [];
  for (const key of printable) {
    const answer = await acp.request('page.key', { tabId: form, key });
    if (code(answer)) keyErrors.push(key);
  }
  const typed = await fieldValue();
  record('FP-2', 'page.key types every printable ASCII character',
         keyErrors.length === 0 && typed === printable.join(''),
         { keyErrors, typed });

  // FP-3: tab.navigate reports the end of a redirect.
  const redirected = await acp.request(
      'tab.navigate', { tabId: form, url: `${base}/redirect`, wait: 'load' },
      { timeoutMs: 35000 });
  record('FP-3', 'tab.navigate answers the target of a redirect at load',
         redirected?.changed?.committedUrl === `${base}/target`,
         { changed: redirected?.changed, code: code(redirected) });
  const refusedPort = await new Promise((resolve) => {
    const closed = createServer();
    closed.listen(0, '127.0.0.1', () => {
      const { port } = closed.address();
      closed.close(() => resolve(port));
    });
  });
  const failedLoad = await acp.request(
      'tab.navigate',
      { tabId: form, url: `http://127.0.0.1:${refusedPort}/`, wait: 'load' },
      { timeoutMs: 35000 });
  record('FP-3', 'tab.navigate reports a page that failed to load',
         code(failedLoad) === 'job_failed', { code: code(failedLoad) });
  await acp.request('tab.close', { tabId: form });

  // FP-4 with FP-3: export, then one import under two calls.
  const created = await acp.request('workspace.create',
                                    { windowId, name: 'Review probe' });
  const workspaceId = created?.changed?.workspaceId;
  await open(`${base}/target`);
  const inFolder = (name) => path.join(downloadFolder, name);
  const exported = await acp.request(
      'workspace.export', { workspaceId, path: inFolder(`probe-${stamp}.ahoi`) });
  record('FP-4', 'workspace.export writes a new file into the download folder',
         Boolean(exported?.result?.sha256) &&
             (statSync(inFolder(`probe-${stamp}.ahoi`)).mode & 0o777) === 0o600,
         { result: exported?.result, code: code(exported) });
  const again = await acp.request(
      'workspace.export', { workspaceId, path: inFolder(`probe-${stamp}.ahoi`) });
  const outside = path.join(path.dirname(downloadFolder), `outside-${stamp}.ahoi`);
  const elsewhere = await acp.request('workspace.export',
                                      { workspaceId, path: outside });
  const link = inFolder(`link-${stamp}.ahoi`);
  symlinkSync(outside, link);
  const linked = await acp.request('workspace.export',
                                   { workspaceId, path: link });
  record('FP-4', 'workspace.export refuses overwrite, other places and symlinks',
         code(again) === 'conflict' && code(elsewhere) === 'not_allowed' &&
             code(linked) === 'invalid_params' && !existsSync(outside),
         { overwrite: code(again), elsewhere: code(elsewhere),
           symlink: code(linked), outsideWritten: existsSync(outside) });

  await acp.request('workspace.delete', { workspaceId, confirm: true });
  // A deleted Workspace keeps its id as a tombstone and the import refuses that
  // id, so the file names a Workspace this profile has not seen.
  const portable = JSON.parse(readFileSync(inFolder(`probe-${stamp}.ahoi`), 'utf8'));
  const importedName = `Review import ${stamp}`;
  portable.workspaces[0].id = randomUUID();
  portable.workspaces[0].name = importedName;
  writeFileSync(inFolder(`import-${stamp}.ahoi`), JSON.stringify(portable));
  const importParams = { path: inFolder(`import-${stamp}.ahoi`), mode: 'merge' };
  // The delete's write can still run; a busy store refuses and changes nothing.
  let first = null;
  let second = null;
  for (let attempt = 0; attempt < 20; attempt += 1) {
    const requestId = `review-import-${stamp}-${attempt}`;
    [first, second] = await Promise.all([
      acp.request('workspace.import', importParams, { requestId }),
      acp.request('workspace.import', importParams, { requestId }),
    ]);
    if (!/busy/.test(first?.error?.message ?? '')) break;
    await new Promise((resolve) => setTimeout(resolve, 500));
  }
  const listed = await acp.request('workspace.list', { windowId });
  const copies = (listed?.result?.workspaces ?? [])
      .filter((entry) => entry.name === importedName).length;
  const plain = (answer) => JSON.stringify(answer?.changed ?? answer?.error);
  record('FP-3', 'two imports under one request_id give one effect, two answers',
         first?.changed?.imported === 1 && plain(first) === plain(second) &&
             first?.revision === second?.revision && copies === 1,
         { first: first?.changed ?? first?.error,
           second: second?.changed ?? second?.error, copies });
  record('FP-3', 'workspace.import answers without a commit field',
         first?.changed && !('commit' in first.changed),
         { changed: first?.changed });

  // FP-4: the rest of the boundaries.
  const effects = [];
  for (const url of ['chrome://quit/', 'chrome://restart/', 'chrome://kill/',
                     'chrome://gpucrash/', 'chrome://uithreadhang/',
                     'chrome://inducebrowsercrashforrealz/', 'about:crash',
                     'about:inducebrowsercrashforrealz']) {
    effects.push(code(await acp.request('tab.open', { url })));
  }
  const alive = await acp.request('app.info', {});
  record('FP-4', 'URLs that act on the browser are refused, browser runs',
         effects.every((entry) => entry === 'unsupported') && Boolean(alive?.ok),
         { effects, alive: Boolean(alive?.ok) });

  await open(`${base}/slow-download`);
  let running = null;
  for (let attempt = 0; attempt < 50 && !running; attempt += 1) {
    const list = await acp.request('download.list', {});
    running = (list?.result?.downloads ?? [])
        .find((entry) => entry.state === 'in_progress');
    if (!running) await new Promise((resolve) => setTimeout(resolve, 100));
  }
  const unconfirmed = await acp.request('download.open',
                                        { downloadId: running?.id });
  const openRunning = await acp.request(
      'download.open', { downloadId: running?.id, confirm: true });
  await acp.request('download.cancel', { downloadId: running?.id });
  record('FP-4', 'download.open needs confirm and refuses a running download',
         code(unconfirmed) === 'invalid_params' &&
             code(openRunning) === 'conflict',
         { id: running?.id, unconfirmed: code(unconfirmed),
           running: code(openRunning) });

  const root = '2509a7dc-215d-52f7-a429-8d80431c6c75/local';
  const bookmark = await acp.request(
      'bookmark.create', { title: 'Probe', url: `${base}/target` });
  const bookmarkId = bookmark?.changed?.bookmarkId;
  const rootCodes = [
    code(await acp.request('bookmark.create',
                           { title: 'Root', parentId: root, kind: 'folder' })),
    code(await acp.request('bookmark.move',
                           { bookmarkId, parentId: root, index: 0 })),
    code(await acp.request('bookmark.delete',
                           { bookmarkId: root, confirm: true })),
  ];
  record('FP-4', 'the bookmark root is invalid_params for create, move, delete',
         rootCodes.every((entry) => entry === 'invalid_params'), { rootCodes });

  const cookies = await acp.request('devtools.cookies', {});
  record('FP-4', 'devtools.cookies without a target is invalid_params',
         code(cookies) === 'invalid_params', { code: code(cookies) });

  const burst = new Connection();
  await burst.ready();
  await burst.request('session.hello', { token, client: 'review-burst' });
  const padding = 'x'.repeat(64 * 1024);
  const answers = await Promise.all(Array.from(
      { length: 90 },
      () => burst.request('app.info', { padding }, { timeoutMs: 30000 })));
  const unfinished = burst.request('app.info',
                                   { padding: 'y'.repeat(5 * 1024 * 1024) });
  const tooLarge = await Promise.race([
    unfinished,
    new Promise((resolve) => setTimeout(() => resolve('open'), 10000)),
  ]);
  record('FP-4', 'many small frames pass, a single frame stays limited',
         answers.every(Boolean) && (tooLarge === null || burst.closed ||
                                    code(tooLarge) === 'message_too_large'),
         { answered: answers.filter(Boolean).length, closed: burst.closed });

  const privateWindow = await acp.request('window.create', { incognito: true });
  const privateId = privateWindow?.changed?.windowId;
  const privateEvents = await acp.request(
      'events.subscribe', { windowId: privateId, events: ['tab.created'] });
  const regularEvents = await acp.request(
      'events.subscribe', { windowId, events: ['tab.created'] });
  await acp.request('window.close', { windowId: privateId });
  record('FP-4', 'a private window does not block regular subscriptions',
         code(privateEvents) === 'conflict' && !code(regularEvents),
         { private: code(privateEvents), regular: code(regularEvents),
           result: regularEvents?.result ?? regularEvents?.changed });

  // FP-5: through the bridge, longer than its default limit, with ping between.
  const blank = await openLoaded(`${base}/target`);
  const bridge = spawn(process.execPath, [
    path.resolve(path.dirname(fileURLToPath(import.meta.url)),
                 '../bin/ahoi-mcp.mjs'),
    '--socket', socketPath, '--token-file', tokenFile,
  ], { stdio: ['pipe', 'pipe', 'ignore'] });
  const bridgeLines = [];
  let bridgeBuffer = '';
  bridge.stdout.setEncoding('utf8');
  bridge.stdout.on('data', (chunk) => {
    bridgeBuffer += chunk;
    let index = bridgeBuffer.indexOf('\n');
    while (index >= 0) {
      bridgeLines.push({ at: Date.now(),
                         message: JSON.parse(bridgeBuffer.slice(0, index)) });
      bridgeBuffer = bridgeBuffer.slice(index + 1);
      index = bridgeBuffer.indexOf('\n');
    }
  });
  const toBridge = (message) =>
      bridge.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', ...message })}\n`);
  const fromBridge = async (id, seconds) => {
    for (let waited = 0; waited < seconds * 10; waited += 1) {
      const line = bridgeLines.find((entry) => entry.message.id === id);
      if (line) return line;
      await new Promise((resolve) => setTimeout(resolve, 100));
    }
    return null;
  };
  toBridge({ id: 1, method: 'initialize', params: {
    protocolVersion: '2025-06-18', clientInfo: { name: 'review-probe' } } });
  await fromBridge(1, 5);
  const started = Date.now();
  toBridge({ id: 2, method: 'tools/call', params: {
    name: 'page.wait_for',
    arguments: { tabId: blank, selector: '#never', timeoutMs: 45000 } } });
  await new Promise((resolve) => setTimeout(resolve, 1000));
  toBridge({ id: 3, method: 'ping' });
  const ping = await fromBridge(3, 5);
  const waited = await fromBridge(2, 70);
  bridge.kill();
  record('FP-5', 'ping answers during a running call',
         Boolean(ping) && ping.at - started < 10000,
         { afterMs: ping ? ping.at - started : null });
  record('FP-5', 'page.wait_for over 45 s returns the browser answer',
         waited?.message?.result?.structuredContent?.matched === false &&
             waited.at - started >= 44000,
         { afterMs: waited ? waited.at - started : null,
           result: waited?.message?.result?.structuredContent ??
                   waited?.message?.error });
  acp.close();
  server.closeAllConnections();
  server.close();
};

try {
  const reviewFolder = option('review');
  await (reviewFolder ? reviewProbe(path.resolve(reviewFolder)) : main());
} catch (error) {
  record('run', 'probe completed', false, { message: error.message });
}

const failed = results.filter((entry) => !entry.passed);
writeFileSync(path.join(outDir, 'protocol-probe.json'),
              `${JSON.stringify({ results, failed: failed.length }, null, 2)}\n`);
console.log(`\n${results.length - failed.length}/${results.length} probes passed; ` +
            `${path.join(outDir, 'protocol-probe.json')}`);
process.exit(failed.length === 0 ? 0 : 1);
