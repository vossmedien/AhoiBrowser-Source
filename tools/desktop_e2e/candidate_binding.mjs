// Binds an evidence receipt to the exact candidate and repository revision.
//
// The starter executable is only ~50 KB; the product code (including the
// network-service policy) lives in the bundled dylibs. The binding therefore
// records the whole bundle tree next to the starter hash, using the same
// algorithm as tools/release/common.py:tree_sha256.
import { execFileSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

function hashFile(file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function collect(root, dir, out) {
  for (const entry of fs.readdirSync(dir, {withFileTypes: true})) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      out.push({relative: path.relative(root, full).split(path.sep).join('/'),
                kind: 'D', mode: fs.lstatSync(full).mode & 0o7777});
      collect(root, full, out);
    } else if (entry.isSymbolicLink()) {
      out.push({relative: path.relative(root, full).split(path.sep).join('/'),
                kind: 'L', mode: fs.lstatSync(full).mode & 0o7777,
                target: fs.readlinkSync(full)});
    } else {
      out.push({relative: path.relative(root, full).split(path.sep).join('/'),
                kind: 'F', mode: fs.lstatSync(full).mode & 0o7777, file: full});
    }
  }
}

export function bundleTreeSha256(bundle) {
  const entries = [];
  collect(path.resolve(bundle), path.resolve(bundle), entries);
  entries.sort((a, b) => (a.relative < b.relative ? -1 : a.relative > b.relative ? 1 : 0));
  const digest = crypto.createHash('sha256').update('ahoi-tree-sha256-v1\0');
  for (const entry of entries) {
    digest.update(entry.relative + '\0');
    digest.update('0o' + entry.mode.toString(8) + '\0');
    if (entry.kind === 'L') {
      digest.update('L\0' + entry.target + '\0');
    } else if (entry.kind === 'D') {
      digest.update('D\0');
    } else {
      digest.update('F\0');
      digest.update(fs.readFileSync(entry.file));
      digest.update('\0');
    }
  }
  return digest.digest('hex');
}

export function bindCandidate(app) {
  const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
  const executable = path.join(app, 'Contents/MacOS/AhoiBrowser');
  return {
    appPath: app,
    starterBinarySha256: hashFile(executable),
    // Kept for the earlier receipts; both hashes describe the same candidate.
    binarySha256: hashFile(executable),
    bundleTreeSha256: bundleTreeSha256(app),
    commit: execFileSync('git', ['-C', repo, 'rev-parse', 'HEAD'],
                         {encoding: 'utf8'}).trim(),
  };
}

// CLI: node candidate_binding.mjs --app <bundle> [--output <json>]
if (process.argv[1] && process.argv[1].endsWith('candidate_binding.mjs')) {
  const argv = process.argv.slice(2);
  const app = argv[argv.indexOf('--app') + 1];
  const outputIndex = argv.indexOf('--output');
  const payload = bindCandidate(app);
  const rendered = JSON.stringify(payload, null, 2) + '\n';
  if (outputIndex >= 0) {
    fs.writeFileSync(argv[outputIndex + 1], rendered);
  }
  process.stdout.write(rendered);
}
