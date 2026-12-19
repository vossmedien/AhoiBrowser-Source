// Minimal MCP server over stdio: newline-delimited JSON-RPC 2.0 on stdin and
// stdout. Only the tool surface is implemented (initialize, tools/list,
// tools/call, ping); nothing else is ever written to stdout.
import { createHash } from 'node:crypto';
import readline from 'node:readline';
import { JSON_RPC, McpError } from './errors.mjs';

export const LATEST_PROTOCOL_VERSION = '2025-06-18';
export const SUPPORTED_PROTOCOL_VERSIONS = Object.freeze([
  '2025-06-18',
  '2025-03-26',
  '2024-11-05',
]);

// Marks a message that must not be answered (notifications).
const NO_RESPONSE = Symbol('no-response');

const INSTRUCTIONS = [
  'Steuert AhoiBrowser über die lokale Kontrollfläche (ACP/1).',
  'Jedes Tool liefert ein JSON-Objekt im Textfeld; Screenshots kommen als',
  'MCP-Bild mit Metadaten. Fehler nennen den stabilen ACP-Code in error.data.acpCode.',
  'Die Steuerung muss in den AhoiBrowser-Einstellungen aktiviert sein.',
].join(' ');

export class McpStdioServer {
  constructor({
    tools,
    callTool,
    serverInfo,
    instructions = INSTRUCTIONS,
    input = process.stdin,
    output = process.stdout,
    log = () => {},
  }) {
    this.instructions = instructions;
    this.tools = tools;
    this.toolsByName = new Map(tools.map((tool) => [tool.name, tool]));
    this.callTool = callTool;
    this.serverInfo = serverInfo;
    this.input = input;
    this.output = output;
    this.log = log;
    this.clientInfo = null;
  }

  /** Client label for session.hello, based on the MCP initialize handshake. */
  clientLabel() {
    const name = this.clientInfo?.name;
    if (typeof name !== 'string' || name.length === 0) return 'ahoi-mcp';
    return `ahoi-mcp/${name.slice(0, 40)}`;
  }

