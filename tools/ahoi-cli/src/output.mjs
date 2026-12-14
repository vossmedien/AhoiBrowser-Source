// Output for the terminal and for agents reading stdout. Page content is
// untrusted: a title or a console line may carry escape sequences that move
// the cursor, rewrite earlier lines or flip the reading direction. Everything
// this command prints goes through `cleanText` (plain text) or `toJson` (JSON).

// C0 controls except tab and newline, DEL, C1 controls, and the Unicode
// direction and line separators a terminal or a reader would act on.
const UNSAFE_TEXT =
  /[\u0000-\u0008\u000b-\u001f\u007f-\u009f\u061c\u200e\u200f\u2028\u2029\u202a-\u202e\u2066-\u2069]/g;
// JSON.stringify already escapes U+0000..U+001F inside strings; the rest of
// the set above passes through it verbatim.
export const UNSAFE_JSON =
  /[\u007f-\u009f\u061c\u200e\u200f\u2028\u2029\u202a-\u202e\u2066-\u2069]/g;

/** Replaces every unsafe character with U+FFFD; keeps tab and newline. */
export function cleanText(value) {
  return String(value ?? '').replace(UNSAFE_TEXT, '\uFFFD');
}

/** Pretty JSON whose string values cannot drive a terminal. */
export function toJson(value) {
  return JSON.stringify(value, null, 2).replace(
    UNSAFE_JSON,
    (ch) => `\\u${ch.charCodeAt(0).toString(16).padStart(4, '0')}`,
  );
}

/**
 * Last line of defence for the control token: whatever text leaves this
 * process passes here, and a token that somehow ended up in a value (an echoed
 * parameter, a misconfigured server) is replaced before it is written.
 */
export function redact(text, secrets) {
  let out = text;
  for (const secret of secrets) {
    if (secret && secret.length >= 8) out = out.split(secret).join('[redacted]');
  }
  return out;
}

/** The change report of page.click/type/key/... as short lines. */
export function formatChanges(changes) {
  if (!changes || typeof changes !== 'object') return [];
  const lines = [];
  if (changes.available === false) lines.push('changes: not available');
  if (changes.tabClosed) lines.push('tab closed');
  if (changes.navigated) lines.push(`navigated: ${changes.url ?? ''}`);
  for (const entry of changes.added ?? []) lines.push(`+ ${entry}`);
  for (const entry of changes.changed ?? []) {
    // A line with the state after the action; older browsers sent
    // {ref, before, after}.
    lines.push(typeof entry === 'string'
      ? `~ ${entry}`
      : `~ ${entry?.after ?? ''} [ref=${entry?.ref ?? ''}] (was: ${entry?.before ?? ''})`);
  }
  for (const entry of changes.removed ?? []) lines.push(`- ${entry}`);
  if (changes.focus) lines.push(`focus: ${changes.focus}`);
  if (changes.more) lines.push(`… ${changes.more} more`);
  if (lines.length === 0) lines.push('no visible change');
  return lines;
}

/** One line per tab: id, flags, title, url. */
export function formatTabs(result) {
  return (result?.tabs ?? []).map((tab) => {
    const flags = [
      tab.active ? 'active' : '',
      tab.pinned ? 'pinned' : '',
      tab.sleeping ? 'sleeping' : '',
    ].filter(Boolean);
    const flagText = flags.length ? ` [${flags.join(',')}]` : '';
    return `${tab.id}${flagText}  ${tab.title ?? ''}  ${tab.url ?? ''}`;
  });
}

/**
 * page.snapshot: the tree, then one summary line. The browser sends only the
 * text (#72); lines and refs are counted here.
 */
export function formatSnapshot(result) {
  const title = result?.title ? `${result.title} — ` : '';
  const header = `# ${title}${result?.url ?? ''}`;
  const body = String(result?.snapshot ?? '').replace(/\n$/, '');
  const rows = body === '' ? [] : body.split('\n');
  const refs = rows.filter((row) => /\[ref=e\d+\]$/.test(row)).length;
  const footer =
    `# ${result?.lines ?? rows.length} lines, ${result?.refs ?? refs} refs` +
    (result?.truncated ? ', truncated (raise --max-chars or filter)' : '');
  return [header, body, footer].filter((line) => line !== '').join('\n');
}

/**
 * batch: one line per step, then the change reports of the steps.
 * `results[i]` answers `steps[i]`; the browser does not repeat index and
 * method (#72), so they come from the steps that were sent.
 */
export function formatBatch(result, steps = []) {
  const lines = [];
  for (const [position, step] of (result?.results ?? []).entries()) {
    const index = step.index ?? position;
    const method = step.method ?? steps[position]?.method ?? '';
    if (step.ok) {
      const omitted = step.resultOmitted ? ' (result omitted: too large)' : '';
      lines.push(`[${index}] ${method}: ok${omitted}`);
      if (step.result?.snapshot !== undefined) {
        lines.push(formatSnapshot(step.result));
      } else if (step.result?.changes) {
        for (const line of formatChanges(step.result.changes)) {
          lines.push(`    ${line}`);
        }
      }
    } else {
      const code = step.error?.code ?? 'internal';
      lines.push(`[${index}] ${method}: ${code}: ${step.error?.message ?? ''}`);
    }
  }
  lines.push(
    `# ${result?.completed ?? 0} completed, ${result?.failed ?? 0} failed` +
      (result?.stopped ? ', stopped' : ''),
  );
  return lines.join('\n');
}
