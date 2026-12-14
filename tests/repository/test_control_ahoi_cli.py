"""Runs the `ahoi` command (P12 AC4/AC5, Z8 AC3) against a scripted ACP socket.

The fake browser answers session.hello and hands every other request to the
test. Nothing here needs a running AhoiBrowser.
"""

import hashlib
import json
import os
import shutil
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLI = ROOT / "tools/ahoi-cli/bin/ahoi.mjs"
PACKAGE = ROOT / "tools/ahoi-cli/package.json"
SKILL = ROOT / "tools/ahoi-cli/skill/SKILL.md"
TOKEN = "s3cr3t-" + "t" * 36

ESC = "\x1b"
RLO = "\u202e"


class FakeBrowser(threading.Thread):
    def __init__(self, path, answers, notifications=()):
        super().__init__(daemon=True)
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.listener.bind(path)
        self.listener.listen(4)
        self.answers = answers
        self.notifications = list(notifications)
        self.requests = []
        self.hello = None

    def run(self):
        while True:
            try:
                connection, _ = self.listener.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(connection,),
                             daemon=True).start()

    def send(self, connection, frame):
        connection.sendall((json.dumps(frame) + "\n").encode())

    def serve(self, connection):
        try:
            for line in connection.makefile("r"):
                request = json.loads(line)
                if request["method"] == "session.hello":
                    self.hello = request["params"]
                    if request["params"].get("token") != TOKEN:
                        self.send(connection, {
                            "jsonrpc": "2.0", "id": request["id"],
                            "error": {"code": "unauthorized",
                                      "message": "unauthorized"}})
                        continue
                    self.send(connection, {"jsonrpc": "2.0", "id": request["id"],
                                           "ok": True,
                                           "result": {"protocol": "acp/1"}})
                    continue
                self.requests.append(request)
                answer = self.answers.get(request["method"], {})
                if "error" in answer:
                    self.send(connection, {"jsonrpc": "2.0", "id": request["id"],
                                           "error": answer["error"]})
                    continue
                self.send(connection, {"jsonrpc": "2.0", "id": request["id"],
                                       "ok": True, "result": answer})
                if request["method"] == "events.subscribe":
                    for params in self.notifications:
                        self.send(connection, {"jsonrpc": "2.0",
                                               "method": params["event"],
                                               "params": params})
        except OSError:
            pass
        finally:
            connection.close()


