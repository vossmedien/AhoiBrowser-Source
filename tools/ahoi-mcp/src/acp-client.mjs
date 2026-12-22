// ACP/1 client: newline-delimited JSON-RPC 2.0 over the profile UNIX socket.
// One connection is opened lazily, authenticated with session.hello and reused
// for every tool call; a dropped connection is reopened on the next call.
import { randomUUID } from 'node:crypto';
import net from 'node:net';
import { AcpError, acpCodeFromTransportCode } from './errors.mjs';

const MAX_MESSAGE_BYTES = 4 * 1024 * 1024;
// Calls the browser may legitimately answer later than the default: each entry
// is the tool's own budget plus a margin, so its answer arrives first and a
// timeout here means the browser really did not answer.
const MIN_TIMEOUT_MS = {
  // A batch runs its steps one after another, each within its own budget; the
  // browser sets no total, so the client allows several slow steps.
  batch: 310000,
  'extension.install': 310000,
  'history.delete': 70000,
  'page.wait_for': 65000,
  'tab.navigate': 35000,
};

// Calls the server keeps no answer for, because they change no profile state,
// but which a second send would repeat: another click, another subscription, or
// `conflict` for a file the first send already wrote.
const NOT_RETRIED = new Set([
  'batch',
  'events.subscribe',
  'events.unsubscribe',
  'page.check',
  'page.click',
  'page.drag',
  'page.evaluate',
  'page.hover',
  'page.key',
  'page.pdf',
  'page.scroll',
  'page.select',
  'page.type',
  'workspace.export',
]);

export class AcpClient {
  constructor({
    socketPath,
    token,
    // Optional: async () => ({ socketPath, token }), asked before every new
    // connection. Lets the bridge start before the browser or a profile is open.
    resolveEndpoint = null,
    clientName = 'ahoi-mcp',
    timeoutMs = 30000,
    log = () => {},
    // Called for every server notification (events.subscribe). The bridge
    // forwards them to the MCP client instead of dropping them.
    onNotification = null,
    // Called after a dropped connection was replaced: the browser dropped the
    // old one's subscriptions and its replay cache with it.
    onReconnect = null,
  }) {
    this.socketPath = socketPath;
    this.token = token;
    this.resolveEndpoint = resolveEndpoint;
    // String or callback, so the MCP client name known after `initialize`
    // reaches session.hello even though the connection opens later.
    this.clientName = clientName;
    this.timeoutMs = timeoutMs;
    this.log = log;
    this.onNotification = onNotification;
    this.onReconnect = onReconnect;
    this.socket = null;
    this.pending = new Map();
    this.nextId = 1;
    this.buffer = '';
    this.helloResult = null;
    this.connecting = null;
    this.connectedBefore = false;
  }

  /**
   * Send one ACP request and resolve with its result. Every call carries its
   * own request_id; after a timeout it is sent once more on the same connection
   * with that id, which joins the running mutation or replays its answer. The
   * replay cache belongs to the connection, so nothing is repeated on a new one,
   * and it holds mutations only, so calls in NOT_RETRIED are not sent again.
   */
  async call(method, params = {}) {
    await this.#connect();
    const socket = this.socket;
    const requestId = randomUUID();
    try {
      return await this.#request(method, params, requestId);
    } catch (error) {
      if (!error?.timedOut || this.socket !== socket ||
          NOT_RETRIED.has(method)) {
        throw error;
      }
      this.log(`${method} timed out, retrying with the same request_id`);
      return this.#request(method, params, requestId);
    }
  }

  close() {
    this.#teardown(new AcpError('internal', 'connection closed by client'));
  }

