"""Contract of the roll gate scripts/profile-adoption-smoke.sh (issue #142).

The gate itself needs two real Ahoi builds; these tests cover what can be
checked without one: the isolation contract, the arguments, the embedded
driver's test page, the on-disk read, the quit rule and the
--remote-debugging-pipe plumbing against a fake browser.
"""

import json
import os
import pathlib
import sqlite3
import subprocess
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from unittest import mock


ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts/profile-adoption-smoke.sh"

FAKE_SECURITY = r'''#!/bin/bash
echo "$1" >> "$FAKE_SECURITY_LOG"
case "$1" in
  list-keychains) printf '    "%s"\n' "$FAKE_SEARCH_LIST" ;;
  default-keychain) printf '    "%s"\n' "$FAKE_DEFAULT" ;;
esac
exit 0
'''

FAKE_BROWSER = r'''#!/usr/bin/env python3
import json, os, sys
mode = os.environ.get("FAKE_MODE", "ok")
buf = b""
def send(message):
    os.write(4, json.dumps(message).encode() + b"\0")
while True:
    data = os.read(3, 65536)
    if not data:
        sys.exit(0)
    buf += data
    while b"\0" in buf:
        raw, buf = buf.split(b"\0", 1)
        message = json.loads(raw)
        if message["method"] == "Browser.getVersion":
            send({"id": message["id"], "result": {"product": "Chrome/0.0.0.0"}})
        elif mode == "safe-storage":
            sys.stderr.write("[1:1:ERROR:safe_storage_guard_mac.mm:81] Ahoi Safe "
                             "Storage key unreadable (-25300): quitting without "
                             "message, as requested\n")
            sys.exit(1)
        elif message["method"] == "Browser.close":
            send({"id": message["id"], "result": {}})
            sys.exit(0)
        else:
            send({"id": message["id"], "error": {"message": "unsupported"}})
'''


def load_driver():
    """Executes the embedded driver without its final sys.exit(main())."""
    script = SCRIPT.read_text(encoding="utf-8")
    body = script.split("<<'PY'", 1)[1].split("\n", 1)[1].split("\nPY\n", 1)[0]
    body = body.rstrip()
    tail = "sys.exit(main())"
    if not body.endswith(tail):
        raise AssertionError("the embedded driver must end with sys.exit(main())")
    namespace = {"__name__": "profile_adoption_driver"}
    exec(compile(body[: -len(tail)], "profile-adoption-driver", "exec"), namespace)
    return namespace


class ProfileAdoptionSmokeContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.script = SCRIPT.read_text(encoding="utf-8")
        cls.driver = load_driver()

    def run_script(self, *args):
        return subprocess.run([str(SCRIPT), *args], cwd=ROOT, check=False,
                              capture_output=True, text=True)

    def test_script_is_executable_and_valid_bash(self):
        self.assertTrue(os.access(SCRIPT, os.X_OK))
        subprocess.run(["bash", "-n", str(SCRIPT)], check=True)

    def test_arguments(self):
        self.assertEqual(self.run_script("--help").returncode, 0)
        missing = self.run_script()
        self.assertEqual(missing.returncode, 2)
        self.assertIn("--candidate is required", missing.stderr)
        bad_item = self.run_script("--candidate", "/nonexistent.app",
                                   "--candidate-test-item", "not valid!")
        self.assertEqual(bad_item.returncode, 2)
        self.assertIn("[A-Za-z0-9-]{1,32}", bad_item.stderr)
        self.assertEqual(self.run_script("--bogus").returncode, 2)

    @unittest.skipUnless(os.uname().sysname == "Darwin", "needs PlistBuddy")
    def test_missing_bundle_is_a_precondition_failure(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = self.run_script("--candidate", f"{temporary}/None.app",
                                     "--output", f"{temporary}/out")
        self.assertEqual(result.returncode, 2)
        self.assertIn("no app bundle", result.stderr)

    def test_isolation_contract(self):
        script = self.script
        # The standard data directory inside a throwaway home, never a
        # --user-data-dir and never a TCP debugging port.
        self.assertIn('HOME=str(home), CFFIXED_USER_HOME=str(home)', script)
        self.assertNotIn('"--user-data-dir', script)
        self.assertNotIn("--remote-debugging-port", script)
        self.assertIn('"--remote-debugging-pipe"', script)
        # Test keychain items only, in a keychain inside the throwaway home,
        # with the user's search list compared before and after.
        self.assertIn("--ahoi-safe-storage-test-item=", script)
        self.assertIn('"--ahoi-safe-storage-no-dialog"', script)
        self.assertIn('"create-keychain"', script)
        self.assertIn("userKeychainSearchListUnchanged", script)
        self.assertNotIn("default-keychain\", \"-s", script)
        self.assertNotIn("delete-generic-password", script)
        self.assertNotIn("find-generic-password", script)
        # The mock keychain only replaces a missing 0117 switch, and the run
        # then cannot pass.
        self.assertEqual(script.count('"--use-mock-keychain"'), 1)
        self.assertIn("übersprungen (Build ohne 0117)", script)
        # Only own processes: a new session per browser, the group killed only
        # when it is the child's own.
        self.assertIn("start_new_session=True", script)
        self.assertIn("signal.SIG_IGN", script)
        self.assertIn("(trap '' INT HUP; tee", script)
        self.assertIn("os.getpgid(self.proc.pid) != self.proc.pid", script)
        for forbidden in ("pkill", "killall", "rm -rf", "rm -f", "shutil.rmtree"):
            self.assertNotIn(forbidden, script)
        # The throwaway home is kept and named.
        self.assertIn("throwaway home kept", script)

    def test_documented_in_the_roll_policy_and_build_guide(self):
        for doc in ("docs/UPSTREAM.md", "docs/BUILDING.md"):
            self.assertIn("scripts/profile-adoption-smoke.sh",
                          (ROOT / doc).read_text(encoding="utf-8"), doc)

    def test_test_page_sets_and_reports_the_cookie(self):
        page = self.driver["Page"]
        page.token, page.seen, page.issued = "0123abcd", {}, False
        server = self.driver["http"].server.ThreadingHTTPServer(("127.0.0.1", 0), page)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        base = f"http://127.0.0.1:{server.server_address[1]}"
        try:
            with urllib.request.urlopen(f"{base}/seed") as response:
                cookie = response.headers["Set-Cookie"]
            self.assertIn(f"{self.driver['COOKIE']}=0123abcd", cookie)
            self.assertIn("Max-Age=", cookie)
            # Issued once: a restored /seed tab cannot hand the candidate a
            # fresh cookie in place of one it could not read.
            with urllib.request.urlopen(f"{base}/seed") as response:
                self.assertIsNone(response.headers["Set-Cookie"])
            request = urllib.request.Request(
                f"{base}/check?phase=adopt",
                headers={"Cookie": f"other=1; {self.driver['COOKIE']}=0123abcd"})
            urllib.request.urlopen(request).close()
            self.assertEqual(page.seen[("/check", "phase=adopt")], "0123abcd")
            with self.assertRaises(urllib.error.HTTPError):
                urllib.request.urlopen(f"{base}/elsewhere")
        finally:
            server.shutdown()
            server.server_close()

    def test_extension_is_a_content_script_on_the_test_page(self):
        with tempfile.TemporaryDirectory() as temporary:
            ext = self.driver["write_extension"](pathlib.Path(temporary))
            manifest = json.loads((ext / "manifest.json").read_text())
            mark = (ext / "mark.js").read_text()
        self.assertEqual(manifest["manifest_version"], 3)
        self.assertEqual(manifest["content_scripts"][0]["matches"], ["http://127.0.0.1/*"])
        self.assertIn(self.driver["MARK"], mark)

    def test_on_disk_reads_rows_and_the_extension_entry(self):
        # Shaped like a real macOS profile (Cookies next to Preferences),
        # synthetic values only.
        with tempfile.TemporaryDirectory() as temporary:
            profile = pathlib.Path(temporary) / "Application Support/AhoiBrowser/Default"
            profile.mkdir(parents=True)
            with sqlite3.connect(profile / "Cookies") as db:
                db.execute("create table cookies (host_key text, name text)")
                db.executemany("insert into cookies values (?, ?)", [
                    ("127.0.0.1", self.driver["COOKIE"]), ("example.test", "other")])
            with sqlite3.connect(profile / "Login Data") as db:
                db.execute("create table logins (origin_url text, username_value text)")
                db.execute("insert into logins values (?, ?)",
                           ("http://127.0.0.1/login", self.driver["USER"]))
            (profile / "Secure Preferences").write_text(json.dumps({"extensions": {
                "settings": {"abc": {"location": 4, "creation_flags": 38}}}}))
            disk = self.driver["on_disk"](profile, "abc")
        self.assertEqual(disk, {"extensionLocation": 4, "extensionCreationFlags": 38,
                                "cookies": 1, "logins": 1})

    def check_quit(self, status, exit_type):
        gate = self.driver["Gate"]

        class FakeBrowser:
            label = "candidate"

            def quit(self):
                return status

        with tempfile.TemporaryDirectory() as temporary:
            (pathlib.Path(temporary) / "Preferences").write_text(
                json.dumps({"profile": {"exit_type": exit_type}}))
            checks, result = {"profilePath": temporary}, {"warnings": []}
            try:
                self.driver["check_quit"](FakeBrowser(), checks, result)
            except gate as error:
                return error, result
            return None, result

    def test_quit_rule(self):
        error, result = self.check_quit(0, "Normal")
        self.assertIsNone(error)
        self.assertEqual(result["warnings"], [])
        error, result = self.check_quit(2, "Normal")
        self.assertIsNone(error)
        self.assertIn("quit status 2", result["warnings"][0])
        error, _ = self.check_quit(0, "Crashed")
        self.assertIsNotNone(error)
        self.assertEqual(error.code, 1)

    def test_keychain_paths(self):
        listing = '    "/tmp/h/Library/Keychains/login.keychain-db"\n    "/b"\n'
        self.assertEqual(self.driver["keychain_paths"](listing),
                         ["/b", "/tmp/h/Library/Keychains/login.keychain-db"])

    def test_a_changed_user_search_list_overrides_every_result(self):
        verdict = self.driver["verdict"]
        self.assertEqual(verdict(0, "all four adopted", True), (0, "all four adopted"))
        for code in (0, 1, 3):
            changed, reason = verdict(code, "x", False)
            self.assertEqual(changed, 2)
            self.assertIn("search list changed", reason)
            uncompared, reason = verdict(code, "x", None)
            self.assertEqual(uncompared, 2)
            self.assertIn("could not be compared", reason)

    @unittest.skipUnless(os.uname().sysname == "Darwin", "needs CoreFoundation")
    def test_isolation_checks_the_search_list_before_creating(self):
        gate = self.driver["Gate"]
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary).resolve()
            fake = root / "security"
            fake.write_text(FAKE_SECURITY)
            fake.chmod(0o755)
            log = root / "calls.log"
            keychain = root / "home/Library/Keychains/login.keychain-db"
            self.driver["SECURITY"] = str(fake)
            try:
                # The search list of the throwaway home names a user keychain:
                # refused before create-keychain could add to it.
                home = root / "home"
                home.mkdir()
                with mock.patch.dict(os.environ, FAKE_SECURITY_LOG=str(log),
                                     FAKE_SEARCH_LIST="/Users/x/Library/Keychains/login.keychain-db",
                                     FAKE_DEFAULT=str(keychain)):
                    with self.assertRaises(gate) as raised:
                        self.driver["isolate"](home)
                self.assertEqual(raised.exception.code, 2)
                self.assertNotIn("create-keychain", log.read_text())
                # Inside the throwaway home: created, then checked again.
                log.unlink()
                with mock.patch.dict(os.environ, FAKE_SECURITY_LOG=str(log),
                                     FAKE_SEARCH_LIST=str(keychain), FAKE_DEFAULT=str(keychain)):
                    env, created = self.driver["isolate"](home)
                calls = log.read_text().split()
                self.assertEqual(created, str(keychain))
                self.assertEqual(env["CFFIXED_USER_HOME"], str(home))
                self.assertLess(calls.index("list-keychains"), calls.index("create-keychain"))
                self.assertIn("default-keychain", calls[calls.index("create-keychain"):])
            finally:
                self.driver["SECURITY"] = "/usr/bin/security"

    def start_fake(self, temporary, mode, label="candidate"):
        fake = pathlib.Path(temporary) / "FakeBrowser"
        fake.write_text(FAKE_BROWSER)
        fake.chmod(0o755)
        env = dict(os.environ, FAKE_MODE=mode)
        return self.driver["Browser"](label, str(fake), [], env,
                                      f"{temporary}/{label}.log")

    def test_pipe_reaches_the_browser_on_fds_3_and_4(self):
        with tempfile.TemporaryDirectory() as temporary:
            browser = self.start_fake(temporary, "ok")
            try:
                version = browser.call("Browser.getVersion", timeout=20)
                self.assertEqual(version["product"], "Chrome/0.0.0.0")
                self.assertEqual(browser.quit(timeout=20), 0)
            finally:
                browser.stop_if_running()
        moved = self.driver["Browser"].high_fd(os.dup(0))
        os.close(moved)
        self.assertGreaterEqual(moved, 10)

    def test_stop_ends_only_the_started_group(self):
        with tempfile.TemporaryDirectory() as temporary:
            browser = self.start_fake(temporary, "ok")
            browser.call("Browser.getVersion", timeout=20)
            self.assertEqual(os.getpgid(browser.proc.pid), browser.proc.pid)
            self.assertNotEqual(os.getpgid(0), browser.proc.pid)
            browser.stop_if_running()
            self.assertTrue(browser.exited())
            browser.stop_if_running()  # a second call is a no-op

    def test_safe_storage_exit_reads_as_unreadable_cookies(self):
        with tempfile.TemporaryDirectory() as temporary:
            browser = self.start_fake(temporary, "safe-storage")
            try:
                browser.call("Browser.getVersion", timeout=20)
                with self.assertRaises(self.driver["Gate"]) as raised:
                    browser.call("Runtime.evaluate", timeout=20)
            finally:
                browser.stop_if_running()
        self.assertEqual(raised.exception.code, 1)
        self.assertTrue(raised.exception.reason.startswith("Cookies nicht lesbar"))
        self.assertIn("status 1", raised.exception.reason)

    def test_the_predecessor_ending_is_not_called_unreadable_cookies(self):
        with tempfile.TemporaryDirectory() as temporary:
            browser = self.start_fake(temporary, "safe-storage", label="predecessor")
            try:
                browser.call("Browser.getVersion", timeout=20)
                with self.assertRaises(self.driver["Gate"]) as raised:
                    browser.call("Runtime.evaluate", timeout=20)
            finally:
                browser.stop_if_running()
        self.assertTrue(raised.exception.reason.startswith("predecessor ended"))
        self.assertIn("Safe Storage key", raised.exception.reason)


if __name__ == "__main__":
    unittest.main()
