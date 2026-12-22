// Command line: options, token resolution, socket preflight, --list-tools and
// the stdio run. Nothing is ever written to stdout except JSON-RPC (or the
// --list-tools JSON); all diagnostics go to stderr.
import { execFile } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { promisify } from 'node:util';
import { AcpClient } from './acp-client.mjs';
import { AcpError, mcpErrorFromAcp } from './errors.mjs';
import { McpStdioServer } from './mcp-server.mjs';
import { BRIDGE_TOOLS, callBridgeTool } from './bridge-tools.mjs';
import {
  chooseProfile,
  listProfiles,
  profileTokenFile,
  tokenDirectory,
  tokenFits,
  userDataDir,
} from './profiles.mjs';
import { bridgeTools, defaultSchemaPath, loadControlContract } from './schema.mjs';
import { defaultValueDirectory, redactText, redactValue } from './secrets.mjs';

export const EXIT_OK = 0;
export const EXIT_INTERNAL = 1;
export const EXIT_SETUP = 2;
// The control token is the only real boundary of the socket (getpeereid only
// checks the UID), so an unusable token is its own, explicit failure.
export const EXIT_TOKEN = 3;

const DEFAULT_TIMEOUT_MS = 30000;
const KEYCHAIN_SERVICE = 'app.ahoibrowser.control';
const KEYCHAIN_TIMEOUT_MS = 5000;
// --store-token waits for the user to answer the macOS keychain dialog.
const KEYCHAIN_CONSENT_TIMEOUT_MS = 120000;
const TOKEN_FILE_MAX_BYTES = 4096;
const PACKAGE = JSON.parse(
  fs.readFileSync(new URL('../package.json', import.meta.url), 'utf8'),
);
const execFileAsync = promisify(execFile);

const VALUE_FLAGS = new Map([
  ['--socket', 'socket'],
  ['--profile', 'profile'],
  ['--token-file', 'tokenFile'],
  ['--token', 'token'],
  ['--keychain-account', 'keychainAccount'],
  ['--keychain-binary', 'keychainBinary'],
  ['--schema', 'schema'],
  ['--client', 'client'],
  ['--timeout', 'timeout'],
]);

const USAGE = `ahoi-mcp ${PACKAGE.version} - MCP stdio bridge for AhoiBrowser (ACP/1)

Usage: ahoi-mcp [options]
       ahoi-mcp --qa [--list-tools | --save-images]  Disposable headless Ahoi, no ACP profile

  --profile <name>  Profile directory or display name, e.g. "Profile 2".
                    Default: the only open profile with control enabled. With
                    several, choose one here or with the tool bridge.profile.
  --socket <path>   Fixed ACP/1 UNIX socket instead of a profile
                    (or AHOI_CONTROL_SOCKET)
  --token-file <path>  File with the control token, mode 0600. Default:
                    ~/.config/ahoi/tokens/<profile directory>.token, then
                    ~/.config/ahoi/control.token, then the keychain
  --store-token     Copy the profile's token from the keychain to its token
                    file and exit. macOS asks for permission.
  --show-secrets    Do not hide known credentials in tool results
  --keychain-account <name>  Keychain account of the token
                    (default: AHOI_CONTROL_KEYCHAIN_ACCOUNT, else the token ID
                    of the profile). The token is read with
                    "security find-generic-password -s ${KEYCHAIN_SERVICE}".
  --schema <path>   Tool contract. Default: <repo>/schemas/control-tools.json
  --client <name>   Client name reported in session.hello (max 80 characters)
  --timeout <ms>    Per-call timeout in milliseconds (default: ${DEFAULT_TIMEOUT_MS})
  --list-tools      Print the MCP tool list as JSON and exit (needs no socket)
  --version         Print the bridge version
  --help, -h        Print this help

  --token <token>   Test path only: token from argv, warns on stderr. Use the
                    keychain or --token-file instead; argv is readable by every
                    process of this user.
  --keychain-binary <path>  Test path only: "security" replacement.

Exit codes: 0 ok, 1 unexpected error, 2 setup error (socket or schema),
3 no usable control token.`;

class UsageError extends Error {}

export class SetupError extends Error {}

export class TokenError extends Error {}

