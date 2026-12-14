"""Contract tests for the ahoi-mcp bridge (AC-13/AC-16 family).

The bridge is plain Node without a test harness of its own, so its sources are
parsed as text here: the ACP mutation payload mapping, the token sources and the
journey script that produces the acceptance evidence. No Node, socket or browser
is needed to run this test.
"""

import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
BRIDGE = ROOT / "tools/ahoi-mcp"
ACP_CLIENT = BRIDGE / "src/acp-client.mjs"
CLI = BRIDGE / "src/cli.mjs"
MCP_SERVER = BRIDGE / "src/mcp-server.mjs"
JOURNEY = BRIDGE / "scripts/journey.mjs"

# Acceptance criteria the journey script records, one step each.
JOURNEY_CRITERIA = {
    "AC-13", "AC-14", "AC-17", "AC-18", "AC-19",
    "AC-22", "AC-24", "AC-25", "AC-26", "AC-32",
}

# Anything that would put a token into a log, stderr or stdout line.
_LOG_CALL = re.compile(
    r"(?:this\.log|log|stderr\.write|stdout\.write|console\.(?:log|error))"
    r"\(\s*(`[^`]*`|'[^']*'|\"[^\"]*\")",
    re.DOTALL,
)
_SECRET_INTERPOLATION = re.compile(
    r"\$\{[^}]*(?:\btoken\b|plaintext|AhoiControlToken|AHOI_CONTROL_TOKEN)[^}]*\}")


def _read(path):
    return path.read_text(encoding="utf-8")


class ControlBridgeContractTests(unittest.TestCase):
    def setUp(self):
        self.acp_client = _read(ACP_CLIENT)
        self.cli = _read(CLI)

    def test_mutations_resolve_from_result_or_changed(self):
        # ACP answers a read in `result` and a mutation in `changed`. Reading
        # only `result` made every mutating tool return null through MCP.
        self.assertIn(
            "const payload = message.result ?? message.changed ?? null;",
            self.acp_client)
        self.assertNotIn("entry.resolve(message.result)", self.acp_client)

        # The new revision travels with the payload so callers see the state.
        self.assertIn("const revision = message.revision;", self.acp_client)
        self.assertIn("entry.resolve({ ...payload, revision });",
                      self.acp_client)
        # A revision that the payload already carries wins over the frame.
        self.assertIn("payload.revision === undefined", self.acp_client)
        # Only plain objects are extended; arrays and scalars pass through.
        self.assertIn("!Array.isArray(payload)", self.acp_client)
        self.assertIn("typeof revision === 'number'", self.acp_client)

    def test_token_comes_from_file_keychain_or_environment(self):
        # --token-file with mode 0600 is the preferred source.
        self.assertIn("['--token-file', 'tokenFile']", self.cli)
        self.assertIn("function readTokenFile(filePath)", self.cli)
        self.assertRegex(
            self.cli,
            r"if \(\(stats\.mode & 0o077\) !== 0\) \{",
            "a group/world-readable token file is not rejected",
        )
        self.assertIn("chmod 600", self.cli)
        self.assertIn("TOKEN_FILE_MAX_BYTES = 4096", self.cli)

        # The keychain is read through execFile, never through a shell string.
        self.assertIn("KEYCHAIN_SERVICE = 'example.ahoibrowser.control'", self.cli)
        self.assertIn("'find-generic-password'", self.cli)
        self.assertIn("execFileAsync(", self.cli)
        self.assertNotIn("execSync(", self.cli)
        self.assertNotIn("shell: true", self.cli)

        # The environment variable is the last resort, with a warning.
        self.assertIn("env.AHOI_CONTROL_TOKEN", self.cli)

        # Precedence: file, keychain, environment.
        self.assertLess(
            self.cli.index("if (options.tokenFile) return readTokenFile"),
            self.cli.index("const keychain = await lookupKeychainToken"))
        self.assertLess(
            self.cli.index("const keychain = await lookupKeychainToken"),
            self.cli.index("if (env.AHOI_CONTROL_TOKEN)"))

        # Without any usable source the bridge fails with its own exit code.
        self.assertIn("throw new TokenError(", self.cli)
        self.assertIn("return EXIT_TOKEN;", self.cli)

    def test_token_is_never_logged(self):
        for path in (ACP_CLIENT, CLI, MCP_SERVER):
            source = _read(path)
            self.assertEqual(
                [], _SECRET_INTERPOLATION.findall(source),
                f"{path.name} interpolates a token value into a string")
            for literal in _LOG_CALL.findall(source):
                self.assertNotRegex(
                    literal, _SECRET_INTERPOLATION,
                    f"{path.name} logs a token value: {literal}")
            # Diagnostics never go to stdout, which carries JSON-RPC only.
            self.assertNotIn("console.log(", source)

        # The token leaves the process only in the session.hello frame.
        self.assertIn("token: this.token,", self.acp_client)
        self.assertNotIn("JSON.stringify(this.token)", self.acp_client)
        self.assertNotIn("this.token +", self.acp_client)

    def test_journey_script_records_its_acceptance_criteria(self):
        self.assertTrue(JOURNEY.is_file(), "journey.mjs is missing")
        source = _read(JOURNEY)

        recorded = set(re.findall(r"record\('(AC-\d+[a-z]?)'", source))
        self.assertEqual(set(), JOURNEY_CRITERIA - recorded,
                         "journey steps are missing for these criteria")

        # The evidence belongs to the bridge surface: the script starts the real
        # bridge binary with a 0600 token file and talks MCP to it.
        self.assertIn("bin/ahoi-mcp.mjs", source)
        self.assertIn("'--token-file'", source)
        self.assertIn("tools/call", source)
        self.assertIn("tools/list", source)
        # One failing step must not hide the others, and the exit code reports
        # the failures.
        self.assertIn("process.exit(failed.length === 0 ? 0 : 1)", source)


if __name__ == "__main__":
    unittest.main()
