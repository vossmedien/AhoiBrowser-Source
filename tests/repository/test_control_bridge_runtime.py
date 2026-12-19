"""Runs the ahoi-mcp bridge against a scripted ACP socket (review finding M-6)."""

import json
import os
import shutil
import socket
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRIDGE = ROOT / "tools/ahoi-mcp/bin/ahoi-mcp.mjs"
TOKEN = "t" * 43


class FakeBrowser(threading.Thread):
    """Answers session.hello; every other request goes to `behave`."""

    def __init__(self, path, behave):
        super().__init__(daemon=True)
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.listener.bind(path)
        self.listener.listen(4)
        self.behave = behave
        self.requests = []
        self.connections = 0
        self.refuse_hello = 0

    def run(self):
        while True:
            try:
                connection, _ = self.listener.accept()
            except OSError:
                return
            self.connections += 1
            threading.Thread(
                target=self.serve, args=(connection,), daemon=True
            ).start()

    def serve(self, connection):
        with connection, connection.makefile("r") as lines:
            for line in lines:
                request = json.loads(line)
                if request["method"] == "session.hello":
                    if self.refuse_hello:
                        self.refuse_hello -= 1
                        self.refuse(connection, request)
                        continue
                    self.answer(connection, request, {"protocol": "acp/1"})
                    continue
                self.requests.append(request)
                self.behave(self, connection, request)

    @staticmethod
    def refuse(connection, request):
        response = {
            "jsonrpc": "2.0",
            "id": request["id"],
            "error": {"code": -32001, "message": "unauthorized",
                      "data": {"code": "unauthorized"}},
        }
        connection.sendall((json.dumps(response) + "\n").encode())

    @staticmethod
    def answer(connection, request, result):
        frame = {"jsonrpc": "2.0", "id": request["id"], "ok": True}
        frame["result"] = result
        connection.sendall((json.dumps(frame) + "\n").encode())


