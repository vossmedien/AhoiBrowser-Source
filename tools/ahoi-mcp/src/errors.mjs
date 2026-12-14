// ACP/1 error model and its MCP projection.
//
// ACP keeps two kinds of failures apart: numeric JSON-RPC transport errors
// (parse_error, invalid_request, ...) and its own stable catalog of string
// codes (schemas/control-tools.json, "errorCodes"). MCP only knows numeric
// JSON-RPC codes, so the catalog code travels unchanged in error.data.acpCode.

export class AcpError extends Error {
  constructor(code, message, data) {
    super(message ?? String(code));
    this.name = 'AcpError';
    this.code = String(code);
    if (data !== undefined) this.data = data;
  }
}

export class McpError extends Error {
  constructor(code, message, data) {
    super(message);
    this.name = 'McpError';
    this.code = code;
    if (data !== undefined) this.data = data;
  }
}

export const JSON_RPC = Object.freeze({
  parseError: -32700,
  invalidRequest: -32600,
  methodNotFound: -32601,
  invalidParams: -32602,
  internalError: -32603,
  // MCP reserves -32000..-32099 for implementation-defined server errors.
  acpFailed: -32000,
  acpDenied: -32001,
  acpTimeout: -32002,
});

const ACP_CODE_TO_JSON_RPC = new Map([
  ['unauthorized', JSON_RPC.acpDenied],
  ['scope_denied', JSON_RPC.acpDenied],
  ['job_failed', JSON_RPC.acpTimeout],
]);

const TRANSPORT_CODE_TO_ACP = new Map([
  [-32700, 'parse_error'],
  [-32600, 'invalid_request'],
  [-32601, 'method_not_found'],
  [-32602, 'invalid_params'],
  [-32603, 'internal'],
]);

/** ACP catalog name for a numeric JSON-RPC transport code. */
export function acpCodeFromTransportCode(code) {
  return TRANSPORT_CODE_TO_ACP.get(code) ?? 'internal';
}

/** Project an ACP failure onto the MCP error shape. */
export function mcpErrorFromAcp(error) {
  const data = { acpCode: error.code };
  if (error.data !== undefined) data.acpData = error.data;
  const code = ACP_CODE_TO_JSON_RPC.get(error.code) ?? JSON_RPC.acpFailed;
  return new McpError(code, error.message, data);
}
