"""Contract tests for the ahoi-mcp command line (AC-15, AC-60).

These run without a browser: the bridge's tool list is static, and the missing
socket path is exactly the failure AC-15 describes.
"""

import json
import pathlib
import re
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
BRIDGE = ROOT / "tools/ahoi-mcp"
ENTRY = BRIDGE / "bin/ahoi-mcp.mjs"
PACKAGE = BRIDGE / "package.json"
SCHEMA = ROOT / "schemas/control-tools.json"


def _run(args, timeout=60):
    return subprocess.run(["node", str(ENTRY), *args], cwd=BRIDGE,
                          capture_output=True, text=True, timeout=timeout)


class BridgeCliTest(unittest.TestCase):
    def test_the_bridge_has_no_runtime_dependencies(self):
        # AC-60 asks for a working start from a fresh install. With no
        # dependencies at all there is nothing to install, which is the
        # strongest form of that promise.
        package = json.loads(PACKAGE.read_text(encoding="utf-8"))
        self.assertNotIn("dependencies", package)
        self.assertNotIn("devDependencies", package)

    def test_list_tools_needs_no_socket_and_matches_the_schema(self):
        result = _run(["--list-tools"])
        self.assertEqual(0, result.returncode, result.stderr)
        listed = json.loads(result.stdout)
        offered = sorted(tool["name"] for tool in listed["tools"])
        schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
        expected = sorted(tool["name"] for tool in schema["tools"]
                          if tool["name"] != "session.hello")
        # The bridge answers these itself; the ACP contract never uses the prefix.
        self.assertFalse([name for name in expected if name.startswith("bridge.")])
        expected = sorted([*expected, "bridge.profile", "bridge.save_value"])
        self.assertEqual(expected, offered)

    def test_missing_socket_fails_with_a_readable_message(self):
        with tempfile.TemporaryDirectory() as directory:
            token = pathlib.Path(directory) / "token.txt"
            token.write_text("journey-token\n", encoding="utf-8")
            token.chmod(0o600)
            result = _run(["--socket", "/nonexistent/ahoi-control.sock",
                           "--token-file", str(token)])
        self.assertNotEqual(0, result.returncode)
        self.assertTrue(result.stderr.strip(),
                        "a failed start must explain itself on stderr")
        # The message names the path, so a caller can fix it.
        self.assertIn("ahoi-control.sock", result.stderr)

    def test_a_world_readable_token_file_is_refused(self):
        # A token in a group- or world-readable file defeats the socket mode.
        with tempfile.TemporaryDirectory() as directory:
            token = pathlib.Path(directory) / "token.txt"
            token.write_text("journey-token\n", encoding="utf-8")
            token.chmod(0o644)
            result = _run(["--socket", "/nonexistent/ahoi-control.sock",
                           "--token-file", str(token)])
        self.assertNotEqual(0, result.returncode)
        self.assertIn("chmod 600", result.stderr)

    def test_the_journey_only_names_published_tools(self):
        # A renamed or invented tool would make the journey pass on a stale
        # contract, so every call site is checked against the schema.
        journey = (BRIDGE / "scripts/journey.mjs").read_text(encoding="utf-8")
        schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
        published = {tool["name"] for tool in schema["tools"]}
        called = set(re.findall(r"(?:call|attempt)\('([a-z_]+\.[a-z_.]+)'",
                                journey))
        self.assertTrue(called, "the journey must call tools")
        self.assertEqual(set(), called - published - {"session.hello"})

    def test_the_probe_covers_the_protocol_error_codes(self):
        probe = (BRIDGE / "scripts/protocol-probe.mjs").read_text(encoding="utf-8")
        for criterion in ("AC-04a", "AC-04b", "AC-04c", "AC-56"):
            self.assertIn(criterion, probe)
        for code in ("method_not_found", "parse_error", "message_too_large"):
            self.assertIn(code, probe)


if __name__ == "__main__":
    unittest.main()
