// Throwaway-profile lifecycle for E2E runs: a crashed run must not leave a
// browser window or a profile behind, and no cleanup may ever touch a path
// outside the temporary directory.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

// mkdtempSync appends six random characters; the journey prefixes are
// "ahoi-<name>". Only such a directory may be created or removed.
const PROFILE_NAME = /^ahoi-[a-z-]+-[A-Za-z0-9]{6}$/;

export function assertTestProfile(profile) {
  const absolute = path.resolve(profile);
  const parent = fs.realpathSync(path.dirname(absolute));
  const temporary = fs.realpathSync(os.tmpdir());
  if (parent !== temporary) {
    throw new Error(
        `refusing to touch ${absolute}: not directly below ${temporary}`);
  }
  const name = path.basename(absolute);
  if (!PROFILE_NAME.test(name)) {
    throw new Error(`refusing to touch ${absolute}: name must look like ahoi-<name>-XXXXXX`);
  }
  if (fs.existsSync(absolute)) {
    if (fs.lstatSync(absolute).isSymbolicLink()) {
      throw new Error(`refusing to touch ${absolute}: it is a symbolic link`);
    }
    if (fs.realpathSync(absolute) !== path.join(parent, name)) {
      throw new Error(`refusing to touch ${absolute}: it resolves elsewhere`);
    }
  }
  return absolute;
}

export function createTestProfile(prefix) {
  if (!/^ahoi-[a-z-]+$/.test(prefix)) {
    throw new Error(`test profile prefix must look like "ahoi-<name>", got "${prefix}"`);
  }
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), `${prefix}-`));
  return assertTestProfile(profile);
}

function escapeRegExp(text) {
  return text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

export function cleanupTestProfile(profile) {
  // Throws (and deletes nothing) unless the path is a journey profile directly
  // inside the temporary directory.
  const safe = assertTestProfile(profile);
  // Kill anything still bound to this exact profile path (a parent that died
  // without reaping its children would otherwise keep a window open). The path
  // is a regex for pkill, so metacharacters must be escaped.
  try {
    execFileSync('pkill', ['-f', escapeRegExp(safe)], {stdio: 'ignore'});
  } catch {}
  try {
    fs.rmSync(safe, {recursive: true, force: true});
  } catch {}
}
