"""Contract tests for the ahoi-mcp bridge: ACP/1 tool schema <-> MCP tools.

The bridge is a dependency-free Node stdio server. These tests need only
``node`` (>= 20): the schema comparison and the ``--list-tools`` path run
without any socket, and the stdio journey talks to a fake ACP/1 peer on a
temporary UNIX socket in this process. The keychain is exercised through a
fake ``security`` binary, so no real credential store is touched.
"""

import json
import os
import pathlib
import queue
import shutil
import socket
import subprocess
import tempfile
import threading
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BRIDGE = ROOT / "tools/ahoi-mcp/bin/ahoi-mcp.mjs"
CONTRACT = ROOT / "schemas/control-tools.json"
PACKAGE = ROOT / "tools/ahoi-mcp/package.json"
NODE = shutil.which("node")

# 43 characters, above the contract's minLength of 32.
TOKEN = "contract-test-token-0123456789abcdefghij"
# Answered by the bridge itself, listed after the ACP contract.
BRIDGE_TOOLS = ["bridge.profile", "bridge.save_value"]
KEYCHAIN_TOKEN = "keychain-token-0123456789abcdefghijklmn"
KEYCHAIN_SERVICE = "app.ahoibrowser.control"
READ_ONLY_SCOPES = {"read_structure", "read_content", "read_private"}

HELLO_RESULT = {
    "protocol": "acp/1",
    "product": "AhoiBrowser",
    "chromium": "155.0.0.0",
    "profilePath": "/tmp/profile",
    "scopes": ["read_structure"],
    "revision": 1,
}


def acp_result(message, payload):
    return {"jsonrpc": "2.0", "id": message["id"], "result": payload}


def acp_error(message, code, text, data=None):
    error = {"code": code, "message": text}
    if data is not None:
        error["data"] = data
    return {"jsonrpc": "2.0", "id": message["id"], "error": error}


def bridge_env(**overrides):
    env = {
        key: value
        for key, value in os.environ.items()
        if key
        not in {
            "AHOI_CONTROL_TOKEN",
            "AHOI_CONTROL_SOCKET",
            "AHOI_CONTROL_KEYCHAIN_ACCOUNT",
        }
    }
    env.update(overrides)
    return env


def write_token_file(directory, token=TOKEN, mode=0o600):
    path = pathlib.Path(directory) / "control.token"
    path.write_text(token + "\n", encoding="utf-8")
    os.chmod(path, mode)
    return path


def write_fake_security(directory, token=KEYCHAIN_TOKEN, exit_code=0):
    """Stands in for `security find-generic-password`; records its argv."""
    binary = pathlib.Path(directory) / "security"
    argv_file = pathlib.Path(directory) / "security.argv"
    lines = [
        "#!/bin/sh",
        f"printf '%s\\n' \"$@\" > '{argv_file}'",
    ]
    if token is not None:
        lines.append(f"printf '%s\\n' '{token}'")
    if exit_code != 0:
        lines.append("printf 'security: item not found\\n' >&2")
    lines.append(f"exit {exit_code}")
    binary.write_text("\n".join(lines) + "\n", encoding="utf-8")
    os.chmod(binary, 0o755)
    return binary, argv_file


class FakeControlServer:
    """ACP/1 peer on a temporary UNIX socket, one JSON frame per line."""

    def __init__(self, directory, handlers):
        self.path = pathlib.Path(directory) / "control.sock"
        self.handlers = handlers
        self.received = []
        self._listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._listener.bind(str(self.path))
        self._listener.listen(1)
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def __enter__(self):
        self._thread.start()
        return self

    def __exit__(self, *_exc):
        self._listener.close()
        self._thread.join(timeout=10)

    def _serve(self):
        try:
            connection, _ = self._listener.accept()
        except OSError:
            return
        with connection:
            stream = connection.makefile("rwb")
            try:
                for raw in stream:
                    try:
                        message = json.loads(raw)
                    except json.JSONDecodeError:
                        continue
                    self.received.append(message)
                    handler = self.handlers.get(message.get("method"))
                    if handler is None:
                        continue
                    response = handler(message)
                    if response is not None:
                        stream.write((json.dumps(response) + "\n").encode())
                        stream.flush()
            finally:
                stream.close()


