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
        prefix, patch_number = PIN["version"].rsplit(".", 1)
        version = f"{prefix}.{int(patch_number) + 1}"
        self.next_major = PIN["milestone"] + 1
        self.next_version = f"{self.next_major}.0.9000.1"
        self.write_config("dependency-build-workarounds.json", {
            "schemaVersion": 3, "chromiumRustDepfileSpacePaths": {"targetPath": "keep.txt"},
        })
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
        values = dict(
            repository=self.repository,
            checkout=self.checkout,
            target=self.target,
            dry_run=False,
            compatible_dev_xcode=False,
        )
        return argparse.Namespace(**{**values, **extra})

    def snapshot(self):
        return run("git", "status", "--porcelain", cwd=self.checkout).stdout, run("git", "rev-parse", "HEAD", cwd=self.checkout).stdout

    def test_dry_run_reports_every_disposition_and_changes_nothing(self):
        self.series(*self.patches)
        before = self.snapshot()
        output = pathlib.Path(self.temporary.name) / "advance-report.json"
        result = run(
            sys.executable, str(ROLL), "advance", "--dry-run",
            "--repository", str(self.repository),
            "--checkout", str(self.checkout),
            "--target", self.target,
            "--output", str(output),
        )
        self.assertEqual(result.returncode, 2, result.stderr)  # conflict/missing/upstream need review
        report = json.loads(output.read_text(encoding="utf-8"))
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

    def test_execute_replaces_only_changed_files_runs_hooks_and_pins_after_success(self):
        self.series("keep.patch", "far.patch", "shift.patch")
        calls = []

        def runner(argv, env, cwd):
            step = pathlib.Path(argv[0]).name if argv[0] != sys.executable else "anchors"
            calls.append((step, list(argv[1:])))
            self.assertEqual(env["AHOI_WORK_ROOT"], str(self.work))
            if step == "fetch-chromium.sh":
                self.assertTrue(advance.marker_path(self.checkout, os.environ).exists())
                self.assertEqual(run("git", "checkout", "-q", "--detach", self.target, cwd=self.checkout).returncode, 0)
            return 0

        report, code = advance.execute(self.args(compatible_dev_xcode=True), runner)
        self.assertEqual(code, 0, report)
        self.assertEqual(
            [name for name, _ in calls],
            ["restore-overlay.sh", "fetch-chromium.sh", "run-chromium-hooks.sh", "anchors", "apply-overlay.sh"],
        )
        args_by_step = dict(calls)
        self.assertIn("--compatible-dev-xcode", args_by_step["run-chromium-hooks.sh"])
        self.assertIn("--compatible-dev-xcode", args_by_step["apply-overlay.sh"])
        self.assertEqual(json.loads((self.repository / "config/chromium.json").read_text())["commit"], self.target)
        self.assertFalse(advance.marker_path(self.checkout, os.environ).exists())
        self.assertEqual((self.checkout / "keep.txt").stat().st_mtime_ns, self.keep_mtime)
        for step in ("restore-overlay", "pin", "fetch", "run-hooks", "anchors", "apply-overlay"):
            self.assertIn(step, report["durationsSeconds"])

    def test_failed_step_keeps_config_and_leaves_a_marker_that_blocks_everything(self):
        self.series("keep.patch")

        def runner(argv, env, cwd):
            return 1 if pathlib.Path(argv[0]).name == "run-chromium-hooks.sh" else 0

        report, code = advance.execute(self.args(), runner)
        self.assertEqual((code, report["failedStep"]), (1, "run-hooks"))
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
        # Real shell scripts must also refuse the marked tree via AHOI_WORK_ROOT.
        shell_env = {**os.environ, "AHOI_WORK_ROOT": str(self.work)}
        for script_name in (
            "restore-overlay.sh",
            "fetch-chromium.sh",
            "run-chromium-hooks.sh",
            "verify-upstream.sh",
            "apply-overlay.sh",
        ):
            res = run("/bin/bash", str(ROOT / "scripts" / script_name), cwd=ROOT, env=shell_env)
            self.assertNotEqual(res.returncode, 0, script_name)
            self.assertIn("did not finish", res.stderr + res.stdout, script_name)
        for guarded in ("build-ahoi.sh", "build-upstream.sh", "build-chromium-with-dependency-workarounds.sh"):
            text = (ROOT / "scripts" / guarded).read_text(encoding="utf-8")
            self.assertIn("ahoi_require_no_advance_marker", text, guarded)
        # Cleared only after the overlay state verifies against the pin.
        with self.assertRaises(RollError):
            advance.clear_marker(self.args(), lambda *a: 1)
        self.assertTrue(advance.marker_path(self.checkout, os.environ).exists())
        advance.clear_marker(self.args(), lambda *a: 0)
        advance.require_no_marker(self.checkout)

    def test_blocked_plan_never_mutates_and_invalid_targets_are_refused(self):
        self.series("clash.patch")
        before = self.snapshot()
        report, code = advance.execute(self.args(), lambda *a: self.fail("no step may run"))
        self.assertEqual((code, report["ready"]), (2, False))
        self.assertEqual(self.snapshot(), before)
        self.assertFalse(advance.marker_path(self.checkout, os.environ).exists())
        # Same commit is refused.
        self.write_config("upstream-roll-candidate.json", {**PIN, "commit": self.base})
        with self.assertRaises(RollError):
            advance.plan(self.args(target=self.base, dry_run=True))
        # Older or equal version within same milestone is refused.
        self.write_config("upstream-roll-candidate.json", {**PIN, "commit": self.target})
        with self.assertRaisesRegex(RollError, "must be newer"):
            advance.plan(self.args(dry_run=True))
        # Pass manifest validation so the milestone guard itself is exercised.
        self.write_config("upstream-roll-candidate.json", {
            **PIN, "commit": self.target, "milestone": self.next_major,
            "version": self.next_version, "branchHead": 9000,
            "tag": f"refs/tags/{self.next_version}",
        })
        with self.assertRaisesRegex(RollError, "stays within one milestone"):
            advance.plan(self.args(dry_run=True))

    def test_missing_or_invalid_workaround_config_stops_before_mutation(self):
        self.series("keep.patch")
        name = "dependency-build-workarounds.json"
        (self.repository / "config" / name).unlink()
        for config in (None, {}, {"schemaVersion": 3, "chromiumRustDepfileSpacePaths": {"targetPath": "../x"}}):
            with self.subTest(config=config):
                if config is not None:
                    self.write_config(name, config)
                with self.assertRaisesRegex(RollError, "dependency-build-workarounds"):
                    advance.execute(self.args(), lambda *a: self.fail("unexpected mutation"))
                self.assertEqual((self.repository / "config/chromium.json").read_bytes(), self.config_before)

    def test_changed_dependency_workaround_target_blocks_advance(self):
        self.series("keep.patch")
        self.write_config(
            "dependency-build-workarounds.json",
            {"schemaVersion": 3, "chromiumRustDepfileSpacePaths": {"targetPath": "far.txt"}},
        )
        report, code = advance.execute(self.args(dry_run=True), lambda *a: self.fail("dry-run"))
        self.assertEqual(code, 2)
        self.assertFalse(report["ready"])
        self.assertTrue(report["dependencyWorkarounds"]["chromiumTargetChanged"])
        self.assertEqual((self.repository / "config/chromium.json").read_bytes(), self.config_before)

    def test_cli_clear_marker_verifies_real_overlay_state(self):
        self.series("keep.patch")
        (self.repository / "tools").symlink_to(ROOT / "tools")
        anchors = run(
            sys.executable, str(ROOT / "tools/patch_anchors.py"), "generate",
            "--repository", str(self.repository), "--checkout", str(self.checkout), "--revision", self.base,
        )
        self.assertEqual(anchors.returncode, 0, anchors.stderr)
        marker = advance.marker_path(self.checkout, os.environ)
        marker.write_text(json.dumps({"token": "deadbeef"}) + "\n", encoding="utf-8")
        # Without overlay state, --clear-marker must keep the marker.
        denied = run(
            sys.executable, str(ROLL), "advance", "--clear-marker",
            "--repository", str(self.repository), "--checkout", str(self.checkout),
        )
        self.assertEqual(denied.returncode, 1)
        self.assertTrue(marker.exists())
        # Apply overlay against the pinned commit, then --clear-marker succeeds via real overlay_state.py verify.
        state_file = self.work / f"state/overlay-{self.base}.json"
        state_file.parent.mkdir(parents=True, exist_ok=True)
        applied = run(
            sys.executable, str(ROOT / "tools/overlay_state.py"), "apply",
            "--repository", str(self.repository), "--checkout", str(self.checkout),
            "--state", str(state_file), "--expected-commit", self.base,
        )
        self.assertEqual(applied.returncode, 0, applied.stderr)
        cleared = run(
            sys.executable, str(ROLL), "advance", "--clear-marker",
            "--repository", str(self.repository), "--checkout", str(self.checkout),
        )
        self.assertEqual(cleared.returncode, 0, cleared.stderr)
        self.assertFalse(marker.exists())
        self.assertTrue(json.loads(cleared.stdout)["markerCleared"])

    def test_second_tree_preflight_leaves_primary_tree_and_out_untouched(self):
        self.series("keep.patch", "far.patch")
        anchors = run(
            sys.executable, str(ROOT / "tools/patch_anchors.py"), "generate",
            "--repository", str(self.repository), "--checkout", str(self.checkout), "--revision", self.base,
        )
        self.assertEqual(anchors.returncode, 0, anchors.stderr)
        # Create a built primary tree under repository/.work/chromium/src + out/AhoiDev.
        primary = self.repository / ".work/chromium/src"
        primary_out = primary / "out/AhoiDev"
        cloned = run("git", "clone", "-q", str(self.checkout), str(primary))
        self.assertEqual(cloned.returncode, 0, cloned.stderr)
        self.assertEqual(run("git", "rev-parse", "HEAD", cwd=primary).stdout.strip(), self.base)
        primary_out.mkdir(parents=True)
        sentinel = primary_out / "build.ninja"
        sentinel.write_text("built-primary-tree\n", encoding="utf-8")
        primary_before = (
            run("git", "rev-parse", "HEAD", cwd=primary).stdout,
            run("git", "status", "--porcelain", cwd=primary).stdout,
            sentinel.stat().st_mtime_ns,
            sentinel.read_text(encoding="utf-8"),
        )
        # Prepare a separate second tree with a next-milestone candidate commit.
        second = pathlib.Path(self.temporary.name).resolve() / "second-tree/chromium/src"
        second.parent.mkdir(parents=True)
        run("git", "clone", "-q", str(self.checkout), str(second))
        run("git", "config", "user.name", "Ahoi Test", cwd=second)
        run("git", "config", "user.email", "test@example.invalid", cwd=second)
        (second / "far.txt").write_text(lines(30, {28: "next-milestone"}), encoding="utf-8")
        next_commit = commit(second, "next-milestone")
        run("git", "checkout", "-q", "--detach", self.base, cwd=second)
        self.write_config(
            "upstream-roll-candidate.json",
            {
                **PIN,
                "milestone": self.next_major,
                "version": self.next_version,
                "tag": f"refs/tags/{self.next_version}",
                "branchHead": 9000,
                "commit": next_commit,
            },
        )
        preflight_out = pathlib.Path(self.temporary.name) / "second-tree-preflight.json"
        res = run(
            sys.executable, str(ROLL), "preflight",
            "--repository", str(self.repository),
            "--checkout", str(second),
            "--target", next_commit,
            "--output", str(preflight_out),
        )
        self.assertEqual(res.returncode, 2, res.stderr)  # far.txt changed in next milestone -> anchor drift reported
        report = json.loads(preflight_out.read_text(encoding="utf-8"))
        self.assertEqual(report["command"], "preflight")
        self.assertEqual(report["target"]["commit"], next_commit)
        self.assertEqual(
            (
                run("git", "rev-parse", "HEAD", cwd=primary).stdout,
                run("git", "status", "--porcelain", cwd=primary).stdout,
                sentinel.stat().st_mtime_ns,
                sentinel.read_text(encoding="utf-8"),
            ),
            primary_before,
        )
        self.assertEqual((self.repository / "config/chromium.json").read_bytes(), self.config_before)


if __name__ == "__main__":
    unittest.main()
