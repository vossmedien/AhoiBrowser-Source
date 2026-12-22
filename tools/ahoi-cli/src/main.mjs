// `ahoi`: a short command line for the AhoiBrowser control surface. It speaks
// ACP/1 over the same per-profile UNIX socket as the MCP bridge, with the same
// token and therefore the same scopes; it opens no port of its own. Results
// that carry page content are cleaned before they reach the terminal, and the
// token is never printed.
import fs from 'node:fs';
import { AcpClient } from '../../ahoi-mcp/src/acp-client.mjs';
import { resolveEndpoint, SetupError, TokenError } from '../../ahoi-mcp/src/cli.mjs';
import { AcpError } from '../../ahoi-mcp/src/errors.mjs';
import { ProfileError } from '../../ahoi-mcp/src/profiles.mjs';
import { runEvents } from './events.mjs';
import {
  cleanText,
  formatBatch,
  formatChanges,
  formatSnapshot,
  formatTabs,
  redact,
  toJson,
} from './output.mjs';
import { installSkill, inspectTarget, SkillError, skillTargets } from './skill.mjs';

export const EXIT_OK = 0;
export const EXIT_FAILED = 1;
export const EXIT_SETUP = 2;
export const EXIT_TOKEN = 3;

const PACKAGE = JSON.parse(
  fs.readFileSync(new URL('../package.json', import.meta.url), 'utf8'),
);
const REF = /^e[1-9][0-9]{0,9}$/;
const MAX_INPUT_BYTES = 4 * 1024 * 1024;

const USAGE = `Usage: ahoi [options] <command> [arguments]

Commands:
  tabs                                List tabs: id, flags, title, url
  snapshot <tabId> [--interactive] [--max-chars N] [--role R] [--text T]
           [--frame F]                Accessibility tree with refs (e12)
  click <tabId> <ref|selector>        Click; prints what changed
  type <tabId> <ref|selector> <text> [--clear]
  key <tabId> <key> [--ref R] [--modifiers alt,ctrl,meta,shift]
  batch <json|file|-> [--tab T] [--continue]
                                      Several tool calls in one call; --tab
                                      fills tabId into page.* steps without one
  call <method> [json|-]              Any control tool, JSON in and out
  events <event>... [--full-urls] [--count N] [--exec <program> [args...]]
                                      One JSON line per event, or start the
                                      program per event with the JSON on stdin
  skill install|update|status [--target claude|codex|all] [--dir <path>]

Options:
  --profile <name>           Profile directory or display name (default: the
                             only open profile with control enabled)
  --socket <path>            Fixed ACP/1 socket instead of a profile
                             (or AHOI_CONTROL_SOCKET)
  --token-file <path>        Control token file, mode 0600
  --keychain-account <name>  Keychain account of the token (default: the
                             token ID of the profile)
  --client <name>            Name the sidebar shows (default: AHOI_CLIENT_NAME
                             or "ahoi")
  --timeout <ms>             Per-call timeout (default 30000)
  --json                     Print the raw result as JSON
  --verbose                  Connection details on stderr
  --help, --version

Exit codes: 0 ok, 1 the call failed (or a batch step failed), 2 usage or
setup error, 3 no usable control token.`;

class UsageError extends Error {}

const VALUE_OPTIONS = new Set([
  '--profile', '--socket', '--token-file', '--keychain-account', '--client', '--timeout',
  '--max-chars', '--role', '--text', '--frame', '--ref', '--modifiers',
  '--tab', '--count', '--target', '--dir',
]);
const BOOL_OPTIONS = new Set([
  '--json', '--verbose', '--help', '-h', '--version', '--interactive',
  '--clear', '--continue', '--full-urls',
]);

/** Splits argv into options and positionals; `--exec` takes the rest. */
export function parseArgs(argv) {
  const options = {};
  const positionals = [];
  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    if (arg === '--') {
      positionals.push(...argv.slice(i + 1));
      break;
    }
    if (arg === '--exec') {
      options.exec = argv.slice(i + 1);
      if (options.exec.length === 0) throw new UsageError('--exec needs a program');
      break;
    }
    if (VALUE_OPTIONS.has(arg)) {
      if (i + 1 >= argv.length) throw new UsageError(`${arg} needs a value`);
      options[arg.slice(2)] = argv[i + 1];
      i += 1;
    } else if (BOOL_OPTIONS.has(arg)) {
      options[arg.replace(/^-+/, '')] = true;
    } else if (arg.startsWith('--')) {
      throw new UsageError(`unknown option ${arg}`);
    } else {
      positionals.push(arg);
    }
  }
  return { options, positionals };
}

