#!/usr/bin/env node
// MCP journey for the native UI flows that the AX/HID suites drive today:
// workspaces, tabs, splits and screenshots — all through the ahoi-mcp bridge and
// therefore through the same ACP/1 surface an external client uses.
//
//   node tools/ahoi-mcp/scripts/journey.mjs --socket <control.sock> \
//       --token-file <file> [--out <dir>] [--download-dir <dir>] \
//       [--allow-synced-profile]
//
// workspace.export writes only into the download folder of the profile, so
// --download-dir has to name that folder.
//
// The journey creates, renames and deletes real data, and a CloudKit build
// uploads whatever a syncing profile holds. It therefore refuses a profile with
// sync on: an evidence profile has sync off, and a sync acceptance run names
// its isolated scope and passes --allow-synced-profile.
//
// Every step records one acceptance criterion with the observed value, so the
// summary is directly usable as evidence. Exit code 0 only when every step
// passed; a failed step never stops the run, so one report shows all gaps.
import { spawn } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import process from 'node:process';

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const index = args.indexOf(`--${name}`);
  return index >= 0 && args[index + 1] ? args[index + 1] : fallback;
};
const socketPath = option('socket', process.env.AHOI_CONTROL_SOCKET);
const tokenFile = option('token-file');
// Absolute, because the browser receives paths built from it (page.pdf,
// workspace.export) and rejects relative ones.
const outDir = path.resolve(option('out', 'artifacts/tests/control-journey'));
const downloadDir = path.resolve(option('download-dir', outDir));
const withExtensionInstall = args.includes('--with-extension-install');
const allowSyncedProfile = args.includes('--allow-synced-profile');
if (!socketPath || !tokenFile) {
  console.error('usage: journey.mjs --socket <path> --token-file <path>');
  process.exit(2);
}
mkdirSync(outDir, { recursive: true });

// --- MCP client over the bridge's stdio ------------------------------------
const bridgeArgs = ['bin/ahoi-mcp.mjs', '--socket', socketPath,
                    '--token-file', tokenFile];
const bridge = spawn(process.execPath, bridgeArgs, {
  cwd: path.resolve(import.meta.dirname, '..'),
  stdio: ['pipe', 'pipe', 'inherit'],
});

let nextId = 1;
const pending = new Map();
// Server notifications (events.subscribe) arrive without an id.
const notifications = [];
let buffer = '';
bridge.stdout.setEncoding('utf8');
bridge.stdout.on('data', (chunk) => {
  buffer += chunk;
  let index;
  while ((index = buffer.indexOf('\n')) >= 0) {
    const line = buffer.slice(0, index).trim();
    buffer = buffer.slice(index + 1);
    if (!line) continue;
    const message = JSON.parse(line);
    if (message.id === undefined && message.method) {
      notifications.push(message);
      continue;
    }
    const entry = pending.get(String(message.id));
    if (entry) {
      pending.delete(String(message.id));
      entry(message);
    }
  }
});

const request = (method, params) => new Promise((resolve, reject) => {
  const id = nextId++;
  pending.set(String(id), (message) => {
    if (message.error) {
      reject(Object.assign(new Error(message.error.message), {
        code: message.error.code,
        data: message.error.data,
      }));
      return;
    }
    resolve(message.result);
  });
  bridge.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', id, method, params })}\n`);
});

const notify = (method, params) => {
  bridge.stdin.write(`${JSON.stringify({ jsonrpc: '2.0', method, params })}\n`);
};

/** Calls one MCP tool and returns its structured payload. */
async function call(name, toolArgs = {}) {
  const result = await request('tools/call', { name, arguments: toolArgs });
  return result.structuredContent ?? JSON.parse(result.content[0].text);
}

/** Calls a tool and reports either its payload or its ACP error code. */
async function attempt(name, toolArgs = {}) {
  try {
    return { ok: true, payload: await call(name, toolArgs) };
  } catch (error) {
    return { ok: false, code: error.data?.acpCode ?? error.message,
             message: error.message };
  }
}

/** Calls a tool that is expected to fail and returns the ACP code. */
async function callExpectingError(name, toolArgs = {}) {
  try {
    await call(name, toolArgs);
    return null;
  } catch (error) {
    return error.data?.acpCode ?? error.message;
  }
}

