import json
import pathlib
import subprocess
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools/patch_anchors.py"
sys.path.insert(0, str(ROOT / "tools"))

from chromium_roll_git import RollError, strict_apply_args  # noqa: E402
from patch_anchors import anchor_report, load_manifest  # noqa: E402


def run(*args: str, cwd: pathlib.Path, check: bool = True):
    return subprocess.run(args, cwd=cwd, check=check, capture_output=True, text=True)


class PatchAnchorContractTests(unittest.TestCase):
    def create_repository(self, root: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path]:
        """Build a repository fixture plus its pristine upstream checkout."""

        repository = root / "repository"
        checkout = root / "checkout"
        (repository / "config").mkdir(parents=True)
        (repository / "overlay/chromium/src/ahoi").mkdir(parents=True)
        (repository / "overlay/chromium/src/chrome").mkdir(parents=True)
        (repository / "patches/chromium").mkdir(parents=True)
        checkout.mkdir()

        run("git", "init", "-q", cwd=checkout)
        run("git", "config", "user.name", "Ahoi Test", cwd=checkout)
        run("git", "config", "user.email", "test@example.invalid", cwd=checkout)
        run("git", "config", "maintenance.auto", "false", cwd=checkout)
        run("git", "config", "gc.auto", "0", cwd=checkout)
        (checkout / "src").mkdir()
        (checkout / "src/upstream.cc").write_text(
            "int one = 1;\nint two = 2;\nint three = 3;\n", encoding="utf-8"
        )
        (checkout / "src/other.cc").write_text("int other = 0;\n", encoding="utf-8")
        (checkout / "chrome").mkdir()
        (checkout / "chrome/app-Info.plist").write_text(
            "<plist>upstream</plist>\n", encoding="utf-8"
        )
        run("git", "add", "-A", cwd=checkout)
        run("git", "commit", "-q", "-m", "upstream", cwd=checkout)
        commit = run("git", "rev-parse", "HEAD", cwd=checkout).stdout.strip()
        (repository / "config/chromium.json").write_text(
            json.dumps(
                {
                    "version": "156.0.8078.74",
                    "commit": commit,
                    "milestone": 156,
                }
            ),
            encoding="utf-8",
        )
        (repository / "overlay/chromium/src/ahoi/product.txt").write_text(
            "product\n", encoding="utf-8"
        )
        (repository / "overlay/chromium/src/chrome/app-Info.plist").write_text(
            "<plist>ahoi</plist>\n", encoding="utf-8"
        )
        patch = (
            "--- a/src/upstream.cc\n"
            "+++ b/src/upstream.cc\n"
            "@@ -1,3 +1,3 @@\n"
            " int one = 1;\n"
            "-int two = 2;\n"
            "+int two = 22;\n"
            " int three = 3;\n"
        )
        (repository / "patches/chromium/0001-test.patch").write_text(
            patch, encoding="utf-8"
        )
        (repository / "patches/chromium/series").write_text(
            "0001-test.patch\n", encoding="utf-8"
        )
        return repository, checkout

    def invoke(self, repository: pathlib.Path, checkout: pathlib.Path, *args: str):
        return run(
            sys.executable,
            str(TOOL),
            *args,
            "--repository",
            str(repository),
            "--checkout",
            str(checkout),
            cwd=ROOT,
            check=False,
        )

    def test_generate_writes_before_and_after_for_every_touched_input(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository, checkout = self.create_repository(pathlib.Path(temporary))
            result = self.invoke(repository, checkout, "generate")
            self.assertEqual(result.returncode, 0, result.stderr)
            manifest = load_manifest(repository / "config/patch-upstream-anchors.json")
            self.assertEqual(
                sorted(manifest["files"]),
                ["chrome/app-Info.plist", "src/upstream.cc"],
            )
            patched = manifest["files"]["src/upstream.cc"]
            self.assertEqual(patched["patches"], ["0001-test.patch"])
            self.assertFalse(patched["overlay"])
            self.assertNotEqual(patched["before"], patched["after"])
            shadow = manifest["files"]["chrome/app-Info.plist"]
            self.assertTrue(shadow["overlay"])
            self.assertEqual(shadow["patches"], [])
            self.assertNotEqual(shadow["before"], shadow["after"])

    def test_verify_passes_on_the_anchored_stack(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository, checkout = self.create_repository(pathlib.Path(temporary))
            self.assertEqual(self.invoke(repository, checkout, "generate").returncode, 0)
            result = self.invoke(repository, checkout, "verify", "--composed")
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertTrue(report["ready"])
            self.assertTrue(report["composedVerified"])
            self.assertEqual(report["fileCount"], 2)

    def test_verify_aborts_and_names_a_drifted_upstream_file(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository, checkout = self.create_repository(pathlib.Path(temporary))
            self.assertEqual(self.invoke(repository, checkout, "generate").returncode, 0)
            (checkout / "src/upstream.cc").write_text(
                "int one = 1;\nint two = 2;\nint three = 33;\n", encoding="utf-8"
            )
            run("git", "add", "-A", cwd=checkout)
            run("git", "commit", "-q", "-m", "upstream drift", cwd=checkout)
            result = self.invoke(repository, checkout, "verify")
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn("src/upstream.cc", result.stderr)
            report = json.loads(result.stdout)
            self.assertFalse(report["ready"])
            self.assertEqual(
                [entry["path"] for entry in report["beforeDrift"]], ["src/upstream.cc"]
            )

    def test_verify_aborts_when_a_touched_input_is_not_anchored(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository, checkout = self.create_repository(pathlib.Path(temporary))
            self.assertEqual(self.invoke(repository, checkout, "generate").returncode, 0)
            (repository / "patches/chromium/0002-extra.patch").write_text(
                "--- a/src/other.cc\n"
                "+++ b/src/other.cc\n"
                "@@ -1 +1 @@\n"
                "-int other = 0;\n"
                "+int other = 1;\n",
                encoding="utf-8",
            )
            (repository / "patches/chromium/series").write_text(
                "0001-test.patch\n0002-extra.patch\n", encoding="utf-8"
            )
            result = self.invoke(repository, checkout, "verify")
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn("src/other.cc", result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["unexpectedInputs"], ["src/other.cc"])

    def test_verify_aborts_when_the_manifest_does_not_describe_the_pin(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository, checkout = self.create_repository(pathlib.Path(temporary))
            self.assertEqual(self.invoke(repository, checkout, "generate").returncode, 0)
            pin = json.loads(
                (repository / "config/chromium.json").read_text(encoding="utf-8")
            )
            pin["commit"] = "0" * 40
            (repository / "config/chromium.json").write_text(
                json.dumps(pin), encoding="utf-8"
            )
            result = self.invoke(repository, checkout, "verify")
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn("regenerate them for this pin", result.stderr)

    def test_report_flags_composed_byte_drift(self):
        manifest = {
            "files": {
                "src/upstream.cc": {
                    "before": "b",
                    "after": "a",
                    "patches": ["0001-test.patch"],
                    "overlay": False,
                }
            }
        }
        report = anchor_report(
            manifest,
            before={"src/upstream.cc": "b"},
            after={"src/upstream.cc": "other"},
            scope={"src/upstream.cc": ["0001-test.patch"]},
        )
        self.assertFalse(report["ready"])
        self.assertEqual(
            report["afterDrift"],
            [{"path": "src/upstream.cc", "expected": "a", "actual": "other"}],
        )

    def test_patch_application_rejects_context_relaxing_options(self):
        self.assertEqual(
            strict_apply_args(),
            ("apply", "--whitespace=error-all", "--cached"),
        )
        self.assertEqual(
            strict_apply_args("--check", cached=False),
            ("apply", "--whitespace=error-all", "--check"),
        )
        for option in (
            "-C1",
            "-C0",
            "--unidiff-zero",
            "--ignore-whitespace",
            "-l",
            "--3way",
            "-3",
            "--reject",
        ):
            with self.assertRaises(RollError):
                strict_apply_args(option)


if __name__ == "__main__":
    unittest.main()