class Bridge:
    """Runs the bridge as a child process and frames JSON-RPC over pipes."""

    def __init__(self, arguments, env=None):
        self.process = subprocess.Popen(
            [NODE, str(BRIDGE), *arguments],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
            env=env or bridge_env(),
        )
        self.lines = queue.Queue()
        self.stderr = []
        self._pumps = [
            threading.Thread(target=self._pump_stdout, daemon=True),
            threading.Thread(target=self._pump_stderr, daemon=True),
        ]
        for pump in self._pumps:
            pump.start()

    def _pump_stdout(self):
        for line in self.process.stdout:
            self.lines.put(line)

    def _pump_stderr(self):
        for line in self.process.stderr:
            self.stderr.append(line)

    def send(self, message):
        self.process.stdin.write(json.dumps(message) + "\n")
        self.process.stdin.flush()

    def request(self, request_id, method, params=None):
        message = {"jsonrpc": "2.0", "id": request_id, "method": method}
        if params is not None:
            message["params"] = params
        self.send(message)
        return self.receive()

    def receive(self, timeout=15):
        # Every stdout line must be JSON-RPC; anything else fails here.
        return json.loads(self.lines.get(timeout=timeout))

    def leftovers(self):
        remaining = []
        while True:
            try:
                remaining.append(self.lines.get_nowait())
            except queue.Empty:
                return remaining

    def close(self):
        try:
            self.process.stdin.close()
        except OSError:
            pass
        try:
            self.process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait(timeout=15)
        for pump in self._pumps:
            pump.join(timeout=5)
        for stream in (self.process.stdout, self.process.stderr):
            if stream is not None:
                stream.close()


def run_bridge(arguments, env=None, timeout=60):
    return subprocess.run(
        [NODE, str(BRIDGE), *arguments],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
        env=env or bridge_env(),
    )