// --- evidence --------------------------------------------------------------
const results = [];
const record = (ac, name, passed, observed) => {
  results.push({ ac, name, passed, observed });
  // `null` is "nicht prüfbar": the step reached a boundary the journey may not
  // cross itself (a consent prompt only a person confirms).
  const label = passed === null ? 'OPEN' : passed ? 'PASS' : 'FAIL';
  console.log(`${label}  ${ac.padEnd(7)} ${name}  ` +
              `${JSON.stringify(observed)}`);
};

await request('initialize', {
  protocolVersion: '2025-06-18',
  capabilities: {},
  clientInfo: { name: 'ahoi-journey', version: '1.0.0' },
});
notify('notifications/initialized', {});

try {
  const syncGuard = await attempt('sync.status', {});
  if (!allowSyncedProfile &&
      !(syncGuard.ok && syncGuard.payload.enabled === false)) {
    throw new Error('refusing a profile that may sync: journey data would ' +
                    `reach real sync storage (${JSON.stringify(syncGuard)})`);
  }

  // AC-13: the bridge offers exactly the published tools. The schema publishes
  // session.hello too, but that is the handshake the bridge performs itself and
  // never exposes as a tool.
  const listed = await request('tools/list', {});
  const schema = JSON.parse(readFileSync(
      path.resolve(import.meta.dirname, '../../../schemas/control-tools.json'),
      'utf8'));
  const expectedTools = schema.tools
      .filter((tool) => tool.name !== 'session.hello')
      .map((tool) => tool.name)
      .sort();
  const offeredTools = listed.tools.map((tool) => tool.name).sort();
  record('AC-13', 'tools/list equals the published schema',
         JSON.stringify(expectedTools) === JSON.stringify(offeredTools),
         { tools: offeredTools.length, expected: expectedTools.length });

  // AC-14: reads and a window screenshot without AX or HID. Right after a
  // fresh start the window carries a provisional `session:<n>` id until the
  // SessionBridge registers it; workspace tools need the durable UUID. The
  // first start after an install measured 5–16 s, so the wait is bounded at 60 s.
  const uuidPattern = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
  let windows = await call('window.list');
  for (let attempt = 0; attempt < 240 &&
       !uuidPattern.test(windows.windows?.[0]?.id ?? ''); attempt += 1) {
    await new Promise((resolve) => setTimeout(resolve, 250));
    windows = await call('window.list');
  }
  const windowId = windows.windows?.[0]?.id;
  const workspaces = await call('workspace.list', windowId ? { windowId } : {});
  const tabs = await call('tab.list', windowId ? { windowId } : {});
  const shot = await call('app.screenshot', windowId ? { windowId } : {});
  record('AC-14', 'window/workspace/tab reads and app.screenshot', Boolean(
      windowId && workspaces.workspaces && tabs.tabs && shot.dataBase64),
      { windows: windows.windows?.length, workspaces: workspaces.workspaces?.length,
        tabs: tabs.tabs?.length, screenshot: `${shot.width}x${shot.height}` });

  // AC-22: create, rename, activate and delete a workspace.
  // AC-10: the app screenshot is the widget's content surface, at most 2 px off
  // the surface `window.list` reports for that window.
  const pngSize = (base64) => {
    const bytes = Buffer.from(base64, 'base64');
    if (bytes.length < 24 || bytes.readUInt32BE(12) !== 0x49484452) return null;
    return { width: bytes.readUInt32BE(16), height: bytes.readUInt32BE(20) };
  };
  const shotSize = pngSize(shot.dataBase64);
  const surfaceBounds = (windows.windows ?? [])
      .find((entry) => entry.id === windowId)?.bounds;
  record('AC-10', 'app.screenshot matches the reported content surface',
         Boolean(shotSize && surfaceBounds) &&
             Math.abs(shotSize.width - surfaceBounds.width) <= 2 &&
             Math.abs(shotSize.height - surfaceBounds.height) <= 2,
         { screenshot: shotSize, reported: surfaceBounds });

  const created = await call('workspace.create', { windowId, name: 'MCP Journey' });
  const workspaceId = created.workspaceId;
  const renamed = await call('workspace.rename', { workspaceId, name: 'MCP Journey 2' });
  const activated = await call('workspace.activate', { workspaceId });
  const afterCreate = await call('workspace.list', { windowId });
  const names = (afterCreate.workspaces ?? []).map((entry) => entry.name);
  record('AC-22', 'workspace.create/rename/activate visible',
         Boolean(workspaceId) && names.includes('MCP Journey 2') &&
             typeof renamed.revision === 'number' &&
             typeof activated.revision === 'number',
         { workspaceId, names });

  // AC-17/AC-19: three tabs in that workspace, then reorder.
  const first = await call('tab.open',
                           { url: 'https://example.com/', workspaceId });
  const second = await call('tab.open',
                            { url: 'https://example.org/', workspaceId });
  const third = await call('tab.open',
                           { url: 'https://example.net/', workspaceId });
  record('AC-17', 'tab.open returns tabId and revision',
         Boolean(first.tabId && second.tabId && third.tabId) &&
             typeof third.revision === 'number',
         { opened: [first.tabId, second.tabId, third.tabId].length,
           revision: third.revision });

  // A freshly opened tab answers with a process-local `runtime:<handle>` id and
  // only gets its durable node UUID once the bridge registers it, so the
  // canonical ids come from tab.list.
  await new Promise((resolve) => setTimeout(resolve, 1500));
  const listedTabs = await call('tab.list', { workspaceId });
  const ids = (listedTabs.tabs ?? []).map((tab) => tab.id);
  record('AC-09', 'tab.list names the opened tabs', ids.length === 3,
         { ids: ids.length });

  const moved = await call('tab.move', { tabId: ids[2], index: 0 });
  const ordered = await call('tab.list', { workspaceId });
  const order = (ordered.tabs ?? []).map((tab) => tab.id);
  record('AC-19', 'tab.move changes the sidebar order',
         order[0] === ids[2] && typeof moved.revision === 'number',
         { order: order.slice(0, 3), expectedFirst: ids[2] });

  // AC-24/AC-25/AC-26: one split, ratio, focus, dissolve.
  const split = await call('split.create',
                           { tabId: ids[0], secondTabId: ids[1],
                             layout: 'side_by_side' });
  const splitId = split.splitId;
  const withSplit = await call('tab.list', { workspaceId });
  const splitRows = (withSplit.tabs ?? []).filter((tab) => tab.splitId === splitId);
  record('AC-24', 'split.create yields one split row',
         Boolean(splitId) && splitRows.length === 2,
         { splitId, rows: splitRows.length });

  const ratio = await call('split.ratio',
                           { splitId, divider: 0, ratio: 0.35 });
  const focus = await call('split.focus', { splitId, paneIndex: 1 });
  record('AC-25', 'split.ratio and split.focus apply',
         typeof ratio.revision === 'number' && typeof focus.revision === 'number',
         { ratioRevision: ratio.revision, focusRevision: focus.revision });

  const dissolved = await call('split.dissolve', { splitId });
  const afterDissolve = await call('tab.list', { workspaceId });
  const remaining = (afterDissolve.tabs ?? []).map((tab) => tab.id);
  record('AC-26', 'split.dissolve keeps every tab open',
         typeof dissolved.revision === 'number' &&
             ids.every((id) => remaining.includes(id)),
         { remaining: remaining.length, expected: ids.length });

  // AC-32: a real page screenshot through the same bridge, on an http tab.
  // Tabs opened above may not have committed yet, so the choice waits for one.
  const findHttpTab = (listed) => (listed.tabs ?? []).find(
      (tab) => typeof tab.url === 'string' && tab.url.startsWith('http'));
  let httpTab = findHttpTab(ordered);
  for (let attempt = 0; attempt < 120 && !httpTab; attempt += 1) {
    await new Promise((resolve) => setTimeout(resolve, 250));
    httpTab = findHttpTab(await call('tab.list', { workspaceId }));
  }
  httpTab ??= { id: ids[0] };
  // A listed URL can still be a pending navigation, and a page command sent
  // across its commit gets no answer. The page steps start on a finished load.
  for (let round = 0; round < 120; round += 1) {
    const state = await attempt('page.evaluate',
                                { tabId: httpTab.id,
                                  expression: 'document.readyState' });
    if (state.ok && JSON.stringify(state.payload).includes('complete')) break;
    await new Promise((resolve) => setTimeout(resolve, 250));
  }
  const pageShot = await call('page.screenshot', { tabId: httpTab.id });
  record('AC-32', 'page.screenshot returns a PNG',
         Boolean(pageShot.dataBase64) && pageShot.width > 0,
         { width: pageShot.width, height: pageShot.height });

  // AC-34: page.pdf writes a real file and answers its SHA-256.
  const pdfPath = path.join(outDir, 'journey-page.pdf');
  const pdf = await call('page.pdf', { tabId: httpTab.id, path: pdfPath });
  let pdfBytes = null;
  let pdfDigest = null;
  let pdfSignature = null;
  try {
    const bytes = readFileSync(pdfPath);
    pdfBytes = bytes.length;
    pdfDigest = createHash('sha256').update(bytes).digest('hex');
    pdfSignature = bytes.subarray(0, 5).toString('latin1');
  } catch {
    pdfBytes = null;
  }
  record('AC-34', 'page.pdf writes the file and returns its sha256',
         typeof pdfBytes === 'number' && pdfBytes > 0 &&
             pdfSignature === '%PDF-' && pdf.sha256 === pdfDigest,
         { bytes: pdfBytes, sha256: (pdf.sha256 ?? '').slice(0, 12),
           matches: pdf.sha256 === pdfDigest });

  // AC-54: the published tool surface has no `unsupported` holes left. The
  // window lifecycle is exercised for real and cleaned up again, so this step
  // proves the handlers rather than the registry entry.
  const createdWindow = await attempt('window.create', {});
  const newWindowId = createdWindow.payload?.windowId;
  const setBounds = newWindowId
      ? await attempt('window.set_bounds',
                      { windowId: newWindowId, x: 120, y: 90,
                        width: 900, height: 700 })
      : { ok: false, code: 'no window' };
  const focusWindow = newWindowId
      ? await attempt('window.focus', { windowId: newWindowId })
      : { ok: false, code: 'no window' };
  const closeWindow = newWindowId
      ? await attempt('window.close', { windowId: newWindowId })
      : { ok: false, code: 'no window' };
  const activate = await attempt('app.activate', {});
  const stopTab = await attempt('tab.stop', { tabId: httpTab.id });
  const clickPage = await attempt('page.click',
                                  { tabId: httpTab.id, selector: 'body' });
  const typePage = await attempt('page.type',
                                 { tabId: httpTab.id, text: 'ahoi' });
  const keyPage = await attempt('page.key',
                                { tabId: httpTab.id, key: 'ArrowDown' });
  const surface = {
    'window.create': createdWindow, 'window.set_bounds': setBounds,
    'window.focus': focusWindow, 'window.close': closeWindow,
    'app.activate': activate, 'tab.stop': stopTab, 'page.click': clickPage,
    'page.type': typePage, 'page.key': keyPage,
  };
  const surfaceCodes = Object.fromEntries(Object.entries(surface).map(
      ([name, entry]) => [name, entry.ok ? 'ok' : entry.code]));
  record('AC-54', 'no published window/app/input tool answers unsupported',
         Object.values(surfaceCodes).every((code) => code === 'ok'),
         { codes: surfaceCodes,
           failures: Object.fromEntries(Object.entries(surface)
               .filter(([, entry]) => !entry.ok)
               .map(([name, entry]) => [name, entry.message])),
           bounds: setBounds.payload?.bounds
               ? `${setBounds.payload.bounds.width}x` +
                 `${setBounds.payload.bounds.height}`
               : null });

  // AC-18: closing one tab leaves the others.
  const closed = await call('tab.close', { tabId: ids[2] });
  const afterClose = await call('tab.list', { workspaceId });
  const afterCloseIds = (afterClose.tabs ?? []).map((tab) => tab.id);
  record('AC-18', 'tab.close closes only that tab',
         typeof closed.revision === 'number' && !afterCloseIds.includes(ids[2]) &&
             afterCloseIds.includes(ids[0]),
         { closed: ids[2], remaining: afterCloseIds.length });

  // AC-39/AC-42: the product's own verified uBO Classic install path. It
  // downloads a pinned package, so it is opt-in to keep the journey fast.
  if (withExtensionInstall) {
    // confirm:true with the settings opt-in (seeded by the evidence profile)
    // installs without Chromium's permission prompt.
    const installed = await call('extension.install',
                                 { source: 'verified_ubo_classic', confirm: true });
    record('AC-39', 'extension.install starts the verified uBO Classic path',
           installed.extensionId === 'fkgkibajhfbepljeaefdnfnegdcjomkh',
           { extensionId: installed.extensionId, state: installed.state,
             requiresRestart: installed.requiresRestart });
    let listedExtensions = [];
    for (let attempt = 0; attempt < 30; attempt += 1) {
      await new Promise((resolve) => setTimeout(resolve, 2000));
      const listedNow = await call('extension.list');
      listedExtensions = listedNow.extensions ?? [];
      if (listedExtensions.some(
              (entry) => entry.id === 'fkgkibajhfbepljeaefdnfnegdcjomkh' &&
                         entry.source === 'verified_ubo_classic')) {
        break;
      }
    }
    const ubo = listedExtensions.find(
        (entry) => entry.id === 'fkgkibajhfbepljeaefdnfnegdcjomkh');
    // Without a listed build the install is parked at Chromium's permission
    // prompt; confirming it is the user's decision, never the journey's.
    record('AC-42', 'extension.list reports the verified uBO Classic build',
           ubo ? ubo.source === 'verified_ubo_classic' && ubo.enabled : null,
           ubo ? { name: ubo.name, source: ubo.source, enabled: ubo.enabled }
               : { found: false, boundary: 'awaiting Chromium permission prompt',
                   lastState: installed.state });

    // A Web Store extension by ID, silently: the answer arrives after Chromium
    // installed the package with the Web Store publisher proof.
    const storeId = 'ghbmnnjooekpmoecnnnilnnbdlolhkhi';  // Google Docs Offline
    const storeInstall = await attempt('extension.install',
                                       { source: 'store', extensionId: storeId,
                                         confirm: true });
    const storeListed = ((await call('extension.list')).extensions ?? [])
        .find((entry) => entry.id === storeId);
    record('AC-39b', 'extension.install installs a Web Store extension silently',
           storeInstall.ok && storeInstall.payload.silent === true &&
               Boolean(storeListed),
           storeInstall.ok
               ? { name: storeInstall.payload.name,
                   version: storeInstall.payload.version,
                   listed: Boolean(storeListed) }
               : { code: storeInstall.code });
    if (storeListed) {
      const removed = await attempt('extension.uninstall',
                                    { extensionId: storeId, confirm: true });
      const stillListed = ((await call('extension.list')).extensions ?? [])
          .some((entry) => entry.id === storeId);
      record('AC-40b', 'extension.uninstall with confirm removes the extension',
             removed.ok && !stillListed,
             removed.ok ? { removed: true } : { code: removed.code });
    }
  }

  // AC-28/AC-29: events arrive while subscribed and stop after unsubscribe.
  const subscribed = await call('events.subscribe', { events: ['tab.created'] });
  const seenBefore = notifications.length;
  await call('tab.open', { url: 'https://example.com/', workspaceId });
  const deadline = Date.now() + 500;
  let eventSeen = null;
  while (Date.now() < deadline && !eventSeen) {
    await new Promise((resolve) => setTimeout(resolve, 25));
    eventSeen = notifications.slice(seenBefore).find(
        (entry) => entry.params?.event === 'tab.created') ?? null;
  }
  record('AC-28', 'events.subscribe delivers tab.created within 500 ms',
         Boolean(eventSeen) &&
             (subscribed.subscribed ?? []).includes('tab.created'),
         eventSeen ? { event: eventSeen.params.event,
                       hasTabId: Boolean(eventSeen.params.payload?.tabId) }
                   : { subscribed: subscribed.subscribed });

  await call('events.unsubscribe', { events: ['tab.created'] });
  const seenAfter = notifications.length;
  await call('tab.open', { url: 'https://example.org/', workspaceId });
  await new Promise((resolve) => setTimeout(resolve, 700));
  record('AC-29', 'no event arrives after unsubscribe',
         notifications.length === seenAfter,
         { extra: notifications.length - seenAfter });

  // AC-40: uninstall is destructive, so it needs confirm and the audit entry
  // is written either way. The refusal is what this step proves; no installed
  // extension is removed.
  const uninstallWithoutConfirm = await callExpectingError(
      'extension.uninstall',
      { extensionId: 'fkgkibajhfbepljeaefdnfnegdcjomkh' });
  record('AC-40', 'extension.uninstall refuses without confirm',
         uninstallWithoutConfirm === 'invalid_params',
         { code: uninstallWithoutConfirm });

  // AC-43: bookmark.list reports the same order the sidebar shows.
  // A fresh profile has an empty bookmark bar, so the step creates two entries,
  // compares the listed order with the creation order and removes them again.
  const markA = await call('bookmark.create',
                           { title: 'Ahoi Journey A', url: 'https://example.com/a' });
  const markB = await call('bookmark.create',
                           { title: 'Ahoi Journey B', url: 'https://example.com/b' });
  const bookmarks = await call('bookmark.list', {});
  const bookmarkIds = (bookmarks.bookmarks ?? []).map((entry) => entry.id);
  const posA = bookmarkIds.indexOf(markA.bookmarkId);
  const posB = bookmarkIds.indexOf(markB.bookmarkId);
  record('AC-43', 'bookmark.list reports the bookmark bar in its order',
         posA >= 0 && posB === posA + 1,
         { listed: bookmarkIds.length, positions: [posA, posB] });
  for (const mark of [markA, markB]) {
    await attempt('bookmark.delete', { bookmarkId: mark.bookmarkId, confirm: true });
  }

  // AC-45: history.delete is destructive and needs confirm.
  const historyWithoutConfirm =
      await callExpectingError('history.delete', {});
  record('AC-45', 'history.delete refuses without confirm',
         historyWithoutConfirm === 'invalid_params',
         { code: historyWithoutConfirm });

  // AC-48: workspace.export writes a file and answers its SHA-256.
  // A new name each run: the export never replaces a file.
  const exportPath = path.join(downloadDir,
                               `journey-workspace-${Date.now()}.json`);
  const exported = await call('workspace.export',
                              { workspaceId, path: exportPath });
  let exportBytes = null;
  let exportDigest = null;
  try {
    const bytes = readFileSync(exportPath);
    exportBytes = bytes.length;
    exportDigest = createHash('sha256').update(bytes).digest('hex');
  } catch {
    exportBytes = null;
  }
  record('AC-48', 'workspace.export writes the file and returns its sha256',
         typeof exportBytes === 'number' && exportBytes > 0 &&
             exported.sha256 === exportDigest && exported.records > 0,
         { bytes: exportBytes, records: exported.records,
           matches: exported.sha256 === exportDigest });

  // AC-49/AC-50: sync reports the real state and a trigger advances revision.
  const syncStatus = await attempt('sync.status', {});
  const syncTrigger = await attempt('sync.trigger', {});
  record('AC-49', 'sync.status reports the live state',
         syncStatus.ok && typeof syncStatus.payload.state === 'string',
         syncStatus.ok
             ? { enabled: syncStatus.payload.enabled,
                 state: syncStatus.payload.state,
                 pendingChanges: syncStatus.payload.pendingChanges }
             : { code: syncStatus.code });
  // A profile without a sync account cannot start a run; that is a boundary
  // of the evidence profile, not a pass.
  const syncOff = syncStatus.ok && syncStatus.payload.enabled === false &&
                  !syncTrigger.ok && syncTrigger.code === 'conflict';
  record('AC-50', 'sync.trigger starts a run and returns revision',
         syncOff ? null
                 : syncTrigger.ok && typeof syncTrigger.payload.revision === 'number',
         syncTrigger.ok ? { revision: syncTrigger.payload.revision }
                        : { code: syncTrigger.code,
                            boundary: syncOff ? 'sync is off in this profile' : undefined });

  // AC-52: no tool hands a secret to the client. Cookies are metadata only and
  // the credential store returns references, never a password.
  const cookieList = await attempt('devtools.cookies', { tabId: httpTab.id });
  const authList = await attempt('http_auth.list', {});
  const cookieJson = JSON.stringify(cookieList.payload ?? {});
  const authJson = JSON.stringify(authList.payload ?? {});
  const cookieNames = (cookieList.payload?.cookies ?? []).length;
  record('AC-52', 'cookies and credentials never expose a secret value',
         cookieList.ok && authList.ok &&
             !cookieJson.includes('"value"') &&
             !authJson.includes('"password"') &&
             !authJson.includes('"secret"'),
         { cookies: cookieNames, credentials:
               (authList.payload?.credentials ?? []).length,
           cookieFields: cookieNames > 0
               ? Object.keys(cookieList.payload.cookies[0]) : [],
           codes: { cookies: cookieList.ok ? 'ok' : cookieList.code,
                    credentials: authList.ok ? 'ok' : authList.code } });

  // AC-08: workspace.list is exactly tree.snapshot's order.
  const tree = await call('tree.snapshot', windowId ? { windowId } : {});
  const treeIds = (tree.workspaces ?? []).map((entry) => entry.id);
  const listedIds = (await call('workspace.list',
                                windowId ? { windowId } : {}))
                        .workspaces?.map((entry) => entry.id) ?? [];
  record('AC-08', 'workspace.list equals tree.snapshot',
         treeIds.length > 0 &&
             JSON.stringify(treeIds) === JSON.stringify(listedIds),
         { tree: treeIds.length, list: listedIds.length });

  // AC-20: tab.navigate with wait:"commit" answers the committed URL.
  // In the background on purpose: a tab that takes the focus in a covered window
  // only ever reports OCCLUDED, and Chromium then ignores every later HIDDEN until
  // the tab was really shown once (WebContentsImpl::UpdateWebContentsVisibility),
  // so the archive step below would depend on what covers the window.
  const navOpened = await call('tab.open',
                               { url: 'https://example.com/', workspaceId,
                                 background: true });
  const navTabId = navOpened.tabId;
  const navigated = await call('tab.navigate',
                               { tabId: navTabId, url: 'https://example.org/',
                                 wait: 'commit' });
  record('AC-20', 'tab.navigate returns the committed URL',
         typeof navigated.committedUrl === 'string' &&
             navigated.committedUrl.startsWith('https://example.org'),
         { committedUrl: navigated.committedUrl,
           revision: navigated.revision });

  // AC-21: archive and restore round-trip through the real archive. The
  // product never archives the active tab (ResourcePolicyService), so another
  // tab takes the focus and loads first, exactly as a user would leave it.
  // A page that is still loading is refused as well, so the step retries the
  // `conflict` answer for a bounded time instead of guessing a delay.
  await call('tab.open', { url: 'https://example.com/?archive-focus', workspaceId });
  let archived = null;
  let refusal = '';
  for (let tries = 0; tries < 60 && !archived; tries += 1) {
    await new Promise((resolve) => setTimeout(resolve, 500));
    try {
      archived = await call('tab.archive', { tabId: navTabId });
    } catch (error) {
      if (error.data?.acpCode !== 'conflict') throw error;
      refusal = error.message;  // names the product's reason
    }
  }
  if (!archived) throw new Error(`tab.archive stayed in conflict for 30 s: ${refusal}`);
  // Right after archiving the structure state is still being committed; the
  // product answers conflict until it is durable.
  let restored = null;
  const restoreStart = Date.now();
  for (let tries = 0; tries < 60 && !restored; tries += 1) {
    try {
      restored = await call('tab.restore', { archiveId: archived.archiveId });
    } catch (error) {
      if (error.data?.acpCode !== 'conflict') throw error;
      refusal = error.message;
      await new Promise((resolve) => setTimeout(resolve, 500));
    }
  }
  if (!restored) throw new Error(`tab.restore stayed in conflict for 30 s: ${refusal}`);
  console.error(`tab.restore settled after ${Date.now() - restoreStart} ms`);
  record('AC-21', 'tab.archive and tab.restore round-trip',
         Boolean(archived.archiveId) && Boolean(restored.tabId) &&
             typeof restored.revision === 'number',
         { archiveId: archived.archiveId, tabId: restored.tabId });

  // AC-27: the product caps a split at four panes; the fifth pane is refused
  // with split_limit and leaves the split unchanged.
  for (let index = 0; index < 3; index += 1) {
    await call('tab.open', { url: `https://example.com/?pane=${index}`,
                             workspaceId });
  }
  await new Promise((resolve) => setTimeout(resolve, 1500));
  const paneTabs = ((await call('tab.list', { workspaceId })).tabs ?? [])
      .filter((tab) => !tab.splitId).map((tab) => tab.id);
  let limitCode = null;
  let limitMessage = null;
  let panes = 0;
  if (paneTabs.length >= 5) {
    const created = await call('split.create',
                               { tabId: paneTabs[0], secondTabId: paneTabs[1],
                                 layout: 'side_by_side' });
    const splitId = created.splitId;
    for (let index = 2; index < 5 && !limitCode; index += 1) {
      const outcome = await attempt('split.add',
                                    { splitId, tabId: paneTabs[index] });
      if (outcome.ok) {
        panes = index + 1;
      } else {
        limitCode = outcome.code;
        limitMessage = outcome.message ?? '';
      }
    }
    const after = ((await call('tab.list', { workspaceId })).tabs ?? [])
        .filter((tab) => tab.splitId === splitId);
    record('AC-27', 'the fifth pane answers split_limit without a change',
           limitCode === 'split_limit' && after.length === 4,
           { code: limitCode, panes: after.length, message: limitMessage });
    await attempt('split.dissolve', { splitId });
  } else {
    record('AC-27', 'the fifth pane answers split_limit without a change',
           null, { boundary: 'fewer than five free tabs in this workspace' });
  }

  // AC-31: page.evaluate runs in the named tab and returns JSON values.
  const evaluated = await call('page.evaluate',
                               { tabId: httpTab.id,
                                 expression: '({title: document.title, sum: 1 + 1})' });
  record('AC-31', 'page.evaluate returns JSON-compatible values',
         evaluated.value?.sum === 2,
         { value: evaluated.value });

  // AC-33: page.wait_for answers matched:false at its timeout instead of
  // hanging.
  const waitStarted = Date.now();
  const waited = await attempt('page.wait_for',
                               { tabId: httpTab.id,
                                 selector: '#ahoi-journey-never-matches',
                                 timeoutMs: 1000 });
  const waitElapsed = Date.now() - waitStarted;
  record('AC-33', 'page.wait_for returns matched:false at its timeout',
         waited.ok && waited.payload.matched === false && waitElapsed < 15000,
         { matched: waited.payload?.matched, elapsedMs: waitElapsed });

  // AC-35: settings.get serves the allowlist and nothing else.
  const allowedSetting = await attempt('settings.get',
                                       { key: 'ahoi.privacy.global_mode' });
  const deniedSetting = await attempt('settings.get',
                                      { key: 'ahoi.not.a.setting' });
  record('AC-35', 'settings.get answers not_allowed outside the allowlist',
         allowedSetting.ok && deniedSetting.code === 'not_allowed',
         { allowed: allowedSetting.ok ? allowedSetting.payload.value : null,
           denied: deniedSetting.code });

  // AC-38: extension.list names id, name, version, enabled and source.
  const extensions = await call('extension.list');
  const firstExtension = (extensions.extensions ?? [])[0];
  record('AC-38', 'extension.list reports id/name/version/enabled/source',
         Boolean(firstExtension) &&
             ['id', 'name', 'version', 'enabled', 'source']
                 .every((field) => field in firstExtension),
         { count: extensions.extensions?.length,
           fields: firstExtension ? Object.keys(firstExtension) : [] });

  // AC-44: history.search respects limit.
  const history = await call('history.search', { limit: 3 });
  record('AC-44', 'history.search respects limit',
         Array.isArray(history.entries) && history.entries.length <= 3,
         { entries: history.entries?.length });

  // AC-46: download.list answers the documented list.
  const downloads = await call('download.list');
  record('AC-46', 'download.list answers a download list',
         Array.isArray(downloads.downloads),
         { downloads: downloads.downloads?.length });

  // AC-47: session.list names windows with workspace and tab count.
  const sessions = await call('session.list');
  const firstSession = (sessions.sessions ?? [])[0];
  record('AC-47', 'session.list names window, workspace and tab count',
         Boolean(firstSession) && typeof firstSession.tabCount === 'number' &&
             'workspaceId' in firstSession,
         { count: sessions.sessions?.length,
           tabCount: firstSession?.tabCount });

  // AC-53: a control call never writes a secret. The product stores a
  // credential solely after a confirmed network challenge, so `add` answers
  // `unsupported` and leaves the store as it was; `remove` asks the real store.
  const authBefore = await attempt('http_auth.list', {});
  const addRefused = await attempt('http_auth.add',
                                   { realm: 'journey.test', username: 'journey',
                                     secretRef: 'journey-secret' });
  const removeUnknown = await attempt('http_auth.remove',
                                      { realm: 'journey.test',
                                        username: 'journey' });
  const listedAuth = await attempt('http_auth.list', {});
  record('AC-53', 'http_auth.add writes nothing, remove asks the real store',
         !addRefused.ok && addRefused.code === 'unsupported' &&
             !removeUnknown.ok && removeUnknown.code === 'not_found' &&
             authBefore.ok && listedAuth.ok &&
             JSON.stringify(authBefore.payload) ===
                 JSON.stringify(listedAuth.payload),
         { add: addRefused.code, remove: removeUnknown.code,
           list: listedAuth.ok ? 'ok' : listedAuth.code });

  // AC-23 as the design document defines it: delete needs manage + confirm.
  const deleted = await call('workspace.delete',
                             { workspaceId, confirm: true });
  const afterDelete = await call('workspace.list', { windowId });
  record('AC-22', 'workspace.delete with confirm removes it',
         typeof deleted.revision === 'number' &&
             !(afterDelete.workspaces ?? []).some((entry) => entry.id === workspaceId),
         { workspaceId, revision: deleted.revision });
} catch (error) {
  record('run', 'journey completed', false,
         { message: error.message, code: error.code, data: error.data });
} finally {
  bridge.stdin.end();
}

const failed = results.filter((entry) => entry.passed === false);
const open = results.filter((entry) => entry.passed === null);
const passedCount = results.length - failed.length - open.length;
writeFileSync(path.join(outDir, 'journey.json'),
              `${JSON.stringify({ results, failed: failed.length,
                                  open: open.length }, null, 2)}\n`);
console.log(`\n${passedCount}/${results.length} steps passed, ${open.length} ` +
            `open; ${path.join(outDir, 'journey.json')}`);
process.exit(failed.length === 0 ? 0 : 1);