function parseArgs(argv) {
  const options = {
    socket: undefined,
    profile: undefined,
    tokenFile: undefined,
    token: undefined,
    keychainAccount: undefined,
    keychainBinary: undefined,
    schema: undefined,
    client: undefined,
    timeout: undefined,
    listTools: false,
    storeToken: false,
    showSecrets: false,
    help: false,
    version: false,
  };
  for (let index = 0; index < argv.length; index += 1) {
    const argument = argv[index];
    const separator = argument.indexOf('=');
    const flag = separator > 0 ? argument.slice(0, separator) : argument;
    if (VALUE_FLAGS.has(flag)) {
      let value = separator > 0 ? argument.slice(separator + 1) : undefined;
      if (value === undefined) {
        index += 1;
        value = argv[index];
      }
      if (value === undefined || value.length === 0) {
        throw new UsageError(`${flag} requires a value`);
      }
      options[VALUE_FLAGS.get(flag)] = value;
      continue;
    }
    switch (flag) {
      case '--list-tools':
        options.listTools = true;
        break;
      case '--store-token':
        options.storeToken = true;
        break;
      case '--show-secrets':
        options.showSecrets = true;
        break;
      case '--version':
        options.version = true;
        break;
      case '--help':
      case '-h':
        options.help = true;
        break;
      default:
        throw new UsageError(`unknown argument: ${argument}`);
    }
  }
  options.timeoutMs = parseTimeout(options.timeout);
  return options;
}

function parseTimeout(value) {
  if (value === undefined) return DEFAULT_TIMEOUT_MS;
  const timeoutMs = Number(value);
  if (!Number.isFinite(timeoutMs) || timeoutMs <= 0) {
    throw new UsageError('--timeout must be a positive number of milliseconds');
  }
  return Math.trunc(timeoutMs);
}

export function assertSocketAvailable(socketPath) {
  let stats;
  try {
    stats = fs.statSync(socketPath);
  } catch (error) {
    throw new SetupError(
      `AhoiBrowser control socket not found at ${socketPath} ` +
        `(${error.code ?? error.message}). Enable the control surface in the ` +
        'AhoiBrowser settings, start the browser, or pass --socket / set ' +
        'AHOI_CONTROL_SOCKET.',
    );
  }
  if (!stats.isSocket()) {
    throw new SetupError(
      `AhoiBrowser control path ${socketPath} exists but is not a UNIX socket.`,
    );
  }
}

/** Keychain account that belongs to a socket path: the profile directory. */
function profileName(socketPath) {
  return path.basename(path.dirname(socketPath));
}

function readTokenFile(filePath) {
  let stats;
  try {
    stats = fs.statSync(filePath);
  } catch (error) {
    throw new TokenError(
      `cannot read token file ${filePath}: ${error.message}`,
    );
  }
  if (!stats.isFile()) {
    throw new TokenError(`token file ${filePath} is not a regular file`);
  }
  // The token is the only boundary of the socket; a world-readable file
  // would hand it to every process of this user.
  if ((stats.mode & 0o077) !== 0) {
    throw new TokenError(
      `token file ${filePath} is accessible by group or others; ` +
        `run "chmod 600 ${filePath}"`,
    );
  }
  if (stats.size > TOKEN_FILE_MAX_BYTES) {
    throw new TokenError(
      `token file ${filePath} is larger than ${TOKEN_FILE_MAX_BYTES} bytes`,
    );
  }
  const token = fs.readFileSync(filePath, 'utf8').trim();
  if (token.length === 0) {
    throw new TokenError(`token file ${filePath} is empty`);
  }
  return token;
}

/**
 * Reads the token from the macOS keychain. execFile (no shell) keeps the
 * value out of any command string, and stdout stays captured in-process: the
 * token never reaches the bridge's own stdout.
 */
async function lookupKeychainToken({
  binary,
  account,
  timeout = KEYCHAIN_TIMEOUT_MS,
}) {
  try {
    const { stdout } = await execFileAsync(
      binary,
      ['find-generic-password', '-s', KEYCHAIN_SERVICE, '-a', account, '-w'],
      { encoding: 'utf8', timeout, maxBuffer: 64 * 1024 },
    );
    const token = stdout.trim();
    if (token.length === 0) return { reason: 'keychain entry is empty' };
    return { token };
  } catch (error) {
    const detail =
      String(error.stderr ?? '').trim().split('\n')[0] || error.message;
    return { reason: `keychain lookup failed (${detail})` };
  }
}