@unittest.skipUnless(NODE, "the ahoi-mcp bridge needs node >= 20")
class ControlToolSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.contract = json.loads(CONTRACT.read_text(encoding="utf-8"))
        # Only the handshake stays bridge-internal; `batch` (scope "none",
        # every step checked on its own) is an ordinary MCP tool.
        cls.expected = [
            tool
            for tool in cls.contract["tools"]
            if tool["name"] != "session.hello"
        ]

    def test_list_tools_matches_contract(self):
        completed = run_bridge(["--list-tools", "--schema", str(CONTRACT)])
        self.assertEqual(0, completed.returncode, completed.stderr)
        listed = json.loads(completed.stdout)["tools"]

        self.assertEqual(
            [tool["name"] for tool in self.expected] + BRIDGE_TOOLS,
            [tool["name"] for tool in listed],
        )
        for contract_tool, tool in zip(self.expected, listed):
            with self.subTest(tool=tool["name"]):
                self.assertEqual(contract_tool["summary"], tool["description"])
                self.assertEqual(contract_tool["params"], tool["inputSchema"])
                self.assertEqual(
                    contract_tool["params"].get("required", []),
                    tool["inputSchema"].get("required", []),
                )
                self.assertEqual(
                    contract_tool["scope"] in READ_ONLY_SCOPES,
                    tool["annotations"]["readOnlyHint"],
                )

        names = [tool["name"] for tool in listed]
        # A batch may quit the app or delete a folder in any step, so a client
        # must never treat one approval of it as harmless.
        batch = listed[names.index("batch")]
        self.assertTrue(batch["annotations"]["destructiveHint"])
        self.assertFalse(batch["annotations"]["readOnlyHint"])
        # session.hello carries the token and is sent by the bridge itself.
        self.assertNotIn("session.hello", names)
        self.assertEqual(len(set(names)), len(names))

    def test_contract_uses_the_scope_model_v2(self):
        scopes = set(self.contract["scopes"])
        # A silent return to the coarse v1 `read` scope would make the
        # readOnlyHint derivation meaningless again.
        self.assertNotIn("read", scopes)
        for scope in ("read_structure", "read_content", "page_script"):
            self.assertIn(scope, scopes)
        self.assertTrue(
            any(tool.get("scope") == "read_content" for tool in self.expected)
        )

    def test_version_matches_package_json(self):
        completed = run_bridge(["--version"])
        self.assertEqual(0, completed.returncode, completed.stderr)
        package = json.loads(PACKAGE.read_text(encoding="utf-8"))
        self.assertEqual(package["version"], completed.stdout.strip())

    def test_missing_socket_exits_with_setup_error(self):
        with tempfile.TemporaryDirectory() as directory:
            missing = pathlib.Path(directory) / "control.sock"
            completed = run_bridge(
                [
                    "--socket",
                    str(missing),
                    "--token-file",
                    str(write_token_file(directory)),
                ]
            )
        self.assertEqual(2, completed.returncode)
        self.assertEqual("", completed.stdout)
        self.assertIn("control socket", completed.stderr)
        self.assertIn(str(missing), completed.stderr)

    def test_missing_token_exits_with_code_3(self):
        with tempfile.TemporaryDirectory() as directory:
            binary, _argv_file = write_fake_security(
                directory, token=None, exit_code=44
            )
            completed = run_bridge(
                [
                    "--socket",
                    str(pathlib.Path(directory) / "control.sock"),
                    "--keychain-binary",
                    str(binary),
                ]
            )
        self.assertEqual(3, completed.returncode)
        self.assertEqual("", completed.stdout)
        self.assertIn("no control token", completed.stderr)
        self.assertIn(KEYCHAIN_SERVICE, completed.stderr)
        self.assertIn("--token-file", completed.stderr)

    def test_token_file_must_not_be_shared(self):
        with tempfile.TemporaryDirectory() as directory:
            completed = run_bridge(
                [
                    "--socket",
                    str(pathlib.Path(directory) / "control.sock"),
                    "--token-file",
                    str(write_token_file(directory, mode=0o644)),
                ]
            )
        self.assertEqual(3, completed.returncode)
        self.assertEqual("", completed.stdout)
        self.assertIn("chmod 600", completed.stderr)

    def test_argv_token_is_a_warned_test_path(self):
        with tempfile.TemporaryDirectory() as directory:
            completed = run_bridge(
                [
                    "--socket",
                    str(pathlib.Path(directory) / "control.sock"),
                    "--token",
                    TOKEN,
                ]
            )
        self.assertEqual(2, completed.returncode)
        self.assertIn("warning: token from --token", completed.stderr)
        self.assertIn("control socket", completed.stderr)

    def test_environment_token_is_only_a_warned_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            binary, _argv_file = write_fake_security(
                directory, token=None, exit_code=44
            )
            completed = run_bridge(
                [
                    "--socket",
                    str(pathlib.Path(directory) / "control.sock"),
                    "--keychain-binary",
                    str(binary),
                ],
                env=bridge_env(AHOI_CONTROL_TOKEN=TOKEN),
            )
        self.assertEqual(2, completed.returncode)
        self.assertIn(
            "warning: token from AHOI_CONTROL_TOKEN", completed.stderr
        )
        self.assertIn("control socket", completed.stderr)

    def test_keychain_token_is_read_with_security_binary(self):
        handlers = {
            "session.hello": lambda message: acp_result(
                message, HELLO_RESULT
            ),
            "window.list": lambda message: acp_result(
                message, {"windows": []}
            ),
        }
        with tempfile.TemporaryDirectory() as directory:
            # The profile directory name is the default keychain account.
            profile = pathlib.Path(directory) / "Default"
            profile.mkdir()
            binary, argv_file = write_fake_security(directory)
            with FakeControlServer(profile, handlers) as control:
                bridge = Bridge(
                    [
                        "--socket",
                        str(control.path),
                        "--keychain-binary",
                        str(binary),
                    ],
                    # The keychain must win over the documented test env var.
                    env=bridge_env(AHOI_CONTROL_TOKEN=TOKEN),
                )
                try:
                    bridge.request(
                        1, "initialize", {"protocolVersion": "2025-06-18"}
                    )
                    response = bridge.request(
                        2,
                        "tools/call",
                        {"name": "window.list", "arguments": {}},
                    )
                finally:
                    bridge.close()
                received = list(control.received)
            arguments = argv_file.read_text(encoding="utf-8").splitlines()
            stderr = "".join(bridge.stderr)

        structured = response["result"]["structuredContent"]
        self.assertEqual({"windows": []}, structured)
        self.assertEqual(KEYCHAIN_TOKEN, received[0]["params"]["token"])
        self.assertEqual(
            [
                "find-generic-password",
                "-s",
                KEYCHAIN_SERVICE,
                "-a",
                "Default",
                "-w",
            ],
            arguments,
        )
        self.assertNotIn("warning", stderr)

    def test_stdio_bridge_maps_tools_to_acp(self):
        handlers = {
            "session.hello": lambda message: acp_result(
                message, HELLO_RESULT
            ),
            "window.list": lambda message: acp_result(
                message, {"windows": []}
            ),
            "tab.list": lambda message: acp_error(
                message, "unauthorized", "token revoked"
            ),
        }
        with tempfile.TemporaryDirectory() as directory:
            token_file = write_token_file(directory)
            # A keychain entry exists but must not win over --token-file.
            binary, _argv_file = write_fake_security(directory)
            with FakeControlServer(directory, handlers) as control:
                bridge = Bridge(
                    [
                        "--socket",
                        str(control.path),
                        "--token-file",
                        str(token_file),
                        "--keychain-binary",
                        str(binary),
                    ]
                )
                try:
                    journey = self._run_stdio_journey(bridge)
                finally:
                    bridge.close()
                self.assertEqual([], bridge.leftovers())
                received = list(control.received)

        initialized, tools, called = journey
        self.assertEqual(
            "2025-06-18", initialized["result"]["protocolVersion"]
        )
        self.assertIn("tools", initialized["result"]["capabilities"])
        server_info = initialized["result"]["serverInfo"]
        self.assertEqual("ahoi-mcp", server_info["name"])

        self.assertEqual(
            [tool["name"] for tool in self.expected] + BRIDGE_TOOLS,
            [tool["name"] for tool in tools["result"]["tools"]],
        )
        content = json.loads(called["result"]["content"][0]["text"])
        self.assertEqual({"windows": []}, content)
        structured = called["result"]["structuredContent"]
        self.assertEqual({"windows": []}, structured)

        # The bridge authenticates first, then forwards the tool call verbatim.
        self.assertEqual("session.hello", received[0]["method"])
        self.assertEqual(TOKEN, received[0]["params"]["token"])
        self.assertTrue(
            received[0]["params"]["client"].startswith(
                "ahoi-mcp/contract-test"
            )
        )
        forwarded = [
            frame for frame in received if frame["method"] == "tab.list"
        ]
        self.assertEqual(1, len(forwarded))
        self.assertEqual({}, forwarded[0]["params"])

    def _run_stdio_journey(self, bridge):
        initialized = bridge.request(
            1,
            "initialize",
            {
                "protocolVersion": "2025-06-18",
                "capabilities": {},
                "clientInfo": {"name": "contract-test", "version": "1.0.0"},
            },
        )
        bridge.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        self.assertEqual({}, bridge.request(2, "ping")["result"])
        tools = bridge.request(3, "tools/list")
        called = bridge.request(
            4, "tools/call", {"name": "window.list", "arguments": {}}
        )
        denied = bridge.request(
            5, "tools/call", {"name": "tab.list", "arguments": {}}
        )
        self.assertEqual(-32001, denied["error"]["code"])
        self.assertEqual("unauthorized", denied["error"]["data"]["acpCode"])
        self.assertEqual("token revoked", denied["error"]["message"])

        unknown_tool = bridge.request(
            6, "tools/call", {"name": "session.hello", "arguments": {}}
        )
        self.assertEqual(-32602, unknown_tool["error"]["code"])
        self.assertIn("session.hello", unknown_tool["error"]["message"])

        missing = bridge.request(
            7,
            "tools/call",
            {"name": "page.evaluate", "arguments": {"tabId": "t"}},
        )
        self.assertEqual(-32602, missing["error"]["code"])
        self.assertIn("expression", missing["error"]["message"])

        unknown_method = bridge.request(8, "resources/list")
        self.assertEqual(-32601, unknown_method["error"]["code"])
        return initialized, tools, called

    def test_silent_tool_call_times_out_as_job_failed(self):
        handlers = {
            "session.hello": lambda message: acp_result(
                message, HELLO_RESULT
            )
        }
        with tempfile.TemporaryDirectory() as directory:
            token_file = write_token_file(directory)
            with FakeControlServer(directory, handlers) as control:
                bridge = Bridge(
                    [
                        "--socket",
                        str(control.path),
                        "--token-file",
                        str(token_file),
                        "--timeout",
                        "400",
                    ]
                )
                try:
                    bridge.request(
                        1, "initialize", {"protocolVersion": "2025-06-18"}
                    )
                    response = bridge.request(
                        2, "tools/call", {"name": "tab.list", "arguments": {}}
                    )
                finally:
                    bridge.close()

        self.assertEqual(-32002, response["error"]["code"])
        self.assertEqual("job_failed", response["error"]["data"]["acpCode"])
        self.assertIn("tab.list", response["error"]["message"])


if __name__ == "__main__":
    unittest.main()
