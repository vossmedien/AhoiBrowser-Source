#!/usr/bin/env node
// AhoiBrowser control surface as MCP tools: ACP/1 over the profile UNIX socket,
// MCP (JSON-RPC 2.0, newline-delimited) over stdin/stdout. No dependencies.
// Requires Node >= 20.
import { EXIT_INTERNAL, main } from '../src/cli.mjs';

try {
  process.exitCode = await main(process.argv.slice(2));
} catch (error) {
  process.stderr.write(`ahoi-mcp: ${error?.message ?? error}\n`);
  process.exitCode = EXIT_INTERNAL;
}
