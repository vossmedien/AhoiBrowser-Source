"""Artificial-tree proof for `chromium_roll.py advance` (issue #116), no Chromium."""

import argparse
import difflib
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ROLL = ROOT / "tools/chromium_roll.py"
PIN = json.loads((ROOT / "config/chromium.json").read_text(encoding="utf-8"))
sys.path.insert(0, str(ROOT / "tools"))

import chromium_roll_advance as advance  # noqa: E402
from chromium_roll_git import RollError  # noqa: E402


def run(*args, cwd=ROOT, env=None):
    return subprocess.run(args, cwd=cwd, env=env, check=False, capture_output=True, text=True)


def commit(checkout, message):
    run("git", "add", "-A", cwd=checkout)
    result = run("git", "commit", "-q", "-m", message, cwd=checkout)
    assert result.returncode == 0, result.stderr
    return run("git", "rev-parse", "HEAD", cwd=checkout).stdout.strip()


def lines(count, replace=None):
    return "".join(f"{(replace or {}).get(i, f'line{i}')}\n" for i in range(1, count + 1))


def patch(name, count, new):
    old = lines(count).splitlines(keepends=True)
    changed = lines(count, {5: new}).splitlines(keepends=True)
    body = "".join(difflib.unified_diff(old, changed, f"a/{name}", f"b/{name}", n=3))
    return f"diff --git a/{name} b/{name}\n{body}"


class AdvanceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = pathlib.Path(self.temporary.name).resolve()
        self.repository = root / "repository"
        self.work = root / "work"
        self.checkout = self.work / "chromium/src"
        self.checkout.mkdir(parents=True)
        for relative in ("config", "overlay/chromium/src", "patches/chromium", "scripts"):
            (self.repository / relative).mkdir(parents=True)
        run("git", "init", "-q", cwd=self.checkout)
        run("git", "config", "user.name", "Ahoi Test", cwd=self.checkout)
        run("git", "config", "user.email", "test@example.invalid", cwd=self.checkout)
        files = {
            "keep.txt": lines(10),  # never changes upstream
            "far.txt": lines(30),  # changes far from the patch hunk
            "shift.txt": lines(10),  # gains lines above the hunk
            "clash.txt": lines(10),  # patched line changes upstream
            "gone.txt": lines(10),  # removed upstream
            "done.txt": lines(10),  # target already carries the patched text
            "chrome/build/mac-arm.pgo.txt": "profile-1\n",
        }
        for name, content in files.items():
            path = self.checkout / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
        self.base = commit(self.checkout, "base")
        self.keep_mtime = (self.checkout / "keep.txt").stat().st_mtime_ns
        (self.checkout / "far.txt").write_text(lines(30, {28: "changed28"}), encoding="utf-8")
        (self.checkout / "shift.txt").write_text("new0\nnew1\n" + lines(10), encoding="utf-8")
        (self.checkout / "clash.txt").write_text(lines(10, {5: "theirs"}), encoding="utf-8")
        (self.checkout / "gone.txt").unlink()
        (self.checkout / "done.txt").write_text(lines(10, {5: "patched"}), encoding="utf-8")
        (self.checkout / "chrome/build/mac-arm.pgo.txt").write_text("profile-2\n", encoding="utf-8")
        self.target = commit(self.checkout, "target")
        run("git", "checkout", "-q", "--detach", self.base, cwd=self.checkout)
        version = "160.0.8195.40"
        self.write_config("chromium.json", {**PIN, "commit": self.base})
        self.write_config(
            "upstream-roll-candidate.json",
            {**PIN, "version": version, "tag": f"refs/tags/{version}", "commit": self.target},
        )
        (self.repository / "config/patch-upstream-anchors.json").write_text("{}\n", encoding="utf-8")
        self.config_before = (self.repository / "config/chromium.json").read_bytes()
        self.patches = {
            "keep.patch": patch("keep.txt", 10, "ahoi2"),
            "far.patch": patch("far.txt", 30, "ahoi2"),
            "shift.patch": patch("shift.txt", 10, "ahoi2"),
            "clash.patch": patch("clash.txt", 10, "ahoi2"),
            "gone.patch": patch("gone.txt", 10, "ahoi2"),
            "done.patch": patch("done.txt", 10, "patched"),
        }
        for name, text in self.patches.items():
            (self.repository / "patches/chromium" / name).write_text(text, encoding="utf-8")
        (self.repository / "overlay/chromium/src/ahoi.txt").write_text("overlay\n", encoding="utf-8")

    def write_config(self, name, payload):
        (self.repository / "config" / name).write_text(
            json.dumps(payload, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )

    def series(self, *names):
        (self.repository / "patches/chromium/series").write_text("".join(f"{n}\n" for n in names), encoding="utf-8")

    def args(self, **extra):
        values = dict(repository=self.repository, checkout=self.checkout, target=self.target, dry_run=False)
        return argparse.Namespace(**{**values, **extra})

    def snapshot(self):
        return run("git", "status", "--porcelain", cwd=self.checkout).stdout, run("git", "rev-parse", "HEAD", cwd=self.checkout).stdout

    def test_dry_run_reports_every_disposition_and_changes_nothing(self):
        self.series(*self.patches)
        before = self.snapshot()
        result = run(sys.executable, str(ROLL), "advance", "--dry-run", "--repository", str(self.repository),
                     "--checkout", str(self.checkout), "--target", self.target)
        self.assertEqual(result.returncode, 2, result.stderr)  # conflict/missing/upstream need review
        report = json.loads(result.stdout)
        got = {item["path"]: item["disposition"] for item in report["patches"]}
        self.assertEqual(got, {
            "keep.patch": "unchanged", "far.patch": "applies", "shift.patch": "rebased",
            "clash.patch": "conflict", "gone.patch": "missing", "done.patch": "upstream",
        })
        self.assertTrue(report["pgoProfile"]["changed"])
        self.assertIn("patches", report["durationsSeconds"])
        self.assertFalse(report["ready"])
        self.assertEqual((self.repository / "config/chromium.json").read_bytes(), self.config_before)
        self.assertEqual(self.snapshot(), before)

    def test_execute_replaces_only_changed_files_and_pins_after_success(self):
        self.series("keep.patch", "far.patch", "shift.patch")
        calls = []

        def runner(argv, env, cwd):
            step = pathlib.Path(argv[0]).name if argv[0] != sys.executable else "anchors"
            calls.append(step)
            self.assertEqual(env["AHOI_WORK_ROOT"], str(self.work))
            if step == "fetch-chromium.sh":
                self.assertTrue(advance.marker_path(self.checkout, os.environ).exists())
                self.assertEqual(run("git", "checkout", "-q", "--detach", self.target, cwd=self.checkout).returncode, 0)
            return 0

        report, code = advance.execute(self.args(), runner)
        self.assertEqual(code, 0, report)
        self.assertEqual(calls, ["restore-overlay.sh", "fetch-chromium.sh", "anchors", "apply-overlay.sh"])
        self.assertEqual(json.loads((self.repository / "config/chromium.json").read_text())["commit"], self.target)
        self.assertFalse(advance.marker_path(self.checkout, os.environ).exists())
        self.assertEqual((self.checkout / "keep.txt").stat().st_mtime_ns, self.keep_mtime)
        for step in ("restore-overlay", "pin", "fetch", "anchors", "apply-overlay"):
            self.assertIn(step, report["durationsSeconds"])

    def test_failed_step_keeps_config_and_leaves_a_marker_that_blocks_everything(self):
        self.series("keep.patch")

        def runner(argv, env, cwd):
            return 1 if pathlib.Path(argv[0]).name == "fetch-chromium.sh" else 0

        report, code = advance.execute(self.args(), runner)
        self.assertEqual((code, report["failedStep"]), (1, "fetch"))
        self.assertEqual((self.repository / "config/chromium.json").read_bytes(), self.config_before)
        with self.assertRaises(RollError):
            advance.require_no_marker(self.checkout)
        for command in ("preflight", "hydrate", "advance"):
            result = run(sys.executable, str(ROLL), command, "--repository", str(self.repository),
                         "--checkout", str(self.checkout), "--target", self.target)
            self.assertEqual(result.returncode, 1, command)
            self.assertIn("did not finish", result.stderr)
        guard = run(sys.executable, str(ROOT / "tools/chromium_roll_advance.py"), "guard",
                    "--checkout", str(self.checkout))
        self.assertEqual(guard.returncode, 1)
        # Cleared only after the overlay state verifies against the pin.
        with self.assertRaises(RollError):
            advance.clear_marker(self.args(), lambda *a: 1)
        self.assertTrue(advance.marker_path(self.checkout, os.environ).exists())
        advance.clear_marker(self.args(), lambda *a: 0)
        advance.require_no_marker(self.checkout)

    def test_blocked_plan_never_mutates_and_cross_milestone_is_refused(self):
        self.series("clash.patch")
        before = self.snapshot()
        report, code = advance.execute(self.args(), lambda *a: self.fail("no step may run"))
        self.assertEqual((code, report["ready"]), (2, False))
        self.assertEqual(self.snapshot(), before)
        self.assertFalse(advance.marker_path(self.checkout, os.environ).exists())
        candidate = json.loads((self.repository / "config/upstream-roll-candidate.json").read_text())
        self.write_config("upstream-roll-candidate.json", {**candidate, "milestone": 161, "version": "161.0.8195.40",
                                                           "tag": "refs/tags/161.0.8195.40"})
        with self.assertRaises(RollError):
            advance.plan(self.args(dry_run=True))


if __name__ == "__main__":
    unittest.main()
