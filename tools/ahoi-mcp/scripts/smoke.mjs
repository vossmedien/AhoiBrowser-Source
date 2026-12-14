#!/usr/bin/env node
// End-to-end smoke of the control surface against a running AhoiBrowser.
//
//   AHOI_CONTROL_TOKEN=… node tools/ahoi-mcp/scripts/smoke.mjs \
//       [--socket <pfad>] [--out <verzeichnis>]
//
// It performs the ACP/1 handshake, then exercises the read path that the MCP
// bridge uses: app.info, window.list, workspace.list, tab.list, tree.snapshot,
// page.screenshot of the first tab and app.screenshot of the first window.
// Every response is written to <out>/<method>.json and a summary to
// <out>/summary.json so a handoff can cite real output.
import { mkdirSync, writeFileSync } from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import process from 'node:process';

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const index = args.indexOf(`--${name}`);
  return index >= 0 && args[index + 1] ? args[index + 1] : fallback;
};

const socketPath =
  option('socket', process.env.AHOI_CONTROL_SOCKET) ||
  path.join(
    process.env.HOME,
    'Library/Application Support/AhoiBrowser/Default/control.sock',
  );
const outDir = option('out', 'artifacts/tests/control-smoke');
const token = process.env.AHOI_CONTROL_TOKEN;
if (!token) {
  console.error('AHOI_CONTROL_TOKEN is required');
  process.exit(2);
}

mkdirSync(outDir, { recursive: true });

const socket = net.createConnection(socketPath);
let buffer = '';
let nextId = 1;
const pending = new Map();

socket.setEncoding('utf8');
socket.on('data', (chunk) => {
  buffer += chunk;
  let newline;
  while ((newline = buffer.indexOf('\n')) >= 0) {
    const line = buffer.slice(0, newline).trim();
    buffer = buffer.slice(newline + 1);
    if (!line) continue;
    const message = JSON.parse(line);
    const resolve = pending.get(message.id);
    if (resolve) {
      pending.delete(message.id);
      resolve(message);
    }
  }
});

const call = (method, params = {}) =>
  new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, resolve);
    socket.write(`${JSON.stringify({ jsonrpc: '2.0', id, method, params })}\n`);
    setTimeout(() => {
      if (pending.delete(id)) reject(new Error(`${method} timed out`));
    }, 30000);
  });

const results = {};
const record = (name, response) => {
  results[name] = response.error
    ? {
        ok: false,
        code:
          typeof response.error.code === 'string'
            ? response.error.code
            : response.error.data?.acpCode ?? 'unknown',
        message: response.error.message,
      }
    : { ok: true };
  writeFileSync(path.join(outDir, `${name}.json`), `${JSON.stringify(response, null, 2)}\n`);
  return response.result;
};

try {
  await new Promise((resolve, reject) => {
    socket.once('connect', resolve);
    socket.once('error', reject);
  });

  const hello = await call('session.hello', { token, client: 'ahoi-smoke/1' });
  const session = record('session.hello', hello);
  if (!session) throw new Error('handshake rejected');

  const info = record('app.info', await call('app.info'));
  const windows = record('window.list', await call('window.list'));
  const windowId = windows?.windows?.[0]?.id;
  if (!windowId) throw new Error('no window to inspect');

  record('workspace.list', await call('workspace.list', { windowId }));
  const tabs = record('tab.list', await call('tab.list', { windowId }));
  record('tree.snapshot', await call('tree.snapshot', { windowId }));

  const tabId = tabs?.tabs?.find((tab) => tab.active)?.id ?? tabs?.tabs?.[0]?.id;
  if (tabId) {
    record('page.screenshot', await call('page.screenshot', { tabId }));
  }
  record('app.screenshot', await call('app.screenshot', { windowId }));

  const summary = {
    socket: socketPath,
    protocol: session.protocol,
    product: info.product,
    chromium: info.chromium,
    windows: windows.windows.length,
    tabs: tabs?.tabs?.length ?? 0,
    results,
    ok: Object.values(results).every((entry) => entry.ok),
  };
  writeFileSync(path.join(outDir, 'summary.json'), `${JSON.stringify(summary, null, 2)}\n`);
  console.log(JSON.stringify(summary, null, 2));
  process.exit(summary.ok ? 0 : 1);
} catch (error) {
  console.error(String(error));
  process.exit(3);
} finally {
  socket.destroy();
}
