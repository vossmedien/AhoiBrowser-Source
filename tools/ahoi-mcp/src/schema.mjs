// Reads the ACP/1 tool contract and turns it into MCP tool definitions.
// The contract stays the single source of truth: names, descriptions and
// parameter schemas are passed through unchanged.
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';

export const PROTOCOL = 'acp/1';

/** Repository-relative default: <repo>/schemas/control-tools.json. */
export function defaultSchemaPath() {
  return fileURLToPath(
    new URL('../../../schemas/control-tools.json', import.meta.url),
  );
}

export function loadControlContract(schemaPath) {
  let text;
  try {
    text = fs.readFileSync(schemaPath, 'utf8');
  } catch (error) {
    throw new Error(
      `cannot read control tool schema at ${schemaPath}: ${error.message}`,
    );
  }
  let contract;
  try {
    contract = JSON.parse(text);
  } catch (error) {
    throw new Error(
      `invalid JSON in control tool schema ${schemaPath}: ${error.message}`,
    );
  }
  if (contract?.schemaVersion !== 1) {
    throw new Error(
      `unsupported control tool schema version in ${schemaPath}: ` +
        `${contract?.schemaVersion}`,
    );
  }
  if (contract.protocol !== PROTOCOL) {
    throw new Error(
      `control tool schema ${schemaPath} speaks ${contract.protocol}, ` +
        `expected ${PROTOCOL}`,
    );
  }
  if (!Array.isArray(contract.tools)) {
    throw new Error(`control tool schema ${schemaPath} has no tools array`);
  }
  for (const tool of contract.tools) {
    if (typeof tool?.name !== 'string' || tool.name.length === 0) {
      throw new Error(`control tool schema ${schemaPath} has a tool without name`);
    }
    if (typeof tool.summary !== 'string' || tool.summary.length === 0) {
      throw new Error(`control tool ${tool.name} has no summary`);
    }
    if (!tool.params || typeof tool.params !== 'object') {
      throw new Error(`control tool ${tool.name} has no params schema`);
    }
  }
  return contract;
}

/**
 * Scopes that only read. `read_private` is a modifier on top of a read scope,
 * so it counts as read-only too; `page_script` executes page JavaScript and is
 * deliberately not read-only, even though it changes no browser state. Unknown
 * scopes stay non-read-only, which is the safe default for client approvals.
 */
const READ_ONLY_SCOPES = new Set([
  'read_structure',
  'read_content',
  'read_private',
]);

/**
 * `session.hello` is the connection handshake: the bridge sends it with the
 * token before any tool call, so it must never become an MCP tool. Exposing it
 * would hand the token to the model and break the auth ordering. `batch` also
 * carries scope "none" (each step is checked against its own scope) and is an
 * ordinary tool; it is never read-only, and since its steps may delete or quit,
 * it is marked destructive so a client's per-tool approval cannot be granted
 * once for every future step.
 */
const ALWAYS_DESTRUCTIVE = new Set(['batch']);
export const HANDSHAKE_METHOD = 'session.hello';

export function bridgeTools(contract) {
  return contract.tools
    .filter((tool) => tool.name !== HANDSHAKE_METHOD)
    .map((tool) => {
      const required = Array.isArray(tool.params.required)
        ? tool.params.required
        : [];
      return {
        name: tool.name,
        description: tool.summary,
        inputSchema: tool.params,
        annotations: {
          readOnlyHint: READ_ONLY_SCOPES.has(tool.scope),
          destructiveHint:
            required.includes('confirm') || ALWAYS_DESTRUCTIVE.has(tool.name),
        },
      };
    });
}