@unittest.skipUnless(shutil.which("node"), "node is not installed")
class AhoiCliTest(unittest.TestCase):
    def setUp(self):
        # A short path: `sun_path` holds 104 bytes.
        self.dir = tempfile.mkdtemp(prefix="ahoi", dir="/tmp")
        self.addCleanup(shutil.rmtree, self.dir)
        self.socket = os.path.join(self.dir, "control.sock")
        self.token_file = Path(self.dir) / "token"
        self.token_file.write_text(TOKEN)
        self.token_file.chmod(0o600)
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith(("AHOI_", "CLAUDE_CONFIG", "CODEX_HOME"))}

    def browser(self, answers=None, notifications=()):
        browser = FakeBrowser(self.socket, answers or {}, notifications)
        browser.start()
        self.addCleanup(browser.listener.close)
        return browser

    def ahoi(self, *args, env=None, connect=True, stdin=None):
        argv = ["node", str(CLI)]
        if connect:
            argv += ["--socket", self.socket, "--token-file", str(self.token_file)]
        return subprocess.run(argv + list(args), capture_output=True, text=True,
                              timeout=30, env=env or self.env, input=stdin)

    def assert_clean(self, result):
        for stream in (result.stdout, result.stderr):
            self.assertNotIn(TOKEN, stream)
            self.assertNotIn(ESC, stream)
            self.assertNotIn(RLO, stream)

    # --- Package and usage --------------------------------------------------

    def test_the_command_has_no_dependencies_and_one_binary(self):
        package = json.loads(PACKAGE.read_text())
        self.assertEqual(package["bin"], {"ahoi": "bin/ahoi.mjs"})
        self.assertNotIn("dependencies", package)
        self.assertTrue(os.access(CLI, os.X_OK))

    def test_the_command_has_no_network_listener(self):
        # AC4: the same UNIX socket, no TCP port. measure.mjs serves its test
        # pages on 127.0.0.1 and is not part of the command.
        for source in (ROOT / "tools/ahoi-cli/src").glob("*.mjs"):
            text = source.read_text()
            self.assertNotIn("node:http", text, source.name)
            self.assertNotIn("listen(", text, source.name)
            self.assertNotIn("net.connect({ port", text, source.name)

    def test_usage_errors_exit_2_before_any_connection(self):
        for args in ([], ["frobnicate"], ["snapshot"], ["type", "t1", "e2"],
                     ["events"], ["batch", "[not json"], ["--nope", "tabs"],
                     ["events", "tab.created", "--exec"]):
            result = self.ahoi(*args)
            self.assertEqual(result.returncode, 2, (args, result.stderr))

    def test_a_group_readable_token_file_is_refused(self):
        self.token_file.chmod(0o644)
        result = self.ahoi("tabs")
        self.assertEqual(result.returncode, 3)
        self.assertIn("chmod 600", result.stderr)

    def test_a_rejected_token_exits_3_without_printing_it(self):
        self.browser()
        self.token_file.write_text("wrong-token-" + "x" * 30)
        result = self.ahoi("tabs")
        self.assertEqual(result.returncode, 3, result.stderr)
        self.assertIn("unauthorized", result.stderr)
        self.assertNotIn("wrong-token", result.stdout + result.stderr)

    # --- Calls ---------------------------------------------------------------

    def test_snapshot_sends_its_filters_and_cleans_the_page_text(self):
        browser = self.browser({"page.snapshot": {
            "snapshot": f'- button "Pay{ESC}[2J now{RLO}x" [ref=e4]\n',
            "url": "https://shop.example/", "title": f"Shop{ESC}]0;owned\a",
            "lines": 1, "refs": 1, "truncated": False}})
        result = self.ahoi("snapshot", "tab-1", "--interactive",
                           "--max-chars", "800", "--role", "button",
                           "--client", "Claude Code")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(browser.requests[0]["method"], "page.snapshot")
        self.assertEqual(browser.requests[0]["params"], {
            "tabId": "tab-1", "interactive": True, "maxChars": 800,
            "role": "button"})
        self.assertEqual(browser.hello["client"], "Claude Code")
        self.assertIn("[ref=e4]", result.stdout)
        self.assertIn("1 lines, 1 refs", result.stdout)
        self.assert_clean(result)

    def test_click_takes_a_ref_or_a_selector_and_prints_the_changes(self):
        browser = self.browser({"page.click": {"ok": True, "changes": {
            "added": ['dialog "Saved" [ref=e9]'], "removed": [],
            "changed": [{"ref": "e4", "before": 'button "Save"',
                         "after": 'button "Save" [disabled]'}]}}})
        result = self.ahoi("click", "tab-1", "e4")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(browser.requests[0]["params"],
                         {"tabId": "tab-1", "ref": "e4"})
        self.assertIn('+ dialog "Saved" [ref=e9]', result.stdout)
        self.assertIn("~ button \"Save\" [disabled] [ref=e4]", result.stdout)
        self.ahoi("click", "tab-1", "#save")
        self.assertEqual(browser.requests[1]["params"],
                         {"tabId": "tab-1", "selector": "#save"})

    def test_a_token_echoed_by_the_server_is_redacted(self):
        self.browser({"tab.list": {"tabs": [{
            "id": "t1", "title": f"leak {TOKEN}", "url": "https://a.example/",
            "active": True, "pinned": False, "sleeping": False}]}})
        for args in (["tabs"], ["tabs", "--json"], ["call", "tab.list"]):
            result = self.ahoi(*args)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("[redacted]", result.stdout)
            self.assert_clean(result)

    def test_json_output_escapes_direction_controls(self):
        self.browser({"page.content": {"text": f"a{RLO}b{ESC}c"}})
        result = self.ahoi("call", "page.content",
                           '{"tabId": "t", "format": "text"}')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["text"], f"a{RLO}b{ESC}c")
        self.assert_clean(result)

    def test_a_tool_error_exits_1(self):
        self.browser({"page.click": {"error": {
            "code": "scope_denied", "message": "needs page_script"}}})
        result = self.ahoi("click", "t", "e1")
        self.assertEqual(result.returncode, 1)
        self.assertIn("scope_denied", result.stderr)

    def test_batch_fills_the_tab_and_fails_on_a_failed_step(self):
        browser = self.browser({"batch": {
            "completed": 2, "failed": 1, "stopped": True, "results": [
                {"index": 0, "method": "page.type", "ok": True,
                 "result": {"ok": True}},
                {"index": 1, "method": "page.click", "ok": False,
                 "error": {"code": "not_found", "message": "gone"}}]}})
        steps = json.dumps([
            {"method": "page.type", "params": {"ref": "e2", "text": "x"}},
            {"method": "page.click", "params": {"ref": "e3", "tabId": "other"}},
            {"method": "tab.list"}])
        result = self.ahoi("batch", "-", "--tab", "tab-1", "--continue",
                           stdin=steps)
        self.assertEqual(result.returncode, 1, result.stderr)
        sent = browser.requests[0]["params"]
        self.assertEqual(sent["stopOnError"], False)
        self.assertEqual(sent["steps"][0]["params"]["tabId"], "tab-1")
        self.assertEqual(sent["steps"][1]["params"]["tabId"], "other")
        self.assertNotIn("params", sent["steps"][2])
        self.assertIn("[1] page.click: not_found: gone", result.stdout)

    # --- Events --------------------------------------------------------------

    def events(self):
        return [
            {"event": "tab.created", "revision": 3,
             "payload": {"tabId": "t9", "url": f"https://a.example/{RLO}"}},
            {"event": "page.error", "revision": 4,
             "payload": {"tabId": "t9", "message": f"boom{ESC}[31m"}},
        ]

    def test_events_print_one_clean_json_line_each(self):
        browser = self.browser({"events.subscribe": {"subscriptionId": "s1"}},
                               self.events())
        result = self.ahoi("events", "tab.created", "page.error", "--count", "2")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(browser.requests[0]["params"],
                         {"events": ["tab.created", "page.error"]})
        lines = result.stdout.strip().split("\n")
        self.assertEqual(len(lines), 2)
        self.assertEqual(json.loads(lines[1])["payload"]["message"],
                         f"boom{ESC}[31m")
        self.assert_clean(result)

    def test_full_urls_are_asked_for_explicitly(self):
        browser = self.browser({"events.subscribe": {}}, self.events()[:1])
        result = self.ahoi("events", "tab.created", "--full-urls",
                           "--count", "1")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(browser.requests[0]["params"]["fullUrls"], True)

    def test_exec_starts_the_program_per_event_without_a_shell(self):
        self.browser({"events.subscribe": {}}, self.events())
        out = Path(self.dir) / "seen"
        hook = Path(self.dir) / "hook.py"
        hook.write_text(
            "import json, os, sys\n"
            "event = json.load(sys.stdin)\n"
            f"with open({str(out)!r}, 'a') as f:\n"
            "    f.write(json.dumps({'event': event['event'],\n"
            "        'env': os.environ.get('AHOI_EVENT'),\n"
            "        'token': os.environ.get('AHOI_CONTROL_TOKEN'),\n"
            "        'argv': sys.argv[1:]}) + '\\n')\n")
        env = dict(self.env, AHOI_CONTROL_TOKEN=TOKEN)
        result = self.ahoi("events", "tab.created", "page.error", "--count", "2",
                           "--exec", sys.executable, str(hook), "$(touch x); y",
                           env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        seen = [json.loads(line) for line in out.read_text().splitlines()]
        self.assertEqual([s["event"] for s in seen], ["tab.created", "page.error"])
        self.assertEqual(seen[0]["env"], "tab.created")
        self.assertIsNone(seen[0]["token"])
        # The argument reached the program verbatim: no shell expanded it.
        self.assertEqual(seen[0]["argv"], ["$(touch x); y"])
        self.assertFalse((Path.cwd() / "x").exists())

    def test_exec_count_also_counts_the_event_still_running(self):
        # The second event arrives while the program runs for the first one;
        # --count 1 must not start the program a second time.
        self.browser({"events.subscribe": {}}, self.events())
        out = Path(self.dir) / "runs"
        hook = Path(self.dir) / "slow_hook.py"
        hook.write_text(
            "import sys, time\n"
            "sys.stdin.read()\n"
            "time.sleep(0.5)\n"
            f"with open({str(out)!r}, 'a') as f:\n"
            "    f.write('run\\n')\n")
        result = self.ahoi("events", "tab.created", "page.error", "--count", "1",
                           "--exec", sys.executable, str(hook))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(out.read_text().splitlines(), ["run"])

    # --- Skill ---------------------------------------------------------------

    def skill_env(self):
        home = Path(self.dir) / "home"
        return dict(self.env, CLAUDE_CONFIG_DIR=str(home / "claude"),
                    CODEX_HOME=str(home / "codex")), home

    def test_skill_install_update_and_status(self):
        env, home = self.skill_env()
        claude = home / "claude/skills/ahoi/SKILL.md"
        codex = home / "codex/skills/ahoi/SKILL.md"
        self.assertEqual(self.ahoi("skill", "update", env=env,
                                   connect=False).returncode, 2)
        result = self.ahoi("skill", "install", env=env, connect=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("claude: installed", result.stdout)
        self.assertIn("codex: installed", result.stdout)
        self.assertEqual(claude.read_bytes(), SKILL.read_bytes())
        self.assertEqual(codex.read_bytes(), SKILL.read_bytes())
        self.assertFalse(stat.S_IMODE(claude.stat().st_mode) & 0o022)
        result = self.ahoi("skill", "status", env=env, connect=False)
        self.assertIn("claude: current", result.stdout)
        # An outdated copy this command wrote is replaced by update.
        manifest = claude.parent / ".ahoi-skill.json"
        old = b"old skill\n"
        claude.write_bytes(old)
        data = json.loads(manifest.read_text())
        data["files"]["SKILL.md"] = hashlib.sha256(old).hexdigest()
        manifest.write_text(json.dumps(data))
        self.assertIn("claude: outdated",
                      self.ahoi("skill", "status", env=env,
                                connect=False).stdout)
        result = self.ahoi("skill", "update", "--target", "claude", env=env,
                           connect=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("claude: updated", result.stdout)
        self.assertEqual(claude.read_bytes(), SKILL.read_bytes())

    def test_skill_never_overwrites_foreign_or_edited_files(self):
        env, home = self.skill_env()
        foreign = home / "claude/skills/ahoi/SKILL.md"
        foreign.parent.mkdir(parents=True)
        foreign.write_text("someone else's skill\n")
        result = self.ahoi("skill", "install", "--target", "claude", env=env,
                           connect=False)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(foreign.read_text(), "someone else's skill\n")

        codex = home / "codex/skills/ahoi/SKILL.md"
        self.assertEqual(self.ahoi("skill", "install", "--target", "codex",
                                   env=env, connect=False).returncode, 0)
        codex.write_text("edited by the person\n")
        result = self.ahoi("skill", "update", "--target", "codex", env=env,
                           connect=False)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(codex.read_text(), "edited by the person\n")

        link_target = Path(self.dir) / "elsewhere"
        link_target.mkdir()
        custom = Path(self.dir) / "linked"
        custom.symlink_to(link_target)
        result = self.ahoi("skill", "install", "--dir", str(custom), env=env,
                           connect=False)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(list(link_target.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
