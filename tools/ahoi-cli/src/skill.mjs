// `ahoi skill install|update|status`: puts the `ahoi` skill where Claude Code
// and Codex look for personal skills. A manifest next to the files records
// what this command wrote; a file it did not write, or one changed since, is
// never overwritten or removed.
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

export const SKILL_NAME = 'ahoi';
export const MANIFEST = '.ahoi-skill.json';
const SOURCE_DIR = new URL('../skill/', import.meta.url);
const SKILL_FILES = ['SKILL.md'];

export class SkillError extends Error {}

function sha256(buffer) {
  return createHash('sha256').update(buffer).digest('hex');
}

/** The skill directories per agent, honouring their own home variables. */
export function skillTargets(env = process.env, home = os.homedir()) {
  const claudeHome = env.CLAUDE_CONFIG_DIR || path.join(home, '.claude');
  const codexHome = env.CODEX_HOME || path.join(home, '.codex');
  return {
    claude: path.join(claudeHome, 'skills', SKILL_NAME),
    codex: path.join(codexHome, 'skills', SKILL_NAME),
  };
}

function shippedFiles() {
  return SKILL_FILES.map((name) => {
    const content = fs.readFileSync(new URL(name, SOURCE_DIR));
    return { name, content, hash: sha256(content) };
  });
}

function lstatOrNull(target) {
  try {
    return fs.lstatSync(target);
  } catch (error) {
    if (error.code === 'ENOENT') return null;
    throw error;
  }
}

function readManifest(dir) {
  const file = path.join(dir, MANIFEST);
  const stats = lstatOrNull(file);
  if (!stats) return null;
  if (!stats.isFile()) throw new SkillError(`${file} is not a regular file`);
  try {
    const manifest = JSON.parse(fs.readFileSync(file, 'utf8'));
    if (manifest?.skill !== SKILL_NAME || typeof manifest.files !== 'object') {
      throw new Error('unexpected content');
    }
    return manifest;
  } catch (error) {
    throw new SkillError(`${file} is not an ahoi skill manifest (${error.message})`);
  }
}

/**
 * The state of one target: absent, installed (current or outdated), or a
 * directory with files this command did not write or that changed since.
 */
export function inspectTarget(dir) {
  const stats = lstatOrNull(dir);
  if (!stats) return { state: 'absent', conflicts: [] };
  if (stats.isSymbolicLink() || !stats.isDirectory()) {
    return { state: 'foreign', conflicts: [dir] };
  }
  const manifest = readManifest(dir);
  const shipped = shippedFiles();
  const conflicts = [];
  let outdated = false;
  for (const file of shipped) {
    const target = path.join(dir, file.name);
    const fileStats = lstatOrNull(target);
    const recorded = manifest?.files?.[file.name];
    if (!fileStats) {
      outdated = true;
      continue;
    }
    if (!fileStats.isFile() || !recorded) {
      conflicts.push(target);
      continue;
    }
    const current = sha256(fs.readFileSync(target));
    if (current !== recorded) conflicts.push(target);
    else if (current !== file.hash) outdated = true;
  }
  if (!manifest) {
    const entries = fs.readdirSync(dir);
    if (entries.length > 0 && conflicts.length === 0) conflicts.push(dir);
  }
  if (conflicts.length > 0) return { state: 'foreign', conflicts };
  if (!manifest) return { state: 'absent', conflicts: [] };
  return { state: outdated ? 'outdated' : 'current', conflicts: [] };
}

function writeAtomically(target, content) {
  const temp = `${target}.ahoi-${process.pid}.tmp`;
  fs.writeFileSync(temp, content, { mode: 0o644, flag: 'wx' });
  fs.renameSync(temp, target);
}

/**
 * Installs or updates the skill in `dir`. `mode` "install" accepts an absent
 * target, "update" requires an existing installation. Returns the new state.
 */
export function installSkill(dir, mode) {
  const before = inspectTarget(dir);
  if (before.state === 'foreign') {
    throw new SkillError(
      `not touching ${before.conflicts.join(', ')}: not written by "ahoi skill" ` +
        'or changed since. Move it away to install the ahoi skill there.',
    );
  }
  if (mode === 'update' && before.state === 'absent') {
    throw new SkillError(`no ahoi skill in ${dir}; run "ahoi skill install"`);
  }
  if (before.state === 'current') return 'current';
  fs.mkdirSync(dir, { recursive: true, mode: 0o755 });
  const files = {};
  for (const file of shippedFiles()) {
    writeAtomically(path.join(dir, file.name), file.content);
    files[file.name] = file.hash;
  }
  const manifest = { skill: SKILL_NAME, files };
  writeAtomically(
    path.join(dir, MANIFEST),
    `${JSON.stringify(manifest, null, 2)}\n`,
  );
  return before.state === 'absent' ? 'installed' : 'updated';
}
