"""The extension journey must prove a real CRX download and never trust text.

A NetLog stores no "http_response_code":200 field and no ERR_BLOCKED_BY_CLIENT
string; the status is the status line of the response headers and a block is the
numeric net_error -20 of the request. These tests run the journey's NetLog
reader against small fixtures: downloaded, blocked, and without a status.
"""

import json
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
E2E = ROOT / "tools/desktop_e2e"
NETLOG = E2E / "netlog.mjs"
TEST_PROFILE = E2E / "test_profile.mjs"
JOURNEY = E2E / "extension_download_journey.mjs"
FIXTURES = ROOT / "fixtures/netlog"
NODE = shutil.which("node")


def module_url(path: pathlib.Path) -> str:
    return path.resolve().as_uri()


@unittest.skipUnless(NODE, "needs node")
class NetlogSummaryTest(unittest.TestCase):
    def summary(self, fixture: str) -> dict:
        script = (
            f"import {{summarizeCrxDownload, loadNetlogFile}} from "
            f"'{module_url(NETLOG)}';"
            "console.log(JSON.stringify("
            "summarizeCrxDownload(loadNetlogFile(process.env.FIXTURE))));"
        )
        result = subprocess.run(
            [NODE, "--input-type=module", "-e", script],
            check=True,
            capture_output=True,
            text=True,
            env={**os.environ, "FIXTURE": str(FIXTURES / fixture)},
        )
        return json.loads(result.stdout)

    def test_200_on_the_crx_host_is_a_download(self):
        summary = self.summary("crx-download-200.json")
        self.assertEqual(summary["downloaded"], 1)
        self.assertEqual(summary["blocked"], 0)
        self.assertEqual(summary["status"], "PASS")

    def test_redirect_target_comes_from_location(self):
        # Chromium logs the redirect target in params.location; the final
        # response decides the status (302 of the update hop is not the download).
        summary = self.summary("crx-download-200.json")
        request = summary["requests"][0]
        self.assertEqual(request["status"], 200)
        self.assertEqual(request["urls"][0],
                         "https://clients2.google.com/service/update2/crx"
                         "?x=id%3Dabc%26installedby%3Dexternal")
        self.assertEqual(request["urls"][-1],
                         "https://clients2.googleusercontent.com/crx/blobs/AbC/extension.crx")

    def test_blocked_request_is_not_a_download(self):
        summary = self.summary("crx-download-blocked.json")
        self.assertEqual(summary["downloaded"], 0)
        self.assertEqual(summary["blocked"], 1)
        self.assertEqual(summary["status"], "FAIL")
        self.assertEqual(summary["requests"][0]["status"], 302)

    def test_missing_status_is_not_a_download(self):
        summary = self.summary("crx-download-no-status.json")
        self.assertEqual(summary["downloaded"], 0)
        self.assertEqual(summary["blocked"], 0)
        self.assertEqual(summary["status"], "FAIL")

    def test_pass_rule_agrees_with_the_status(self):
        # crxDownloadProven is what the journey asks; a regression in the status
        # computation must show up here, not only in downloaded/blocked counts.
        script = (
            f"import {{summarizeCrxDownload, loadNetlogFile, crxDownloadProven}} "
            f"from '{module_url(NETLOG)}';"
            "const s = summarizeCrxDownload(loadNetlogFile(process.env.FIXTURE));"
            "console.log(JSON.stringify({status: s.status, proven: crxDownloadProven(s)}));"
        )
        for fixture, expected in (("crx-download-200.json", True),
                                  ("crx-download-blocked.json", False),
                                  ("crx-download-no-status.json", False)):
            with self.subTest(fixture=fixture):
                result = subprocess.run(
                    [NODE, "--input-type=module", "-e", script],
                    check=True, capture_output=True, text=True,
                    env={**os.environ, "FIXTURE": str(FIXTURES / fixture)},
                )
                payload = json.loads(result.stdout)
                self.assertEqual(payload["status"] == "PASS", expected)
                self.assertEqual(payload["proven"], expected)

    def test_journey_only_passes_on_a_proven_download(self):
        text = JOURNEY.read_text(encoding="utf-8")
        self.assertIn("crxDownloadProven", text)
        self.assertIn("summarizeCrxDownload", text)
        # The old string search could never match a NetLog.
        self.assertNotIn('"http_response_code"', text)
        self.assertNotIn("ERR_BLOCKED_BY_CLIENT/g", text)

    def test_journey_uses_the_external_extension_route(self):
        text = JOURNEY.read_text(encoding="utf-8")
        self.assertIn("External Extensions", text)
        self.assertIn("external_update_url", text)
        self.assertIn(
            "https://clients2.google.com/service/update2/crx", text)
        # The native-dialog claim from review round five was wrong on macOS.
        self.assertNotIn("needs-native-confirmation", text)
        self.assertNotIn("needs root", text)


