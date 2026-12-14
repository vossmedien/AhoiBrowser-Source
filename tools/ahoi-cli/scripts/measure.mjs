#!/usr/bin/env node
// P12 AC7: the same three tasks once with the tools the MCP bridge offered
// before P12 (selectors, page.content, no change reports) and once with
// snapshot, refs and batch. Counts the calls an agent makes and the characters
// of the results it has to read. Runs against a browser with the control
// surface on (a test profile); the pages come from a local HTTP server on
// 127.0.0.1 that this script starts and stops.
//
//   node tools/ahoi-cli/scripts/measure.mjs --token-file <file> [--socket <path>] [--json]
import fs from 'node:fs';
import http from 'node:http';
import { AcpClient } from '../../ahoi-mcp/src/acp-client.mjs';
import {
  assertSocketAvailable,
  defaultSocketPath,
  resolveToken,
} from '../../ahoi-mcp/src/cli.mjs';

const FIXTURES = new URL('./fixtures/', import.meta.url);
const PAGES = ['form.html', 'list-a.html', 'list-b.html'];

function option(argv, name) {
  const index = argv.indexOf(name);
  return index >= 0 ? argv[index + 1] : undefined;
}

function serveFixtures() {
  const server = http.createServer((request, response) => {
    const name = PAGES.find((page) => request.url === `/${page}`);
    if (!name) {
      response.writeHead(404).end();
      return;
    }
    response.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    response.end(fs.readFileSync(new URL(name, FIXTURES)));
  });
  return new Promise((resolve) => {
    server.listen(0, '127.0.0.1', () => resolve(server));
  });
}

/** Counts calls and result characters of one way of doing a task. */
function meter(client) {
  const totals = { calls: 0, chars: 0 };
  const call = async (method, params) => {
    const result = await client.call(method, params);
    totals.calls += 1;
    totals.chars += JSON.stringify(result ?? null).length;
    return result;
  };
  return { call, totals };
}

function refFor(snapshot, role, name) {
  const line = snapshot
    .split('\n')
    .find((entry) => entry.includes(`${role} "${name}`));
  const match = line?.match(/\[ref=(e\d+)\]/);
  if (!match) throw new Error(`no ref for ${role} "${name}" in the snapshot`);
  return match[1];
}

// --- The three tasks, each in both ways ------------------------------------

async function formBefore({ call }, tabId) {
  await call('page.content', { tabId, format: 'html' });
  const quiet = { changes: false };
  await call('page.type', { tabId, selector: '#name', text: 'Ada', ...quiet });
  await call('page.type', { tabId, selector: '#email', text: 'ada@example.org', ...quiet });
  await call('page.click', { tabId, selector: '#agree', ...quiet });
  await call('page.click', { tabId, selector: 'button[type=submit]', ...quiet });
  const text = await call('page.content', { tabId, format: 'text' });
  return JSON.stringify(text).includes('Thanks, Ada');
}

async function formWithRefs({ call }, tabId) {
  const view = await call('page.snapshot', { tabId, interactive: true });
  const steps = [
    ['page.type', { ref: refFor(view.snapshot, 'textbox', 'Name'), text: 'Ada' }],
    ['page.type', { ref: refFor(view.snapshot, 'textbox', 'E-mail'), text: 'ada@example.org' }],
    ['page.check', { ref: refFor(view.snapshot, 'checkbox', 'I agree') }],
    ['page.click', { ref: refFor(view.snapshot, 'button', 'Subscribe') }],
    ['page.snapshot', { text: 'Thanks' }],
  ].map(([method, params]) => ({ method, params: { tabId, ...params } }));
  const result = await call('batch', { steps });
  return result.failed === 0 && JSON.stringify(result).includes('Thanks, Ada');
}

async function listBefore({ call }, tabId) {
  const text = await call('page.content', { tabId, format: 'text' });
  return JSON.stringify(text).includes('Strawberry');
}

