// `ahoi events`: subscribes to browser events and either prints one JSON line
// per event or starts a program per event (Z8, C42). The program is started
// with execFile, never through a shell, gets the event as JSON on stdin and
// runs one at a time in arrival order. Its environment never carries the
// control token.
import { execFile } from 'node:child_process';
import { cleanText, redact, UNSAFE_JSON } from './output.mjs';

export const MAX_QUEUED_EVENTS = 100;
export const EXEC_TIMEOUT_MS = 30000;
const EXEC_MAX_OUTPUT_BYTES = 1024 * 1024;

/** One event as a single JSON line with the direction controls escaped. */
export function eventLine(params) {
  return JSON.stringify(params).replace(
    UNSAFE_JSON,
    (ch) => `\\u${ch.charCodeAt(0).toString(16).padStart(4, '0')}`,
  );
}

/** The environment of a started program: the caller's, minus the token. */
export function childEnvironment(env, eventName) {
  const out = { ...env };
  delete out.AHOI_CONTROL_TOKEN;
  out.AHOI_EVENT = String(eventName ?? '');
  return out;
}

function runProgram({ command, line, eventName, env, stdout, stderr, secrets }) {
  return new Promise((resolve) => {
    const [program, ...args] = command;
    const child = execFile(
      program,
      args,
      {
        env: childEnvironment(env, eventName),
        timeout: EXEC_TIMEOUT_MS,
        maxBuffer: EXEC_MAX_OUTPUT_BYTES,
        encoding: 'utf8',
        windowsHide: true,
      },
      (error, out, err) => {
        // The program's output may repeat page content from the event.
        if (out) stdout.write(redact(cleanText(out), secrets));
        if (err) stderr.write(redact(cleanText(err), secrets));
        if (error) {
          const reason = error.killed
            ? `timed out after ${EXEC_TIMEOUT_MS} ms`
            : error.code !== undefined
              ? `exit ${error.code}`
              : error.message;
          stderr.write(`ahoi: ${program} for ${eventName}: ${cleanText(reason)}\n`);
        }
        resolve();
      },
    );
    child.stdin.on('error', () => {});
    child.stdin.end(`${line}\n`);
  });
}

/**
 * Subscribes and runs until `count` events were handled, the browser closes
 * the connection, or `signal` aborts. Resolves with the exit code.
 */
export async function runEvents({
  client,
  events,
  fullUrls = false,
  command = null,
  count = 0,
  env,
  stdout,
  stderr,
  signal,
  secrets = [],
}) {
  const queue = [];
  let handled = 0;
  let accepted = 0;
  let dropped = 0;
  let draining = null;
  let finish;
  const done = new Promise((resolve) => {
    finish = resolve;
  });

  const handle = async (params) => {
    const line = eventLine(params);
    if (command) {
      await runProgram({
        command,
        line,
        eventName: params?.event,
        env,
        stdout,
        stderr,
        secrets,
      });
    } else {
      stdout.write(`${redact(line, secrets)}\n`);
    }
    handled += 1;
    if (count > 0 && handled >= count) finish(0);
  };

  const drain = async () => {
    while (queue.length > 0) {
      await handle(queue.shift());
    }
    draining = null;
  };

  client.onNotification = (message) => {
    // `accepted` also counts the event being handled right now, which has
    // already left the queue, so --count never starts one run too many.
    if (count > 0 && accepted >= count) return;
    if (queue.length >= MAX_QUEUED_EVENTS) {
      dropped += 1;
      if (dropped === 1 || dropped % 100 === 0) {
        stderr.write(`ahoi: ${dropped} event(s) dropped, the program is too slow\n`);
      }
      return;
    }
    accepted += 1;
    queue.push(message?.params ?? {});
    if (!draining) draining = drain();
  };

  const params = { events };
  if (fullUrls) params.fullUrls = true;
  const result = await client.call('events.subscribe', params);
  stderr.write(
    `ahoi: subscribed to ${events.join(', ')}` +
      (result?.subscriptionId ? ` (${cleanText(result.subscriptionId)})` : '') +
      '\n',
  );

  // The browser ends the connection on "Disconnect" in the sidebar or when the
  // control surface is switched off; a subscription does not survive that.
  client.socket?.once('close', () => {
    stderr.write('ahoi: the browser closed the connection\n');
    finish(1);
  });
  const onAbort = () => finish(0);
  if (signal?.aborted) finish(0);
  signal?.addEventListener('abort', onAbort, { once: true });

  const code = await done;
  signal?.removeEventListener('abort', onAbort);
  client.onNotification = null;
  if (draining) await draining;
  return code;
}