@unittest.skipUnless(NODE, "needs node")
class TestProfileGuardTest(unittest.TestCase):
    def run_node(self, body: str) -> subprocess.CompletedProcess:
        script = (
            f"import {{createTestProfile, cleanupTestProfile}} from "
            f"'{module_url(TEST_PROFILE)}';"
            f"import fs from 'node:fs';"
            f"{body}"
        )
        return subprocess.run(
            [NODE, "--input-type=module", "-e", script],
            capture_output=True,
            text=True,
        )

    def test_create_and_cleanup_stay_inside_the_temp_directory(self):
        result = self.run_node(
            "const profile = createTestProfile('ahoi-guard-test');"
            "console.log(JSON.stringify({profile, exists: fs.existsSync(profile)}));"
            "cleanupTestProfile(profile);"
            "console.log(JSON.stringify({after: fs.existsSync(profile)}));"
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = [json.loads(line) for line in result.stdout.splitlines()]
        self.assertTrue(lines[0]["exists"])
        self.assertRegex(
            pathlib.Path(lines[0]["profile"]).name,
            r"^ahoi-[a-z-]+-[A-Za-z0-9]{6}$",
        )
        self.assertFalse(lines[1]["after"])

    def test_cleanup_refuses_a_symbolic_link_profile(self):
        # The link sits directly in the temp directory with a valid name, so the
        # symlink branch is what has to refuse it.
        target = pathlib.Path(tempfile.mkdtemp(dir=tempfile.gettempdir(),
                                               prefix="ahoi-target-"))
        (target / "marker.txt").write_text("keep", encoding="utf-8")
        link = pathlib.Path(tempfile.gettempdir()) / "ahoi-link-abC123"
        link.symlink_to(target, target_is_directory=True)
        try:
            result = self.run_node(f"cleanupTestProfile({json.dumps(str(link))});")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("symbolic link", result.stderr)
            self.assertTrue((target / "marker.txt").is_file())
            self.assertTrue(link.is_symlink())
        finally:
            link.unlink(missing_ok=True)
            shutil.rmtree(target, ignore_errors=True)

    def test_cleanup_refuses_the_temp_directory_itself(self):
        temporary = tempfile.gettempdir()
        result = self.run_node(f"cleanupTestProfile({json.dumps(temporary)});")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("refusing to touch", result.stderr)
        self.assertTrue(pathlib.Path(temporary).is_dir())

    def test_cleanup_refuses_a_path_outside_the_temp_directory(self):
        outside = pathlib.Path(tempfile.mkdtemp()) / "ahoi-outside-AbC123"
        outside.mkdir()
        try:
            result = self.run_node(
                f"cleanupTestProfile({json.dumps(str(outside))});"
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("refusing to touch", result.stderr)
            self.assertTrue(outside.is_dir())
        finally:
            shutil.rmtree(outside.parent, ignore_errors=True)

    def test_cleanup_refuses_a_foreign_name(self):
        result = self.run_node(
            "cleanupTestProfile('/tmp/not-a-journey-profile');"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("refusing to touch", result.stderr)

    def test_helper_and_journeys_are_wired(self):
        helper = TEST_PROFILE.read_text(encoding="utf-8")
        self.assertIn("escapeRegExp", helper)
        self.assertIn("ahoi-[a-z-]+-[A-Za-z0-9]{6}", helper)
        for name in (
            "browser_request_policy_journey.mjs",
            "keep_list_redirect_journey.mjs",
            "extension_download_journey.mjs",
        ):
            with self.subTest(journey=name):
                journey = (E2E / name).read_text(encoding="utf-8")
                self.assertIn("createTestProfile(", journey)
                self.assertNotIn("mkdtempSync", journey)
                self.assertIn("cleanupTestProfile(profile)", journey)


if __name__ == "__main__":
    unittest.main()
