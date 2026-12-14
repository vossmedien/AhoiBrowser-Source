import json
import pathlib
import subprocess
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools/upstream_watch.py"
FIXTURES = ROOT / "fixtures/upstream-watch"


def feed(*records: tuple[str, float]) -> dict:
    return {
        "releases": [
            {"version": version, "fraction": fraction, "pinnable": fraction == 1}
            for version, fraction in records
        ]
    }


class UpstreamWatchTests(unittest.TestCase):
    def repository(self, root: pathlib.Path, pin: str = "156.0.8078.80") -> pathlib.Path:
        repository = root / "repository"
        (repository / "config").mkdir(parents=True)
        (repository / "config/chromium.json").write_text(
            json.dumps({"version": pin, "commit": "a" * 40}), encoding="utf-8"
        )
        return repository

    def run_watch(self, repository: pathlib.Path, payload: dict, *args: str):
        fixture = repository / "feed.json"
        fixture.write_text(json.dumps(payload), encoding="utf-8")
        return subprocess.run(
            [
                sys.executable,
                str(TOOL),
                "--once",
                "--repository",
                str(repository),
                "--fixture",
                str(fixture),
                "--output-directory",
                str(repository / "artifacts/upstream-watch"),
                *args,
            ],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
        )

    def receipts(self, repository: pathlib.Path) -> list[pathlib.Path]:
        return sorted((repository / "artifacts/upstream-watch").glob("*.json"))

    def test_pin_at_newest_patch_level_is_up_to_date(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            result = self.run_watch(repository, feed(("156.0.8078.80", 1.0)))
            self.assertEqual(result.returncode, 0, result.stderr)
            payload = json.loads(result.stdout)
            self.assertEqual(payload["disposition"], "up-to-date")
            self.assertIsNone(payload["staged"])
            self.assertEqual(payload["backlog"]["milestonesBehindFullyRolled"], 0)
            self.assertIsNone(payload["candidate"])
            self.assertEqual(payload["inputSha256"], payload["inputSha256"].lower())
            self.assertEqual(len(payload["inputSha256"]), 64)
            self.assertEqual(len(self.receipts(repository)), 1)

    def test_newer_patch_level_becomes_exactly_one_candidate_receipt(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            result = self.run_watch(
                repository, feed(("156.0.8078.81", 1.0), ("156.0.8078.80", 1.0))
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            payload = json.loads(result.stdout)
            self.assertEqual(payload["disposition"], "candidate")
            self.assertEqual(payload["candidate"]["version"], "156.0.8078.81")
            receipt = json.loads(self.receipts(repository)[0].read_text())
            self.assertEqual(receipt["newest"]["version"], "156.0.8078.81")
            self.assertEqual(receipt["pin"]["version"], "156.0.8078.80")
            self.assertIn("checkedAt", receipt)

    def test_open_candidate_refuses_a_second_watch_run(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            (repository / "config/upstream-roll-candidate.json").write_text(
                json.dumps(
                    {
                        "candidate": {
                            "version": "156.0.8078.81",
                            "commit": "b" * 40,
                        }
                    }
                ),
                encoding="utf-8",
            )
            result = self.run_watch(repository, feed(("156.0.8078.81", 1.0)))
            self.assertEqual(result.returncode, 2, result.stdout)
            payload = json.loads(result.stdout)
            self.assertEqual(payload["disposition"], "blocked-open-candidate")
            self.assertEqual(payload["openCandidate"]["version"], "156.0.8078.81")

    def test_consumed_candidate_does_not_block(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            (repository / "config/upstream-roll-candidate.json").write_text(
                json.dumps(
                    {"candidate": {"version": "156.0.8078.80", "commit": "c" * 40}}
                ),
                encoding="utf-8",
            )
            result = self.run_watch(repository, feed(("156.0.8078.80", 1.0)))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIsNone(json.loads(result.stdout)["openCandidate"])

    def test_staged_patch_level_needs_an_explicit_flag(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            result = self.run_watch(repository, feed(("156.0.8078.81", 0.25)))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)["disposition"], "staged")
            staged = self.run_watch(repository, feed(("156.0.8078.81", 0.25)), "--allow-staged")
            self.assertEqual(staged.returncode, 0, staged.stderr)
            self.assertEqual(json.loads(staged.stdout)["disposition"], "candidate")

    def test_milestone_switch_requires_allow_major(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            blocked = self.run_watch(repository, feed(("157.0.8103.26", 1.0)))
            self.assertEqual(blocked.returncode, 0, blocked.stderr)
            payload = json.loads(blocked.stdout)
            self.assertEqual(payload["disposition"], "major-blocked")
            self.assertIsNone(payload["candidate"])
            allowed = self.run_watch(
                repository, feed(("157.0.8103.26", 1.0)), "--allow-major"
            )
            self.assertEqual(allowed.returncode, 0, allowed.stderr)
            self.assertEqual(json.loads(allowed.stdout)["disposition"], "candidate")
            early = self.run_watch(
                repository, feed(("157.0.8103.26", 0.005)), "--allow-major"
            )
            # Owner rule of 5 October 2026: a staged milestone is a roll target.
            early_report = json.loads(early.stdout)
            self.assertEqual(early_report["disposition"], "candidate")
            self.assertEqual(early_report["candidate"]["version"], "157.0.8103.26")
            self.assertEqual(early_report["staged"]["version"], "157.0.8103.26")
            self.assertEqual(early_report["backlog"]["milestonesBehindStaged"], 1)
            staged_blocked = self.run_watch(repository, feed(("157.0.8103.26", 0.005)))
            self.assertEqual(
                json.loads(staged_blocked.stdout)["disposition"], "major-blocked"
            )

    def test_watch_writes_one_receipt_per_run(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            for _ in range(3):
                self.assertEqual(
                    self.run_watch(repository, feed(("156.0.8078.80", 1.0))).returncode,
                    0,
                )
            self.assertEqual(len(self.receipts(repository)), 3)

    def test_recorded_release_feed_is_deterministic(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = self.repository(pathlib.Path(temporary))
            payload = json.loads((FIXTURES / "current.json").read_text(encoding="utf-8"))
            result = self.run_watch(repository, payload)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            # The recorded feed was captured on 2 November 2026: .80 is the
            # newest fully rolled M156 patch level, M157 is early stable and,
            # under the owner rule of 5 October 2026, already the roll target.
            self.assertEqual(report["disposition"], "major-blocked")
            self.assertEqual(report["fullyRolled"]["version"], "156.0.8078.80")
            self.assertEqual(report["staged"]["milestone"], 157)
            self.assertEqual(report["backlog"]["milestonesBehindStaged"], 1)

    def test_watch_never_depends_on_github_actions(self):
        workflows = ROOT / ".github/workflows"
        for path in sorted(workflows.glob("*")):
            if path.is_file():
                with self.subTest(workflow=path.name):
                    self.assertNotIn("schedule:", path.read_text(encoding="utf-8"))
        source = TOOL.read_text(encoding="utf-8")
        self.assertNotIn("workflow_dispatch", source)
        self.assertNotIn("GITHUB_", source)


if __name__ == "__main__":
    unittest.main()
