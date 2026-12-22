// Finds the AhoiBrowser profile to talk to and the token that belongs to it.
// The browser stores only the token's hash in the profile, so a token can be
// matched locally before it is ever sent to a socket.
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';

const PROBE_TIMEOUT_MS = 1000;
const ENABLE_HINT =
  'Turn it on in AhoiBrowser under Settings > Control, in the profile you want to use.';

export class ProfileError extends Error {}

export function userDataDir(env = process.env, home = os.homedir()) {
  return (
    env.AHOI_USER_DATA_DIR ??
    path.join(home, 'Library', 'Application Support', 'AhoiBrowser')
  );
}

export function tokenDirectory(env = process.env, home = os.homedir()) {
  return env.AHOI_CONTROL_TOKEN_DIR ?? path.join(home, '.config', 'ahoi');
}

/** Token file of one profile; `control.token` stays valid as a shared file. */
export function profileTokenFile(directory, tokenDir) {
  return path.join(tokenDir, 'tokens', `${directory}.token`);
}

function readJson(filePath) {
  try {
    return JSON.parse(fs.readFileSync(filePath, 'utf8'));
  } catch {
    return null;
  }
}

/** A crashed browser leaves its socket file behind, so existence is no proof. */
function answers(socketPath) {
  return new Promise((resolve) => {
    const socket = net.createConnection({ path: socketPath });
    const finish = (result) => {
      clearTimeout(timer);
      socket.destroy();
      resolve(result);
    };
    const timer = setTimeout(() => finish(false), PROBE_TIMEOUT_MS);
    socket.once('connect', () => finish(true));
    socket.once('error', () => finish(false));
  });
}

/** Profiles with control turned on, and whether their socket answers. */
export async function listProfiles(dataDir) {
  let entries;
  try {
    entries = fs.readdirSync(dataDir, { withFileTypes: true });
  } catch {
    return [];
  }
  const names = readJson(path.join(dataDir, 'Local State'))?.profile?.info_cache;
  const profiles = await Promise.all(
    entries
      .filter((entry) => entry.isDirectory())
      .map(async ({ name: directory }) => {
        const root = path.join(dataDir, directory);
        const control = readJson(path.join(root, 'Preferences'))?.ahoi?.control;
        const socketPath = path.join(root, 'control.sock');
        const running = fs.existsSync(socketPath) && (await answers(socketPath));
        if (!running && control?.enabled !== true) return null;
        const tokens = Object.entries(control?.tokens ?? {})
          .filter(([, record]) => typeof record?.hash === 'string')
          .map(([id, record]) => ({ id, hash: record.hash }));
        return {
          directory,
          name: names?.[directory]?.name ?? directory,
          running,
          socketPath,
          tokens,
        };
      }),
  );
  return profiles
    .filter(Boolean)
    .sort((a, b) => a.directory.localeCompare(b.directory));
}

function label(profile) {
  return profile.name === profile.directory
    ? `"${profile.directory}"`
    : `"${profile.directory}" (${profile.name})`;
}

/** Picks one profile or explains why it cannot; it never guesses. */
export function chooseProfile(profiles, wanted) {
  if (wanted) {
    const match =
      profiles.filter((profile) => profile.directory === wanted);
    const found = match.length > 0
      ? match
      : profiles.filter((profile) => profile.name === wanted);
    if (found.length > 1) {
      throw new ProfileError(
        `several profiles are named "${wanted}"; use the directory name: ` +
          `${found.map(label).join(', ')}.`,
      );
    }
    if (found.length === 0) {
      throw new ProfileError(
        `control is not enabled in profile "${wanted}". ${ENABLE_HINT}`,
      );
    }
    if (!found[0].running) {
      throw new ProfileError(
        `profile ${label(found[0])} has control enabled but is not open. ` +
          'Open a window of this profile.',
      );
    }
    return found[0];
  }
  const running = profiles.filter((profile) => profile.running);
  if (running.length === 1) return running[0];
  if (running.length > 1) {
    throw new ProfileError(
      `control is active in several profiles: ${running.map(label).join(', ')}. ` +
        'Choose one with the tool bridge.profile or start with --profile <name>.',
    );
  }
  if (profiles.length > 0) {
    throw new ProfileError(
      `no profile with control is open. Enabled in: ` +
        `${profiles.map(label).join(', ')}. Open one of them.`,
    );
  }
  throw new ProfileError(`control is not enabled in any profile. ${ENABLE_HINT}`);
}

/** True if the browser would accept this token for the profile. */
export function tokenFits(profile, token) {
  const hash = createHash('sha256').update(token).digest('base64url');
  return profile.tokens.some((entry) => entry.hash.replace(/=+$/, '') === hash);
}