  async run() {
    const lines = readline.createInterface({
      input: this.input,
      crlfDelay: Infinity,
    });
    // A tool call can take minutes, so lines do not wait for each other: ping
    // and further calls stay answerable. Clients match answers by id.
    const running = new Set();
    for await (const line of lines) {
      if (!line.trim()) continue;
      const handled = this.#handleLine(line).finally(() => {
        running.delete(handled);
      });
      running.add(handled);
    }
    await Promise.allSettled(running);
  }

  async #handleLine(line) {
    let message;
    try {
      message = JSON.parse(line);
    } catch {
      this.#respond(
        null,
        undefined,
        new McpError(JSON_RPC.parseError, 'Parse error: stdin is not JSON'),
      );
      return;
    }
    if (Array.isArray(message)) {
      this.#respond(
        null,
        undefined,
        new McpError(
          JSON_RPC.invalidRequest,
          'Invalid Request: batch requests are not supported',
        ),
      );
      return;
    }
    const isNotification = !(
      message &&
      typeof message === 'object' &&
      Object.hasOwn(message, 'id')
    );
    const id = isNotification ? null : message.id;
    try {
      const result = await this.#dispatch(message);
      if (!isNotification) {
        // A request must always be answered; only notifications stay silent.
        this.#respond(id, result === NO_RESPONSE ? {} : result);
      }
    } catch (error) {
      if (isNotification) {
        this.log(`notification failed: ${error?.message ?? error}`);
        return;
      }
      this.#respond(id, undefined, toErrorObject(error));
    }
  }

  async #dispatch(message) {
    if (!message || typeof message !== 'object') {
      throw new McpError(
        JSON_RPC.invalidRequest,
        'Invalid Request: expected a JSON object',
      );
    }
    if (message.jsonrpc !== '2.0') {
      throw new McpError(
        JSON_RPC.invalidRequest,
        'Invalid Request: jsonrpc must be "2.0"',
      );
    }
    if (typeof message.method !== 'string') {
      throw new McpError(
        JSON_RPC.invalidRequest,
        'Invalid Request: method must be a string',
      );
    }
    const params = message.params ?? {};
    switch (message.method) {
      case 'initialize':
        return this.#initialize(params);
      case 'notifications/initialized':
        return NO_RESPONSE;
      case 'ping':
        return {};
      case 'tools/list':
        return { tools: this.tools };
      case 'tools/call':
        return this.#callTool(params);
      default:
        // Any other notification is accepted and ignored, as JSON-RPC requires.
        if (message.method.startsWith('notifications/')) return NO_RESPONSE;
        throw new McpError(
          JSON_RPC.methodNotFound,
          `Method not found: ${message.method}`,
        );
    }
  }

  #initialize(params) {
    this.clientInfo = params?.clientInfo ?? null;
    const requested = params?.protocolVersion;
    const protocolVersion = SUPPORTED_PROTOCOL_VERSIONS.includes(requested)
      ? requested
      : LATEST_PROTOCOL_VERSION;
    return {
      protocolVersion,
      capabilities: { tools: { listChanged: false } },
      serverInfo: this.serverInfo,
      instructions: this.instructions,
    };
  }

  async #callTool(params) {
    const name = params?.name;
    if (typeof name !== 'string' || name.length === 0) {
      throw new McpError(
        JSON_RPC.invalidParams,
        'Invalid params: "name" must be a non-empty string',
      );
    }
    const tool = this.toolsByName.get(name);
    if (!tool) {
      throw new McpError(JSON_RPC.invalidParams, `Unknown tool: ${name}`);
    }
    const args = params.arguments ?? {};
    if (args === null || typeof args !== 'object' || Array.isArray(args)) {
      throw new McpError(
        JSON_RPC.invalidParams,
        `Invalid params: "arguments" for ${name} must be an object`,
      );
    }
    const required = Array.isArray(tool.inputSchema?.required)
      ? tool.inputSchema.required
      : [];
    const missing = required.filter((key) => args[key] === undefined);
    if (missing.length > 0) {
      // The same catalog code the browser answers, so clients branch on
      // error.data.acpCode no matter which side refused (AC-40, AC-45).
      throw new McpError(
        JSON_RPC.invalidParams,
        `Invalid params for ${name}: missing ${missing.join(', ')}`,
        { acpCode: 'invalid_params' },
      );
    }
    return toolResult(name, await this.callTool(name, args), args);
  }

  /** Emits one MCP notification (no id, no response). */
  notify(method, params) {
    this.output.write(
        `${JSON.stringify({jsonrpc: '2.0', method, params})}\n`);
  }

  #respond(id, result, error) {
    const message = error
      ? { jsonrpc: '2.0', id, error }
      : { jsonrpc: '2.0', id, result };
    this.output.write(`${JSON.stringify(message)}\n`);
  }
}

const IMAGE_TOOLS = new Set([
  'app.screenshot', 'window.snapshot', 'page.screenshot', 'qa.capture', 'qa.interact',
]);

function toolResult(name, result, args) {
  const images = [];
  function separate(method, value) {
    if (!IMAGE_TOOLS.has(method) || typeof value?.dataBase64 !== 'string') return value;
    const { dataBase64, ...meta } = value;
    const buffer = Buffer.from(dataBase64, 'base64');
    images.push({ type: 'image', data: dataBase64, mimeType: meta.mimeType || 'image/png' });
    return { ...meta, contentIndex: images.length, bytes: buffer.length,
      sha256: createHash('sha256').update(buffer).digest('hex') };
  }
  let value = separate(name, result ?? null);
  if (name === 'batch' && Array.isArray(value?.results)) {
    value = { ...value, results: value.results.map((step, index) =>
      step?.ok && step.result ? { ...step,
        result: separate(args.steps?.[index]?.method, step.result) } : step) };
  }
  const payload = { content: [{ type: 'text', text: JSON.stringify(value) }, ...images] };
  if (value !== null && typeof value === 'object' && !Array.isArray(value)) {
    payload.structuredContent = value;
  }
  return payload;
}

function toErrorObject(error) {
  if (error instanceof McpError) {
    const object = { code: error.code, message: error.message };
    if (error.data !== undefined) object.data = error.data;
    return object;
  }
  return {
    code: JSON_RPC.internalError,
    message: error?.message ? String(error.message) : 'Internal error',
  };
}
