// Hides well-known credentials in tool results before they reach the client,
// and writes a page value to a private file without returning it.
// This is a safety net for accidental output, not a boundary: a script can
// encode a value, and a screenshot shows whatever the page shows.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const MAX_VALUE_BYTES = 1024 * 1024;
const PATTERNS = [
  ['Stripe key', /(?<![A-Za-z0-9])[sr]k_(?:org_)?(?:live|test)_[A-Za-z0-9]{10,}/g],
  ['webhook secret', /(?<![A-Za-z0-9])whsec_[A-Za-z0-9+/=_-]{16,}/g],
  ['GitHub token', /(?<![A-Za-z0-9])(?:gh[opsur]_[A-Za-z0-9]{30,}|github_pat_\w{30,})/g],
  ['GitLab token', /(?<![A-Za-z0-9])glpat-[\w-]{20,}/g],
  ['Slack token', /(?<![A-Za-z0-9])(?:xox[abeprs]|xapp)-[A-Za-z0-9-]{10,}/g],
  ['Google secret', /(?<![A-Za-z0-9])(?:AIza[\w-]{35}|GOCSPX-[\w-]{20,}|ya29\.[\w-]{20,})/g],
  ['API key', /(?<![A-Za-z0-9])sk-(?:(?:ant|proj|svcacct|admin|or)-[\w-]{20,}|[A-Za-z0-9]{40,})/g],
  ['npm token', /(?<![A-Za-z0-9])npm_[A-Za-z0-9]{36}/g],
  ['Hugging Face token', /(?<![A-Za-z0-9])hf_[A-Za-z0-9]{30,}/g],
  ['SendGrid key', /(?<![A-Za-z0-9])SG\.[\w-]{16,}\.[\w-]{16,}/g],
  [
    'private key',
    /-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----[\s\S]*?(?:-----END (?:[A-Z0-9]+ )*PRIVATE KEY-----|$)/g,
  ],
];

export function redactText(text, known = []) {
  let out = text;
  for (const value of known) {
    if (value) out = out.split(value).join('[hidden: control token]');
  }
  for (const [kind, pattern] of PATTERNS) {
    out = out.replace(pattern, `[hidden: ${kind}]`);
  }
  return out;
}

/** Redacts every string of a JSON value; image data is left untouched. */
export function redactValue(value, known = []) {
  if (typeof value === 'string') return redactText(value, known);
  if (Array.isArray(value)) return value.map((item) => redactValue(item, known));
  if (value === null || typeof value !== 'object') return value;
  return Object.fromEntries(
    Object.entries(value).map(([key, item]) => [
      redactText(key, known),
      key === 'dataBase64' ? item : redactValue(item, known),
    ]),
  );
}

export function defaultValueDirectory(env = process.env, home = os.homedir()) {
  return env.AHOI_VALUE_DIR ?? path.join(home, '.config', 'ahoi', 'values');
}

/**
 * Creates a new 0600 file below `directory`. Page content may be hostile, so
 * the caller names only the file, existing files are never replaced, and a
 * directory that others can enter is refused.
 */
export function writePrivateFile(directory, name, value) {
  if (!/^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$/.test(name)) {
    throw new Error(
      'name must be a plain file name of letters, digits, ".", "_" or "-"',
    );
  }
  if (Buffer.byteLength(value) > MAX_VALUE_BYTES) {
    throw new Error(`the value is larger than ${MAX_VALUE_BYTES} bytes`);
  }
  fs.mkdirSync(directory, { recursive: true, mode: 0o700 });
  const stats = fs.lstatSync(directory);
  if (!stats.isDirectory() || stats.uid !== process.getuid() ||
      (stats.mode & 0o077) !== 0) {
    throw new Error(`${directory} must be your own directory with mode 0700`);
  }
  const filePath = path.join(directory, name);
  try {
    fs.writeFileSync(filePath, value, { flag: 'wx', mode: 0o600 });
  } catch (error) {
    if (error.code === 'EEXIST') {
      throw new Error(`${filePath} already exists; choose another name`);
    }
    throw error;
  }
  return filePath;
}