function positiveInt(value, name) {
  const number = Number(value);
  if (!Number.isInteger(number) || number <= 0) {
    throw new UsageError(`${name} must be a positive integer`);
  }
  return number;
}

function parseJson(text, what) {
  try {
    return JSON.parse(text);
  } catch (error) {
    throw new UsageError(`${what} is not valid JSON: ${error.message}`);
  }
}

/** Inline JSON, `-` for stdin, or a file path. */
function readJsonArgument(arg, what, stdin) {
  if (arg === undefined) throw new UsageError(`${what} is missing`);
  let text = arg;
  if (arg === '-') {
    text = fs.readFileSync(stdin ?? 0, 'utf8');
  } else if (!/^\s*[[{]/.test(arg)) {
    const stats = fs.statSync(arg, { throwIfNoEntry: false });
    if (!stats?.isFile()) throw new UsageError(`${what}: no such file ${arg}`);
    if (stats.size > MAX_INPUT_BYTES) throw new UsageError(`${what}: file too large`);
    text = fs.readFileSync(arg, 'utf8');
  }
  return parseJson(text, what);
}

function targetParams(arg) {
  if (arg === undefined) throw new UsageError('a ref (e12) or a selector is missing');
  return REF.test(arg) ? { ref: arg } : { selector: arg };
}

export function batchParams(input, { tab, stopOnError }) {
  const request = Array.isArray(input) ? { steps: input } : { ...input };
  if (!Array.isArray(request.steps)) {
    throw new UsageError('batch input must be a list of steps or {"steps": [...]}');
  }
  if (tab) {
    request.steps = request.steps.map((step) => {
      if (!step || typeof step !== 'object' || !String(step.method).startsWith('page.')) {
        return step;
      }
      const params = { ...(step.params ?? {}) };
      if (params.tabId === undefined) params.tabId = tab;
      return { ...step, params };
    });
  }
  if (stopOnError === false) request.stopOnError = false;
  return request;
}

/** The ACP call for a command, or null for commands without one. */
export function planCall(command, positionals, options, stdin) {
  const [a, b, c] = positionals;
  switch (command) {
    case 'tabs':
      return { method: 'tab.list', params: {} };
    case 'snapshot': {
      if (!a) throw new UsageError('snapshot needs a tabId');
      const params = { tabId: a };
      if (options.interactive) params.interactive = true;
      if (options['max-chars']) params.maxChars = positiveInt(options['max-chars'], '--max-chars');
      if (options.role) params.role = options.role;
      if (options.text) params.text = options.text;
      if (options.frame) params.frameId = options.frame;
      return { method: 'page.snapshot', params };
    }
    case 'click':
      if (!a) throw new UsageError('click needs a tabId');
      return { method: 'page.click', params: { tabId: a, ...targetParams(b) } };
    case 'type': {
      if (!a) throw new UsageError('type needs a tabId');
      if (c === undefined) throw new UsageError('type needs the text');
      const params = { tabId: a, ...targetParams(b), text: c };
      if (options.clear) params.clear = true;
      return { method: 'page.type', params };
    }
    case 'key': {
      if (!a || !b) throw new UsageError('key needs a tabId and a key');
      const params = { tabId: a, key: b };
      if (options.ref) params.ref = options.ref;
      if (options.modifiers) params.modifiers = options.modifiers.split(',').filter(Boolean);
      return { method: 'page.key', params };
    }
    case 'batch':
      return {
        method: 'batch',
        params: batchParams(readJsonArgument(a, 'batch steps', stdin), {
          tab: options.tab,
          stopOnError: options.continue ? false : undefined,
        }),
      };
    case 'call': {
      if (!a) throw new UsageError('call needs a method');
      const params = b === undefined ? {} : readJsonArgument(b, 'params', stdin);
      if (!params || typeof params !== 'object' || Array.isArray(params)) {
        throw new UsageError('params must be a JSON object');
      }
      return { method: a, params };
    }
    default:
      return null;
  }
}

function formatResult(command, result, params) {
  switch (command) {
    case 'tabs':
      return formatTabs(result).join('\n');
    case 'snapshot':
      return formatSnapshot(result);
    case 'click':
    case 'type':
    case 'key':
      return formatChanges(result?.changes).join('\n');
    case 'batch':
      return formatBatch(result, params?.steps);
    default:
      return toJson(result);
  }
}

function runSkill(positionals, options, { env, stdout, stderr }) {
  const [action] = positionals;
  if (!['install', 'update', 'status'].includes(action)) {
    throw new UsageError('skill needs install, update or status');
  }
  const all = skillTargets(env);
  const target = options.target ?? 'all';
  let dirs;
  if (options.dir) {
    dirs = { custom: options.dir };
  } else if (target === 'all') {
    dirs = all;
  } else if (all[target]) {
    dirs = { [target]: all[target] };
  } else {
    throw new UsageError('--target must be claude, codex or all');
  }
  let code = EXIT_OK;
  for (const [name, dir] of Object.entries(dirs)) {
    try {
      const state =
        action === 'status' ? inspectTarget(dir).state : installSkill(dir, action);
      stdout.write(`${name}: ${state} (${dir})\n`);
    } catch (error) {
      if (!(error instanceof SkillError)) throw error;
      stderr.write(`ahoi: ${name}: ${error.message}\n`);
      code = EXIT_SETUP;
    }
  }
  return code;
}

export async function main(
  argv = process.argv.slice(2),
  {
    env = process.env,
    stdout = process.stdout,
    stderr = process.stderr,
    stdin,
    signal,
  } = {},
) {
  let parsed;
  try {
    parsed = parseArgs(argv);
  } catch (error) {
    stderr.write(`ahoi: ${error.message}\n\n${USAGE}\n`);
    return EXIT_SETUP;
  }
  const { options, positionals } = parsed;
  if (options.help || options.h) {
    stdout.write(`${USAGE}\n`);
    return EXIT_OK;
  }
  if (options.version) {
    stdout.write(`${PACKAGE.version}\n`);
    return EXIT_OK;
  }
  const [command, ...rest] = positionals;
  if (!command) {
    stderr.write(`${USAGE}\n`);
    return EXIT_SETUP;
  }

  let plan = null;
  try {
    if (command === 'skill') return runSkill(rest, options, { env, stdout, stderr });
    if (command === 'events') {
      if (rest.length === 0) throw new UsageError('events needs at least one event name');
      if (options.count !== undefined) positiveInt(options.count, '--count');
    } else {
      plan = planCall(command, rest, options, stdin);
      if (!plan) throw new UsageError(`unknown command ${command}`);
    }
    if (options.timeout !== undefined) positiveInt(options.timeout, '--timeout');
  } catch (error) {
    if (!(error instanceof UsageError)) throw error;
    stderr.write(`ahoi: ${error.message}\n`);
    return EXIT_SETUP;
  }

  let socketPath;
  let token;
  try {
    ({ socketPath, token } = await resolveEndpoint({
      options: {
        profile: options.profile,
        socket: options.socket,
        tokenFile: options['token-file'],
        keychainAccount: options['keychain-account'],
      },
      env,
      stderr,
      label: 'ahoi',
    }));
  } catch (error) {
    if (error instanceof TokenError) {
      stderr.write(`ahoi: ${error.message}\n`);
      return EXIT_TOKEN;
    }
    if (error instanceof SetupError || error instanceof ProfileError) {
      stderr.write(`ahoi: ${error.message}\n`);
      return EXIT_SETUP;
    }
    throw error;
  }

  const secrets = [token];
  const write = (stream, text) => stream.write(`${redact(text, secrets)}\n`);
  const client = new AcpClient({
    socketPath,
    token,
    clientName: (options.client ?? env.AHOI_CLIENT_NAME ?? 'ahoi').trim() || 'ahoi',
    timeoutMs: options.timeout ? Number(options.timeout) : 30000,
    log: options.verbose ? (message) => write(stderr, `ahoi: ${cleanText(message)}`) : () => {},
  });
  try {
    if (command === 'events') {
      return await runEvents({
        client,
        events: rest,
        fullUrls: Boolean(options['full-urls']),
        command: options.exec ?? null,
        count: options.count ? Number(options.count) : 0,
        env,
        stdout,
        stderr,
        signal,
        secrets,
      });
    }
    const result = await client.call(plan.method, plan.params);
    const text = options.json ? toJson(result) : formatResult(command, result, plan.params);
    write(stdout, command === 'call' || options.json ? text : cleanText(text));
    return command === 'batch' && result?.failed > 0 ? EXIT_FAILED : EXIT_OK;
  } catch (error) {
    if (!(error instanceof AcpError)) throw error;
    write(stderr, `ahoi: ${cleanText(error.code)}: ${cleanText(error.message)}`);
    return error.code === 'unauthorized' ? EXIT_TOKEN : EXIT_FAILED;
  } finally {
    client.close();
  }
}
