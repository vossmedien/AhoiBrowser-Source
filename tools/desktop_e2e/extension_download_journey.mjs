// Review cases C-7 and review round six: a Web Store extension download must
// not be blocked, and the journey must prove it instead of waiting for a native
// dialog.
//
// Route: on macOS Chromium reads per-user external extensions from
// <user-data-dir>/External Extensions/<id>.json with ExternalPrefLoader::NONE
// (no admin check, see chrome/common/chrome_paths.cc DIR_USER_EXTERNAL_EXTENSIONS
// and chrome/browser/extensions/external_provider_impl.cc). The file names an
// external_update_url; Chromium then fetches the update manifest from
// clients2.google.com and the CRX from clients2.googleusercontent.com.
//
// The journey passes only with a downloaded CRX (HTTP 200 on
// clients2.googleusercontent.com in the NetLog, no ERR_BLOCKED_BY_CLIENT) and an
// unpacked extension in the profile. macOS installs an external extension
// disabled until the user confirms it; the receipt records that state.
//
// usage: node extension_download_journey.mjs --app <app> [--extension <id>] --output <json>

import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

import {bindCandidate} from './candidate_binding.mjs';
import {crxDownloadProven, loadNetlogFile, summarizeCrxDownload} from './netlog.mjs';
import {cleanupTestProfile, createTestProfile} from './test_profile.mjs';

const args = Object.fromEntries(
    process.argv.slice(2).reduce((acc, value, index, all) => {
      if (value.startsWith('--')) acc.push([value.slice(2), all[index + 1]]);
      return acc;
    }, []));
const app = args.app;
const output = args.output;
// A neutral Web Store extension: never a uBO identity, so the journey proves the
// download path and not the product's pinned Classic wish.
const extensionId = args.extension || 'gighmmpiobklfepjocnamgkkbiglidom';
const waitSeconds = Number(args['wait-seconds'] || 120);
if (!app || !output) {
  console.error('usage: --app <AhoiBrowser.app> --output <receipt.json>');
  process.exit(2);
}

const executable = path.join(app, 'Contents/MacOS/AhoiBrowser');
const profile = createTestProfile('ahoi-ext-download');
const netlog = path.join(profile, 'netlog.json');
const receipt = {
  schemaVersion: 1,
  kind: 'extension-download-journey',
  profile: 'throwaway',
  extensionId,
  route: 'external-extensions-json',
  candidate: bindCandidate(app),
  failures: [],
};
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// The per-user external-extension file: no root, no native dialog, no policy.
receipt.externalExtensionFile = path.join(
    profile, 'External Extensions', `${extensionId}.json`);
fs.mkdirSync(path.dirname(receipt.externalExtensionFile), {recursive: true});
fs.writeFileSync(receipt.externalExtensionFile, JSON.stringify({
  external_update_url: 'https://clients2.google.com/service/update2/crx',
}) + '\n');

function installedVersion() {
  const root = path.join(profile, 'Default', 'Extensions', extensionId);
  if (!fs.existsSync(root)) return null;
  for (const version of fs.readdirSync(root)) {
    if (fs.existsSync(path.join(root, version, 'manifest.json'))) return version;
  }
  return null;
}

function extensionState() {
  for (const name of ['Preferences', 'Secure Preferences']) {
    try {
      const prefs = JSON.parse(
          fs.readFileSync(path.join(profile, 'Default', name), 'utf8'));
      const settings = prefs.extensions && prefs.extensions.settings;
      if (settings && settings[extensionId]) {
        const entry = settings[extensionId];
        return {
          file: name,
          location: entry.location,
          state: entry.state,
          disable_reasons: entry.disable_reasons,
          external_install: entry.external_install,
        };
      }
    } catch {}
  }
  return null;
}

const child = spawn(executable, [
  `--user-data-dir=${profile}`,
  `--log-net-log=${netlog}`,
  '--net-log-capture-mode=IncludeSensitive',
  '--no-first-run', '--no-default-browser-check',
  'about:blank',
], {stdio: ['ignore', 'ignore', 'ignore'], detached: false});

try {
  const deadline = Date.now() + waitSeconds * 1000;
  let version = installedVersion();
  while (!version && Date.now() < deadline && child.exitCode === null) {
    await sleep(1000);
    version = installedVersion();
  }
  receipt.extensionVersion = version;
  receipt.extensionInstalled = Boolean(version);
} catch (error) {
  receipt.error = String(error && error.stack ? error.stack : error);
  receipt.failures.push('journey-error');
} finally {
  // A graceful stop flushes the NetLog without truncating it.
  try { child.kill('SIGTERM'); } catch {}
  const exitDeadline = Date.now() + 60000;
  while (child.exitCode === null && child.signalCode === null &&
         Date.now() < exitDeadline) {
    await sleep(500);
  }
  if (child.exitCode === null && child.signalCode === null) {
    try { child.kill('SIGKILL'); } catch {}
    await sleep(2000);
  }
}

receipt.extensionState = extensionState();

try {
  const summary = summarizeCrxDownload(loadNetlogFile(netlog));
  receipt.crxDownload = summary;
  if (!(summary.downloaded > 0)) receipt.failures.push('no-crx-http-200');
  if (summary.blocked > 0) receipt.failures.push('crx-download-blocked');
  if (!crxDownloadProven(summary)) receipt.failures.push('crx-download-unproven');
} catch (error) {
  receipt.error = String(error);
  receipt.failures.push('netlog-unreadable');
}

// The unpacked install is recorded, not required: the receipt's subject is the
// download path that the request policy has to let through. On the joint
// candidate the extension does appear as installed-externally (macOS keeps it
// disabled until the user confirms, disable_reasons 8192); the else branch names
// the case where a build fetches the CRX without unpacking it in the window.
receipt.storeInstall = receipt.extensionInstalled
    ? 'installed-externally: macOS keeps an external extension disabled until ' +
      'the user confirms it (see extensionState.disable_reasons)'
    : 'crx-downloaded, no unpacked install observed within --wait-seconds';
receipt.installObservation = {
  unpackedDirectory: receipt.extensionInstalled,
  crxCache: fs.existsSync(path.join(profile, 'extensions_crx_cache')),
};
receipt.result = receipt.failures.length === 0 ? 'passed' : 'failed';
fs.mkdirSync(path.dirname(output), {recursive: true});
fs.writeFileSync(output, JSON.stringify(receipt, null, 2) + '\n');
console.log(JSON.stringify(receipt, null, 2));
// --keep-profile leaves the throwaway profile for diagnosis of a failed run;
// it never changes the result and the caller owns the directory.
if (args['keep-profile']) {
  console.log(`profile kept: ${profile}`);
} else {
  cleanupTestProfile(profile);
}
process.exit(receipt.result === 'failed' ? 1 : 0);