  #clientLabel() {
    const raw =
      typeof this.clientName === 'function' ? this.clientName() : this.clientName;
    return (String(raw ?? '').trim() || 'ahoi-mcp').slice(0, 80);
  }

  #connect() {
    if (this.socket) return Promise.resolve();
    if (!this.connecting) {
      this.connecting = this.#open().finally(() => {
        this.connecting = null;
      });
    }
    return this.connecting;
  }

  async #open() {
    if (this.resolveEndpoint) {
      const endpoint = await this.resolveEndpoint();
      this.socketPath = endpoint.socketPath;
      this.token = endpoint.token;
    }
    const socket = net.createConnection({ path: this.socketPath });
    socket.setEncoding('utf8');
    await new Promise((resolve, reject) => {
      const onConnect = () => {
        socket.off('error', onError);
        resolve();
      };
      const onError = (error) => {
        socket.off('connect', onConnect);
        socket.destroy();
        reject(
          new AcpError(
            'internal',
            `cannot connect to control socket ${this.socketPath}: ` +
              `${error.message}`,
          ),
        );
      };
      socket.once('connect', onConnect);
      socket.once('error', onError);
    });
    this.socket = socket;
    this.buffer = '';
    socket.on('data', (chunk) => this.#onData(chunk));
    socket.on('error', (error) =>
      this.#teardown(
        new AcpError('internal', `control socket error: ${error.message}`),
      ),
    );
    socket.on('close', () =>
      this.#teardown(new AcpError('internal', 'control socket closed')),
    );
    try {
      this.helloResult = await this.#request('session.hello', {
        token: this.token,
        client: this.#clientLabel(),
      });
    } catch (error) {
      // An unauthenticated connection is useless; drop it so the next call
      // starts from a clean handshake.
      this.#teardown(error);
      throw error;
    }
    const product = this.helloResult?.product ?? 'AhoiBrowser';
    const chromium = this.helloResult?.chromium ?? 'unknown';
    this.log(
      `connected to ${this.socketPath} as ${this.#clientLabel()} ` +
        `(${product} / Chromium ${chromium})`,
    );
    const reconnected = this.connectedBefore;
    this.connectedBefore = true;
    if (reconnected) this.onReconnect?.();
    return this.helloResult;
  }

  #request(method, params = {}, requestId = null) {
    const socket = this.socket;
    if (!socket) return Promise.reject(new AcpError('internal', 'not connected'));
    const id = this.nextId;
    this.nextId += 1;
    const frame = `${JSON.stringify({
      jsonrpc: '2.0',
      id,
      method,
      params,
      ...(requestId ? { request_id: requestId } : {}),
    })}\n`;
    if (Buffer.byteLength(frame, 'utf8') > MAX_MESSAGE_BYTES) {
      return Promise.reject(
        new AcpError(
          'message_too_large',
          `${method} request exceeds ${MAX_MESSAGE_BYTES} bytes`,
        ),
      );
    }
    const timeoutMs = Math.max(this.timeoutMs, MIN_TIMEOUT_MS[method] ?? 0);
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(String(id));
        const error = new AcpError(
          'job_failed',
          `${method} timed out after ${timeoutMs} ms`,
        );
        error.timedOut = true;
        reject(error);
      }, timeoutMs);
      this.pending.set(String(id), { resolve, reject, timer, method });
      socket.write(frame, (error) => {
        if (!error) return;
        const entry = this.pending.get(String(id));
        if (!entry) return;
        this.pending.delete(String(id));
        clearTimeout(entry.timer);
        reject(
          new AcpError(
            'internal',
            `cannot write ${method} to control socket: ${error.message}`,
          ),
        );
      });
    });
  }

  #onData(chunk) {
    this.buffer += chunk;
    let index = this.buffer.indexOf('\n');
    while (index >= 0) {
      const line = this.buffer.slice(0, index).trim();
      this.buffer = this.buffer.slice(index + 1);
      if (line) this.#onFrame(line);
      index = this.buffer.indexOf('\n');
    }
    if (this.buffer.length > MAX_MESSAGE_BYTES) {
      this.#teardown(
        new AcpError(
          'message_too_large',
          `control response exceeds the ${MAX_MESSAGE_BYTES} byte frame limit`,
        ),
      );
    }
  }

  #onFrame(line) {
    let message;
    try {
      message = JSON.parse(line);
    } catch {
      // A corrupt frame invalidates the stream: the browser never writes
      // partial JSON, so this is a real protocol break, not a read split.
      this.log(`ignoring malformed ACP frame: ${line.slice(0, 120)}`);
      return;
    }
    const hasId = message && typeof message === 'object' && message.id != null;
    const entry = hasId ? this.pending.get(String(message.id)) : undefined;
    if (entry) {
      this.pending.delete(String(message.id));
      clearTimeout(entry.timer);
      if (message.error) {
        entry.reject(this.#errorFromResponse(message.error));
      } else {
        // ACP answers a read in `result` and a mutation in `changed`. Dropping
        // `changed` made every mutating tool return null through MCP; the
        // revision travels with the payload so callers see the new state.
        const payload = message.result ?? message.changed ?? null;
        const revision = message.revision;
        if (payload && typeof payload === 'object' && !Array.isArray(payload) &&
            typeof revision === 'number' && payload.revision === undefined) {
          entry.resolve({ ...payload, revision });
        } else {
          entry.resolve(payload);
        }
      }
      return;
    }
    if (message?.method) {
      if (this.onNotification) {
        this.onNotification(message);
      } else {
        this.log(`ignoring ACP notification ${message.method}`);
      }
    }
  }

  #errorFromResponse(error) {
    const code =
      typeof error.code === 'number'
        ? acpCodeFromTransportCode(error.code)
        : String(error.code ?? 'internal');
    const message =
      typeof error.message === 'string' && error.message.length > 0
        ? error.message
        : code;
    return new AcpError(code, message, error.data);
  }

  #teardown(error) {
    const socket = this.socket;
    this.socket = null;
    this.helloResult = null;
    this.buffer = '';
    if (socket) {
      socket.removeAllListeners();
      socket.destroy();
    }
    for (const [key, entry] of this.pending) {
      this.pending.delete(key);
      clearTimeout(entry.timer);
      entry.reject(error);
    }
  }
}