/**
 * Token sources, strongest first: --token-file, explicit --token (test path),
 * keychain, AHOI_CONTROL_TOKEN only as a test path after an empty keychain.
 * There is deliberately no argv/env default: both are readable by every
 * process of the same UID.
 */
export async function resolveToken({
  options,
  env,
  socketPath,
  stderr,
  label = 'ahoi-mcp',
}) {
  if (options.tokenFile) return readTokenFile(options.tokenFile);
  if (options.token) {
    stderr.write(
      `${label}: warning: token from --token; argv is readable by every ` +
        'process of this user. Use the keychain or --token-file.\n',
    );
    return options.token;
  }
  const account =
    options.keychainAccount ??
    env.AHOI_CONTROL_KEYCHAIN_ACCOUNT ??
    profileName(socketPath);
  const keychain = await lookupKeychainToken({
    binary: options.keychainBinary ?? 'security',
    account,
  });
  if (keychain.token) return keychain.token;
  if (env.AHOI_CONTROL_TOKEN) {
    stderr.write(
      `${label}: warning: token from AHOI_CONTROL_TOKEN; every process of ` +
        'this user can read it. Use the keychain or --token-file.\n',
    );
    return env.AHOI_CONTROL_TOKEN;
  }
  throw new TokenError(
    `no control token for profile "${account}": ${keychain.reason}. Store ` +
      `it with "security add-generic-password -s ${KEYCHAIN_SERVICE} ` +
      `-a ${account} -w" (the UI shows it once) or pass --token-file <path> ` +
      'with mode 0600.',
  );
}

/**
 * Token of a profile found by listProfiles. Every candidate is compared with
 * the hash in the profile first, so a token never reaches a foreign profile.
 */
export async function resolveProfileToken({ options, env, profile, stderr, label }) {
  if (options.tokenFile || options.token) {
    const token = await resolveToken({
      options, env, socketPath: profile.socketPath, stderr, label,
    });
    if (tokenFits(profile, token)) return token;
    throw new TokenError(
      `the given token does not belong to profile "${profile.directory}"`,
    );
  }
  const tokenDir = tokenDirectory(env);
  const own = profileTokenFile(profile.directory, tokenDir);
  for (const filePath of [own, path.join(tokenDir, 'control.token')]) {
    if (!fs.existsSync(filePath)) continue;
    const token = readTokenFile(filePath);
    if (tokenFits(profile, token)) return token;
  }
  const accounts = options.keychainAccount ?? env.AHOI_CONTROL_KEYCHAIN_ACCOUNT;
  for (const account of accounts ? [accounts] : profile.tokens.map(({ id }) => id)) {
    const { token } = await lookupKeychainToken({
      binary: options.keychainBinary ?? 'security',
      account,
      timeout: options.storeToken ? KEYCHAIN_CONSENT_TIMEOUT_MS : undefined,
    });
    if (token && tokenFits(profile, token)) return token;
  }
  throw new TokenError(
    `no control token for profile "${profile.directory}". Run once: ` +
      `ahoi-mcp --store-token --profile "${profile.directory}" ` +
      `(macOS asks for permission), or save the token in ${own} with mode 0600.`,
  );
}

/** Profile choice of one bridge process; re-read before every connection. */
function createSession({ options, env, stderr, fixed, label }) {
  const session = {
    fixed,
    profile: options.profile,
    token: undefined,
    profiles: () => listProfiles(userDataDir(env)),
    async endpoint() {
      const profile = chooseProfile(await session.profiles(), session.profile);
      const token = await resolveProfileToken({
        options, env, profile, stderr, label,
      });
      // Keep the choice, so a second profile opened later changes nothing.
      session.profile = profile.directory;
      session.token = token;
      return { socketPath: profile.socketPath, token };
    },
  };
  return session;
}

/** Shared by ahoi-cli: a fixed socket, else the profile. */
export async function resolveEndpoint({ options, env, stderr, label }) {
  const socketPath = options.socket ?? env.AHOI_CONTROL_SOCKET;
  if (!socketPath) {
    return createSession({ options, env, stderr, fixed: false, label }).endpoint();
  }
  const token = await resolveToken({ options, env, socketPath, stderr, label });
  assertSocketAvailable(socketPath);
  return { socketPath, token };
}

