// A dedicated Ahoi process. No debugging listener, profile selection or connection
// to the user's running browser. The pipe dies with this stdio session.
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { McpError } from './errors.mjs';

export function fail(code, message, details = {}) {
  throw new McpError(-32000, message, { qaCode: code, ...details });
}

export function origin(url) {
  try {
    const u = new URL(url);
    if (['http:', 'https:'].includes(u.protocol) && !u.username && !u.password) return u.origin;
  } catch {}
  return null;
}

export async function launch() {
  const dir = await mkdtemp('/private/tmp/ahoi-qa-');
  const child = spawn('/Applications/AhoiBrowser.app/Contents/MacOS/AhoiBrowser', [
    '--headless', '--remote-debugging-pipe', '--user-data-dir=' + dir,
    '--no-first-run', '--no-default-browser-check', '--use-mock-keychain',
    '--disable-sync', '--disable-background-networking', '--disable-component-update',
    '--disable-extensions', '--disable-gpu-shader-disk-cache', '--mute-audio', 'about:blank',
  ], { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'],
    env: { HOME: dir, TMPDIR: dir, PATH: '/usr/bin:/bin' } });
  const [, , , writer, reader] = child.stdio;
  const pending = new Map();
  let next = 0, sessionId, targetId, ended = false, closing;
  const closed = new Promise(resolve => child.once('close', resolve));
  const events = diagnostics();
  function stop() {
    ended = true;
    for (const p of pending.values()) p.reject(new Error('Ahoi QA pipe closed'));
    pending.clear();
  }
  child.on('error', stop);
  child.on('close', stop);
  writer.on('error', stop);
  reader.on('error', stop);
  let chunks = [], bytes = 0;
  reader.on('data', chunk => {
    while (chunk.length) {
      const end = chunk.indexOf(0);
      const slice = end < 0 ? chunk : chunk.subarray(0, end);
      bytes += slice.length;
      if (bytes > 48 * 1024 * 1024) {
        stop();
        reader.destroy();
        return;
      }
      chunks.push(slice);
      if (end < 0) break;
      const frame = Buffer.concat(chunks, bytes);
      bytes = 0;
      chunks = [];
      chunk = chunk.subarray(end + 1);
      let msg;
      try { msg = JSON.parse(frame.toString()); } catch { stop(); return; }
      if (msg.id) pending.get(msg.id)?.resolve(msg);
      else if (msg.method === 'Target.targetCreated' && targetId) {
        const info = msg.params.targetInfo;
        if (info.type === 'page' && info.targetId !== targetId) {
          // This process owns only test pages. Reject popups and the initial
          // startup tab without ever attaching to another browser.
          void send('Target.closeTarget', { targetId: info.targetId }, true)
            .catch(() => { void close(); });
        }
      } else if (sessionId && msg.sessionId === sessionId) events.record(msg);
    }
  });

  async function send(method, params = {}, browserCommand = false) {
    if (ended) fail('closed', 'Restart the isolated QA browser');
    const id = ++next;
    const session = browserCommand ? undefined : sessionId;
    let timer;
    try {
      const reply = await new Promise((resolve, reject) => {
        pending.set(id, { resolve, reject });
        timer = setTimeout(() => reject(new Error(method + ' timed out')), 15000);
        writer.write(JSON.stringify({ id, method, params, sessionId: session }) + '\0');
      });
      if (reply.error) fail('protocol', method + ' failed', { code: reply.error.code });
      return reply.result;
    } finally {
      clearTimeout(timer);
      pending.delete(id);
    }
  }
  function close() {
    return closing ??= (async () => {
      const terminate = setTimeout(() => child.kill('SIGTERM'), 1500);
      const force = setTimeout(() => child.kill('SIGKILL'), 3500);
      if (!ended) void send('Browser.close', {}, true).catch(() => {});
      writer.end();
      await closed;
      clearTimeout(terminate);
      clearTimeout(force);
      await rm(dir, { recursive: true, force: true, maxRetries: 3 });
    })();
  }
  try {
    const { product, protocolVersion } = await send('Browser.getVersion');
    await send('Browser.setDownloadBehavior', { behavior: 'deny' });
    ({ targetId } = await send('Target.createTarget', { url: 'about:blank' }));
    await send('Target.setDiscoverTargets', { discover: true, filter: [{ type: 'page' }] });
    ({ sessionId } = await send('Target.attachToTarget', { targetId, flatten: true }));
    for (const domain of ['Page', 'Runtime', 'Network', 'DOM']) await send(domain + '.enable');
    return { send, close, events, product, protocolVersion };
  } catch (error) {
    await close();
    throw error;
  }
}

// Never retain raw events, headers, query strings, paths, input or console text.
export function diagnostics() {
  const rows = [], pending = new Map();
  function add(row) {
    rows.push({ at: Date.now(), ...row });
    if (rows.length > 128) rows.shift();
  }
  return {
    list: ({ since = 0, site } = {}) => rows.filter(r =>
      r.at >= since && (!site || r.origin === site)),
    record({ method, params: p }) {
      const id = p.requestId;
      if (method === 'Network.requestWillBeSent') {
        if (p.redirectResponse) add({ type: 'redirect', status: p.redirectResponse.status,
          origin: origin(p.redirectResponse.url) });
        pending.set(id, { origin: origin(p.request.url), start: p.timestamp, type: p.type });
        if (pending.size > 256) pending.delete(pending.keys().next().value);
      } else if (method === 'Network.responseReceived') {
        const r = p.response;
        add({ type: p.type, origin: origin(r.url), status: r.status,
          ms: Math.round((p.timestamp - (pending.get(id)?.start ?? p.timestamp)) * 1000),
          cache: r.fromDiskCache ? 'disk' : r.fromServiceWorker ? 'worker' :
            pending.get(id)?.cached ? 'memory' : 'network' });
      } else if (method === 'Network.requestServedFromCache' && pending.has(id)) {
        pending.get(id).cached = true;
      } else if (method === 'Network.loadingFailed' || method === 'Network.loadingFinished') {
        if (method === 'Network.loadingFailed') add({ type: p.type,
          origin: pending.get(id)?.origin, failed: true });
        pending.delete(id);
      } else if (method === 'Runtime.exceptionThrown' ||
          (method === 'Runtime.consoleAPICalled' && p.type === 'error')) {
        add({ type: method === 'Runtime.exceptionThrown' ? 'exception' : 'consoleError' });
      }
    },
  };
}
