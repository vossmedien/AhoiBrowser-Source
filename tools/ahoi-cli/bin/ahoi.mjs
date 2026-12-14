#!/usr/bin/env node
// `ahoi`: command line for the AhoiBrowser control surface (ACP/1 over the
// profile UNIX socket). No dependencies. Requires Node >= 20.
import { EXIT_FAILED, main } from '../src/main.mjs';
import { cleanText } from '../src/output.mjs';

const controller = new AbortController();
for (const name of ['SIGINT', 'SIGTERM']) {
  process.once(name, () => controller.abort());
}
try {
  process.exitCode = await main(process.argv.slice(2), {
    signal: controller.signal,
  });
} catch (error) {
  // The token never reaches an exception message; page text might.
  process.stderr.write(`ahoi: ${cleanText(error?.message ?? error)}\n`);
  process.exitCode = EXIT_FAILED;
}