async function listWithRefs({ call }, tabId) {
  const view = await call('page.snapshot', { tabId, role: 'listitem' });
  return view.snapshot.includes('Strawberry');
}

async function compareBefore({ call }, tabA, tabB) {
  const a = await call('page.content', { tabId: tabA, format: 'text' });
  const b = await call('page.content', { tabId: tabB, format: 'text' });
  return JSON.stringify(a) !== JSON.stringify(b);
}

async function compareWithRefs({ call }, tabA, tabB) {
  const result = await call('batch', {
    steps: [tabA, tabB].map((tabId) => ({
      method: 'page.snapshot',
      params: { tabId, role: 'listitem' },
    })),
  });
  return result.failed === 0;
}

async function main(argv) {
  const socketPath =
    option(argv, '--socket') ?? process.env.AHOI_CONTROL_SOCKET ?? defaultSocketPath();
  const token = await resolveToken({
    options: { tokenFile: option(argv, '--token-file') },
    env: process.env,
    socketPath,
    stderr: process.stderr,
    label: 'measure',
  });
  assertSocketAvailable(socketPath);
  const client = new AcpClient({ socketPath, token, clientName: 'ahoi measure' });
  const server = await serveFixtures();
  const base = `http://127.0.0.1:${server.address().port}/`;
  const opened = [];
  try {
    const open = async (page) => {
      const { tabId } = await client.call('tab.open', { url: base + page, background: true });
      opened.push(tabId);
      // page.wait_for refuses a tab whose first navigation has not committed
      // yet (still about:blank); retry that until the page is there.
      for (let attempt = 0; ; attempt += 1) {
        try {
          await client.call('page.wait_for', { tabId, selector: 'h1', timeoutMs: 10000 });
          return tabId;
        } catch (error) {
          if (error?.code !== 'unsupported' || attempt >= 40) throw error;
          await new Promise((resolve) => setTimeout(resolve, 250));
        }
      }
    };
    const form = await open('form.html');
    const listA = await open('list-a.html');
    const listB = await open('list-b.html');
    const reload = async () => {
      await client.call('tab.reload', { tabId: form });
      await client.call('page.wait_for', { tabId: form, selector: 'h1', timeoutMs: 10000 });
    };

    const rows = [];
    const run = async (task, before, withRefs) => {
      const old = meter(client);
      const okOld = await before(old);
      const neu = meter(client);
      const okNew = await withRefs(neu);
      rows.push({ task, before: { ...old.totals, ok: okOld }, withRefs: { ...neu.totals, ok: okNew } });
    };
    await run('fill in a form', (m) => formBefore(m, form), async (m) => {
      await reload();
      return formWithRefs(m, form);
    });
    await run('read a list', (m) => listBefore(m, listA), (m) => listWithRefs(m, listA));
    await run('compare two tabs', (m) => compareBefore(m, listA, listB),
      (m) => compareWithRefs(m, listA, listB));

    if (argv.includes('--json')) {
      process.stdout.write(`${JSON.stringify(rows, null, 2)}\n`);
    } else {
      process.stdout.write('| Task | MCP before: calls / chars | Snapshot, refs, batch: calls / chars |\n');
      process.stdout.write('|---|---|---|\n');
      for (const row of rows) {
        const cell = (r) => `${r.calls} / ${r.chars}${r.ok ? '' : ' (FAILED)'}`;
        process.stdout.write(`| ${row.task} | ${cell(row.before)} | ${cell(row.withRefs)} |\n`);
      }
    }
    return rows.every((row) => row.before.ok && row.withRefs.ok) ? 0 : 1;
  } finally {
    for (const tabId of opened) {
      await client.call('tab.close', { tabId }).catch(() => {});
    }
    client.close();
    server.close();
  }
}

try {
  process.exitCode = await main(process.argv.slice(2));
} catch (error) {
  process.stderr.write(`measure: ${error?.message ?? error}\n`);
  process.exitCode = 1;
}
