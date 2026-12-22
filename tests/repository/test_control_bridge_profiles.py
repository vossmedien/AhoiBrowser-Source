"""Profile choice, per-profile tokens and hidden credentials of ahoi-mcp."""

import base64
import hashlib
import json
import os
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.repository.test_control_bridge_runtime import BRIDGE, FakeBrowser

# Built from parts, so no secret scanner mistakes the fixtures for real keys.
STRIPE = "sk_" + "live_" + "A1b2C3d4" * 4
WEBHOOK = "whsec_" + "Z9y8X7w6" * 4


@unittest.skipUnless(shutil.which("node"), "node is not installed")
class BridgeProfileTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="ahoi", dir="/tmp"))
        self.addCleanup(shutil.rmtree, self.root)
        self.data = self.root / "data"
        self.tokens = self.root / "config"
        self.names = {}
        self.browsers = {}

    def profile(self, directory, name=None, running=True, token=None, value=None):
        root = self.data / directory
        root.mkdir(parents=True)
        token = token or (directory[-1] * 43)
        digest = base64.urlsafe_b64encode(hashlib.sha256(token.encode()).digest())
        record = {"hash": digest.decode().rstrip("="), "label": "t", "scopes": []}
        (root / "Preferences").write_text(json.dumps(
            {"ahoi": {"control": {"enabled": True, "tokens": {"id-" + directory: record}}}}))
        self.names[directory] = {"name": name or directory}
        (self.data / "Local State").write_text(
            json.dumps({"profile": {"info_cache": self.names}}))
        if running:
            browser = FakeBrowser(str(root / "control.sock"), lambda b, c, r: b.answer(
                c, r, {"value": value, "from": directory}))
            browser.start()
            self.addCleanup(browser.listener.close)
            self.browsers[directory] = browser
        return token

    def store(self, name, token):
        path = self.tokens / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(token)
        path.chmod(0o600)

    def keychain(self, body):
        path = self.root / "security"
        path.write_text("#!/bin/sh\n" + body + "\n")
        path.chmod(0o700)
        return str(path)

    def run_bridge(self, calls, *arguments, security="exit 44"):
        frames = [{"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {}}]
        environment = {
            **{k: v for k, v in os.environ.items() if not k.startswith("AHOI_")},
            "AHOI_USER_DATA_DIR": str(self.data),
            "AHOI_CONTROL_TOKEN_DIR": str(self.tokens),
            "AHOI_VALUE_DIR": str(self.root / "values"),
        }
        process = subprocess.Popen(
            ["node", str(BRIDGE), "--keychain-binary", self.keychain(security), *arguments],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, env=environment)
        frames += [{"jsonrpc": "2.0", "id": i, "method": "tools/call",
                    "params": {"name": name, "arguments": args}}
                   for i, (name, args) in enumerate(calls, 1)]
        answers = []
        try:
            for frame in frames:
                process.stdin.write(json.dumps(frame) + "\n")
                process.stdin.flush()
                answer = {}
                while answer.get("id") != frame["id"]:  # Skips notifications.
                    line = process.stdout.readline()
                    self.assertTrue(line, "the bridge exited without an answer")
                    answer = json.loads(line)
                answers.append(answer)
            process.stdin.close()
            process.wait(10)
            self.stderr = process.stderr.read()
        finally:
            process.kill()
            process.wait()
            process.stdout.close()
            process.stderr.close()
        return answers[1:]

    def test_the_only_open_profile_is_used_with_its_own_token(self):
        self.store("control.token", self.profile("Default", running=False))
        self.store("tokens/Profile 2.token", self.profile("Profile 2"))
        answer, = self.run_bridge([("tab.list", {})])
        self.assertEqual("Profile 2", answer["result"]["structuredContent"]["from"])

    def test_a_foreign_token_is_never_sent(self):
        self.store("control.token", self.profile("Default", running=False))
        self.profile("Profile 2")
        answer, = self.run_bridge([("tab.list", {})])
        self.assertIn('--store-token --profile "Profile 2"', answer["error"]["message"])
        # Only the liveness probe connected; nothing was requested.
        self.assertEqual([], self.browsers["Profile 2"].requests)

    def test_several_open_profiles_need_a_choice(self):
        for directory in ("Default", "Profile 2"):
            token = self.profile(directory, name="N " + directory)
            self.store(f"tokens/{directory}.token", token)
        refused, chosen, first, _, second = self.run_bridge([
            ("tab.list", {}),
            ("bridge.profile", {"profile": "N Profile 2"}), ("tab.list", {}),
            ("bridge.profile", {"profile": "Default"}), ("tab.list", {}),
        ])
        self.assertIn("bridge.profile", refused["error"]["message"])
        self.assertIn("Profile 2", refused["error"]["message"])
        self.assertEqual("Profile 2", chosen["result"]["structuredContent"]["selected"])
        self.assertEqual("Profile 2", first["result"]["structuredContent"]["from"])
        self.assertEqual("Default", second["result"]["structuredContent"]["from"])
        answer, = self.run_bridge([("tab.list", {})], "--profile", "Default")
        self.assertEqual("Default", answer["result"]["structuredContent"]["from"])

    def test_a_closed_browser_is_named_and_the_bridge_stays_up(self):
        self.profile("Profile 2", name="Arbeit", running=False)
        (self.data / "Profile 2/control.sock").write_text("")
        closed, listed = self.run_bridge([("tab.list", {}), ("bridge.profile", {})])
        self.assertIn('"Profile 2" (Arbeit)', closed["error"]["message"])
        self.assertFalse(listed["result"]["structuredContent"]["profiles"][0]["running"])

    def test_store_token_reads_the_keychain_by_token_id(self):
        token = self.profile("Profile 2")
        environment = {**os.environ, "AHOI_USER_DATA_DIR": str(self.data),
                       "AHOI_CONTROL_TOKEN_DIR": str(self.tokens)}
        security = self.keychain(
            f'case "$*" in *"-a id-Profile 2 -w"*) echo {token};; *) exit 44;; esac')
        done = subprocess.run(
            ["node", str(BRIDGE), "--store-token", "--keychain-binary", security],
            env=environment, capture_output=True, text=True, timeout=20)
        self.assertEqual(0, done.returncode, done.stderr)
        self.assertNotIn(token, done.stdout + done.stderr)
        path = self.tokens / "tokens/Profile 2.token"
        self.assertEqual(token, path.read_text())
        self.assertEqual(0o600, stat.S_IMODE(path.stat().st_mode))

    def test_known_credentials_are_hidden_unless_asked_for(self):
        page = {"text": f"Key {STRIPE}, hook {WEBHOOK}.", STRIPE: ["ok"]}
        self.store("control.token", self.profile("Default", value=page))
        answer, = self.run_bridge([("page.content", {"tabId": "t", "format": "text"})])
        text = json.dumps(answer)
        self.assertNotIn(STRIPE, text)
        self.assertNotIn(WEBHOOK, text)
        self.assertIn("[hidden: Stripe key]", text)
        self.assertIn("ok", text)
        shown, = self.run_bridge([("page.content", {"tabId": "t", "format": "text"})], "--show-secrets")
        self.assertIn(STRIPE, json.dumps(shown))

    def test_save_value_writes_a_private_file_and_never_replaces_one(self):
        self.store("control.token", self.profile("Default", value=STRIPE))
        arguments = {"tabId": "t", "expression": "x", "name": "stripe.key"}
        saved, again, escaped = self.run_bridge([
            ("bridge.save_value", arguments), ("bridge.save_value", arguments),
            ("bridge.save_value", {**arguments, "name": "../stripe.key"}),
        ])
        path = Path(saved["result"]["structuredContent"]["path"])
        self.assertEqual(STRIPE, path.read_text())
        self.assertEqual(0o600, stat.S_IMODE(path.stat().st_mode))
        self.assertEqual(0o700, stat.S_IMODE(path.parent.stat().st_mode))
        self.assertIn("already exists", again["error"]["message"])
        self.assertIn("plain file name", escaped["error"]["message"])
        self.assertNotIn(STRIPE, json.dumps([saved, again, escaped]) + self.stderr)


if __name__ == "__main__":
    unittest.main()