@unittest.skipUnless(shutil.which("node"), "node is not installed")
class BridgeRuntimeTest(unittest.TestCase):
    def start(self, behave, timeout_ms=150):
        # A short path: `sun_path` holds 104 bytes.
        directory = tempfile.mkdtemp(prefix="ahoi", dir="/tmp")
        self.addCleanup(shutil.rmtree, directory)
        socket_path = os.path.join(directory, "control.sock")
        token_path = Path(directory) / "token"
        token_path.write_text(TOKEN)
        token_path.chmod(0o600)
        self.browser = FakeBrowser(socket_path, behave)
        self.browser.start()
        self.addCleanup(self.browser.listener.close)
        self.bridge = subprocess.Popen(
            [
                "node", str(BRIDGE), "--socket", socket_path,
                "--token-file", str(token_path),
                "--timeout", str(timeout_ms),
            ],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, text=True, bufsize=1,
        )
        self.addCleanup(self.bridge.wait)
        self.addCleanup(self.bridge.stdin.close)
        self.addCleanup(self.bridge.stdout.close)
        self.addCleanup(self.bridge.kill)
        self.lines = []
        threading.Thread(target=self.collect, daemon=True).start()
        self.send({
            "jsonrpc": "2.0", "id": 1, "method": "initialize",
            "params": {"protocolVersion": "2025-06-18", "clientInfo": {"name": "t"}},
        })
        self.wait_for(lambda m: m.get("id") == 1)

    def collect(self):
        try:
            for line in self.bridge.stdout:
                self.lines.append(json.loads(line))
        except ValueError:
            pass

    def send(self, message):
        self.bridge.stdin.write(json.dumps(message) + "\n")
        self.bridge.stdin.flush()

    def call(self, request_id, name, arguments):
        self.send({
            "jsonrpc": "2.0", "id": request_id, "method": "tools/call",
            "params": {"name": name, "arguments": arguments},
        })

    def wait_for(self, predicate, seconds=5):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            for message in self.lines:
                if predicate(message):
                    return message
            time.sleep(0.01)
        self.fail(f"no matching message in {self.lines}")

    def test_screenshots_are_mcp_images_once_including_batch_steps(self):
        def behave(browser, connection, request):
            result = {"dataBase64": "YWJjZA==", "width": 1, "height": 1}
            if request["method"] == "batch":
                result = {"results": [{"ok": True, "result": result}]}
            browser.answer(connection, request, result)

        self.start(behave)
        step = {"method": "page.screenshot", "params": {"tabId": "t"}}
        for index, name in enumerate(("page.screenshot", "batch"), 2):
            self.call(index, name, step["params"] if index == 2 else {"steps": [step]})
            result = self.wait_for(lambda m: m.get("id") == index)["result"]
            self.assertEqual(json.dumps(result).count("YWJjZA=="), 1)
            meta = result["structuredContent"]
            self.assertEqual(json.loads(result["content"][0]["text"]), meta)
            if index == 3:
                meta = meta["results"][0]["result"]
            self.assertEqual(meta["bytes"], 4)
            self.assertEqual(result["content"][meta["contentIndex"]]["type"], "image")

    def test_a_tool_with_a_longer_budget_outlives_the_default_timeout(self):
        def behave(browser, connection, request):
            threading.Timer(
                0.5, browser.answer, (connection, request, {"matched": False})
            ).start()

        self.start(behave)
        self.call(2, "page.wait_for", {"tabId": "t", "timeoutMs": 45000})
        answer = self.wait_for(lambda m: m.get("id") == 2)
        self.assertEqual(answer["result"]["structuredContent"], {"matched": False})
        self.assertEqual(len(self.browser.requests), 1)

    def test_a_timed_out_call_is_retried_with_its_request_id(self):
        def behave(browser, connection, request):
            # The first send stays unanswered, as a slow mutation would.
            if len(browser.requests) >= 2:
                browser.answer(connection, request, {"ok": True})

        self.start(behave)
        self.call(2, "tab.close", {"tabId": "t"})
        answer = self.wait_for(lambda m: m.get("id") == 2)
        self.assertEqual(answer["result"]["structuredContent"], {"ok": True})
        first, second = self.browser.requests
        self.assertTrue(first["request_id"])
        self.assertEqual(first["request_id"], second["request_id"])
        self.assertNotEqual(first["id"], second["id"])

    def test_a_timed_out_call_without_replay_is_not_sent_again(self):
        def behave(browser, connection, request):
            pass

        self.start(behave)
        self.call(2, "page.click", {"tabId": "t", "selector": "#go"})
        answer = self.wait_for(lambda m: m.get("id") == 2)
        self.assertIn("error", answer)
        self.assertEqual(len(self.browser.requests), 1)

    def test_two_calls_carry_different_request_ids(self):
        self.start(lambda b, c, r: b.answer(c, r, {"ok": True}))
        self.call(2, "tab.close", {"tabId": "a"})
        self.call(3, "tab.close", {"tabId": "b"})
        self.wait_for(lambda m: m.get("id") == 2)
        self.wait_for(lambda m: m.get("id") == 3)
        first, second = self.browser.requests
        self.assertNotEqual(first["request_id"], second["request_id"])

    def test_ping_answers_during_a_running_call(self):
        def behave(browser, connection, request):
            threading.Timer(
                0.5, browser.answer, (connection, request, {"matched": True})
            ).start()

        self.start(behave)
        self.call(2, "page.wait_for", {"tabId": "t", "timeoutMs": 45000})
        deadline = time.monotonic() + 5
        while not self.browser.requests and time.monotonic() < deadline:
            time.sleep(0.01)
        self.send({"jsonrpc": "2.0", "id": 3, "method": "ping"})
        self.wait_for(lambda m: m.get("id") == 3)
        ids = [m.get("id") for m in self.lines]
        self.assertNotIn(2, ids)
        self.wait_for(lambda m: m.get("id") == 2)

    def test_a_reconnect_is_reported(self):
        def behave(browser, connection, request):
            browser.answer(connection, request, {"ok": True})
            if len(browser.requests) == 1:
                connection.shutdown(socket.SHUT_RDWR)

        self.start(behave)
        self.call(2, "tab.close", {"tabId": "t"})
        self.wait_for(lambda m: m.get("id") == 2)
        time.sleep(0.1)
        self.call(3, "tab.close", {"tabId": "t"})
        note = self.wait_for(
            lambda m: m.get("method") == "notifications/ahoi/reconnected"
        )
        self.assertTrue(note["params"]["subscriptionsLost"])
        self.assertEqual(self.browser.connections, 2)

    def test_a_refused_first_handshake_is_no_reconnect(self):
        def behave(browser, connection, request):
            browser.answer(connection, request, {"ok": True})

        self.start(behave)
        self.browser.refuse_hello = 1
        self.call(2, "tab.close", {"tabId": "t"})
        self.wait_for(lambda m: m.get("id") == 2)
        self.call(3, "tab.close", {"tabId": "t"})
        self.wait_for(lambda m: m.get("id") == 3)
        time.sleep(0.1)
        self.assertFalse(
            [m for m in self.lines
             if m.get("method") == "notifications/ahoi/reconnected"]
        )


if __name__ == "__main__":
    unittest.main()