async function storeToken({ options, env, stderr }) {
  const session = createSession({ options, env, stderr, fixed: false });
  const profile = chooseProfile(await session.profiles(), options.profile);
  const token = await resolveProfileToken({ options, env, profile, stderr });
  const filePath = profileTokenFile(profile.directory, tokenDirectory(env));
  fs.mkdirSync(path.dirname(filePath), { recursive: true, mode: 0o700 });
  const temporary = `${filePath}.${process.pid}.tmp`;
  fs.writeFileSync(temporary, token, { flag: 'wx', mode: 0o600 });
  fs.renameSync(temporary, filePath);
  stderr.write(`ahoi-mcp: token file written: ${filePath}\n`);
}

export async function main(
  argv = process.argv.slice(2),
  { env = process.env, stdout = process.stdout, stderr = process.stderr } = {},
) {
  let options;
  try {
    options = parseArgs(argv);
  } catch (error) {
    stderr.write(`ahoi-mcp: ${error.message}\n\n${USAGE}\n`);
    return EXIT_SETUP;
  }
  if (options.help) {
    stdout.write(`${USAGE}\n`);
    return EXIT_OK;
  }
  if (options.version) {
    stdout.write(`${PACKAGE.version}\n`);
    return EXIT_OK;
  }

  let tools;
  try {
    tools = [
      ...bridgeTools(loadControlContract(options.schema ?? defaultSchemaPath())),
      ...BRIDGE_TOOLS,
    ];
  } catch (error) {
    stderr.write(`ahoi-mcp: ${error.message}\n`);
    return EXIT_SETUP;
  }
  if (options.listTools) {
    stdout.write(`${JSON.stringify({ tools }, null, 2)}\n`);
    return EXIT_OK;
  }

  if (options.storeToken) {
    try {
      await storeToken({ options, env, stderr });
      return EXIT_OK;
    } catch (error) {
      stderr.write(`ahoi-mcp: ${error.message}\n`);
      return error instanceof TokenError ? EXIT_TOKEN : EXIT_SETUP;
    }
  }

  // A fixed socket is checked right away. A profile is looked up on the first
  // call instead: clients show a tool error, but hide why a server exited.
  const fixed = Boolean(options.socket ?? env.AHOI_CONTROL_SOCKET);
  const session = createSession({ options, env, stderr, fixed });
  let endpoint;
  if (fixed) {
    try {
      endpoint = await resolveEndpoint({ options, env, stderr });
      session.token = endpoint.token;
    } catch (error) {
      stderr.write(`ahoi-mcp: ${error.message}\n`);
      if (error instanceof TokenError) return EXIT_TOKEN;
      if (error instanceof SetupError) return EXIT_SETUP;
      throw error;
    }
  }

  const log = (message) => stderr.write(`ahoi-mcp: ${message}\n`);
  const client = new AcpClient({
    ...endpoint,
    resolveEndpoint: fixed ? null : session.endpoint,
    clientName: () => options.client ?? server.clientLabel(),
    timeoutMs: options.timeoutMs,
    log,
  });
  const hide = (value) =>
    options.showSecrets ? value : redactValue(value, [session.token]);
  const valueDir = defaultValueDirectory(env);
  const server = new McpStdioServer({
    tools,
    serverInfo: { name: 'ahoi-mcp', version: PACKAGE.version },
    input: process.stdin,
    output: stdout,
    log,
    callTool: async (name, args) => {
      try {
        return hide(
          name.startsWith('bridge.')
            ? await callBridgeTool(name, args, { session, client, valueDir })
            : await client.call(name, args),
        );
      } catch (error) {
        if (!options.showSecrets) {
          error.message = redactText(String(error.message), [session.token]);
          if (error.data !== undefined) error.data = hide(error.data);
        }
        throw error instanceof AcpError ? mcpErrorFromAcp(error) : error;
      }
    },
  });

  // ACP event notifications become MCP notifications so a client that called
  // events.subscribe actually receives them.
  client.onNotification = (message) => {
    server.notify('notifications/ahoi/event', hide(message.params ?? {}));
  };
  // The browser ended the old connection's subscriptions with it, and a client
  // that relies on events has to know.
  client.onReconnect = () => {
    log('reconnected; event subscriptions of the old connection are gone');
    server.notify('notifications/ahoi/reconnected', {
      subscriptionsLost: true,
    });
  };

  try {
    await server.run();
  } finally {
    client.close();
  }
  return EXIT_OK;
}
