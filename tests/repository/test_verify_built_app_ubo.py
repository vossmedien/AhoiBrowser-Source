import json
import pathlib
import subprocess
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]


class VerifyBuiltAppUboGateTests(unittest.TestCase):
    def test_verify_built_app_enforces_bundled_ubo_pin_by_gn_profile(self):
        script_path = ROOT / "scripts/verify-built-app.sh"
        syntax = subprocess.run(
            ["bash", "-n", str(script_path)],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(0, syntax.returncode, syntax.stderr)

        verifier = script_path.read_text(encoding="utf-8")
        self.assertIn("enable_ahoi_ubo_classic", verifier)
        self.assertIn(
            'AhoiBrowser Framework.framework/Versions/${chromium_version}/Resources/ubo_classic.crx',
            verifier,
        )
        self.assertIn("bundled uBlock Origin package missing", verifier)
        self.assertIn("bundled uBlock Origin package SHA-256 mismatch", verifier)
        self.assertIn(
            "unexpected bundled uBlock Origin package when enable_ahoi_ubo_classic is false",
            verifier,
        )

        pins = json.loads(
            (ROOT / "config/third-party-pins.json").read_text(encoding="utf-8")
        )
        archive = pins["dependencies"]["uBlockOriginClassic"]["archive"]
        self.assertEqual(64, len(archive["sha256"]))
        self.assertGreater(archive["size"], 0)


if __name__ == "__main__":
    unittest.main()
