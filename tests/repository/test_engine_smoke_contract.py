import json
import os
import pathlib
import plistlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts/engine-smoke.sh"
BUILD = ROOT / "scripts/build-ahoi.sh"
PIN = json.loads((ROOT / "config/chromium.json").read_text(encoding="utf-8"))


def fake_bundle(
    root: pathlib.Path,
    *,
    engine_version: str,
    executable_body: str,
    product_version: str = "0.0.1",
    name: str = "AhoiBrowser",
) -> pathlib.Path:
    app = root / "AhoiBrowser.app"
    macos = app / "Contents/MacOS"
    macos.mkdir(parents=True)
    (app / "Contents/Info.plist").write_bytes(
        plistlib.dumps(
            {
                "CFBundleExecutable": name,
                "CFBundleIdentifier": "example.ahoibrowser.AhoiBrowser",
                "CFBundleShortVersionString": product_version,
            }
        )
    )
    executable = macos / name
    # The engine version is what --version reports; Info.plist keeps the
    # product's own marketing version.
    header = (
        "#!/bin/bash\n"
        'if [ "${1:-}" = "--version" ]; then\n'
        f'  printf "AhoiBrowser {engine_version}\\n"\n'
        "  exit 0\n"
        "fi\n"
    )
    executable.write_text(header + executable_body, encoding="utf-8")
    executable.chmod(0o755)
    return app


class EngineSmokeContractTests(unittest.TestCase):
    def run_smoke(self, app: pathlib.Path, output: pathlib.Path):
        return subprocess.run(
            [str(SCRIPT), str(app), "--output", str(output)],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
        )

    def test_build_runs_the_smoke_after_verification(self):
        script = BUILD.read_text(encoding="utf-8")
        self.assertIn("engine-smoke.sh", script)
        self.assertLess(
            script.index("verify-built-app.sh"),
            script.index("engine-smoke.sh"),
            "the smoke must run after the bundle verification",
        )

    def test_script_uses_a_throwaway_profile_and_the_marker(self):
        script = SCRIPT.read_text(encoding="utf-8")
        self.assertIn("--headless", script)
        self.assertIn("--dump-dom", script)
        self.assertIn("AHOI-ENGINE-SMOKE-OK", script)
        self.assertIn("--user-data-dir=", script)
        self.assertIn("mktemp -d", script)
        self.assertIn("data:text/html", script)

    def test_matching_engine_passes_and_writes_a_receipt(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            app = fake_bundle(
                root,
                engine_version=PIN["version"],
                executable_body=(
                    'printf "<html><p id=marker>AHOI-ENGINE-SMOKE-OK</p></html>\\n"\n'
                ),
            )
            output = root / "receipt.json"
            result = self.run_smoke(app, output)
            self.assertEqual(result.returncode, 0, result.stderr)
            receipt = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(receipt["result"], "passed")
            self.assertEqual(receipt["pinVersion"], PIN["version"])
            self.assertEqual(receipt["reportedVersion"], PIN["version"])
            self.assertEqual(receipt["bundleVersion"], "0.0.1")
            self.assertTrue(receipt["markerPresent"])
            self.assertEqual(receipt["profile"], "throwaway")
            self.assertEqual(receipt["network"], "disabled")

    def test_missing_marker_fails_with_a_receipt(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            app = fake_bundle(
                root,
                engine_version=PIN["version"],
                executable_body='printf "<html><p>no marker</p></html>\\n"\n',
            )
            output = root / "receipt.json"
            result = self.run_smoke(app, output)
            self.assertEqual(result.returncode, 1)
            self.assertIn("marker", result.stderr)
            receipt = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(receipt["result"], "failed")
            self.assertIn("marker", receipt["failure"])

    def test_version_mismatch_fails(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            app = fake_bundle(
                root,
                engine_version="0.0.0.0",
                executable_body=(
                    'printf "<html><p id=marker>AHOI-ENGINE-SMOKE-OK</p></html>\\n"\n'
                ),
            )
            output = root / "receipt.json"
            result = self.run_smoke(app, output)
            self.assertEqual(result.returncode, 1)
            self.assertIn("does not match pin", result.stderr)

    def test_engine_exit_code_fails(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            app = fake_bundle(
                root,
                engine_version=PIN["version"],
                executable_body=(
                    'printf "<html><p id=marker>AHOI-ENGINE-SMOKE-OK</p></html>\\n"\n'
                    "exit 7\n"
                ),
            )
            output = root / "receipt.json"
            result = self.run_smoke(app, output)
            self.assertEqual(result.returncode, 1)
            self.assertIn("exited with 7", result.stderr)

    def test_bundle_without_executable_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            app = fake_bundle(
                root,
                engine_version=PIN["version"],
                executable_body="exit 0\n",
            )
            (app / "Contents/MacOS/AhoiBrowser").unlink()
            result = self.run_smoke(app, root / "receipt.json")
            self.assertEqual(result.returncode, 1)
            self.assertIn("not executable", result.stderr)


if __name__ == "__main__":
    unittest.main()
