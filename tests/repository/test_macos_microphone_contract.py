import json
import pathlib
import subprocess
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]


class MacOSMicrophoneContractTests(unittest.TestCase):
    def test_verify_built_app_enforces_macos_media_tcc_strings_and_entitlements(self):
        script_path = ROOT / "scripts/verify-built-app.sh"
        syntax = subprocess.run(
            ["bash", "-n", str(script_path)],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(0, syntax.returncode, syntax.stderr)

        verifier = script_path.read_text(encoding="utf-8")
        for needle in (
            "NSMicrophoneUsageDescription",
            "NSCameraUsageDescription",
            "NSAudioCaptureUsageDescription",
            "InfoPlist.strings",
            "com.apple.security.device.audio-input",
            "com.apple.security.device.camera",
        ):
            self.assertIn(needle, verifier)

    def test_macos_entitlement_policy_grants_browser_audio_input_and_camera(self):
        policy = json.loads(
            (ROOT / "config/macos-entitlements.json").read_text(encoding="utf-8")
        )
        rules = {rule["id"]: rule for rule in policy["rules"]}
        browser_entitlements = rules["browser-app"]["entitlements"]
        self.assertIs(True, browser_entitlements.get("com.apple.security.device.audio-input"))
        self.assertIs(True, browser_entitlements.get("com.apple.security.device.camera"))
        # Upstream Chromium keeps generic Helper.app entitlement-free; TCC
        # attributes AudioService capture to the responsible browser app.
        self.assertEqual({}, rules["generic-helper"]["entitlements"])

    def test_system_default_microphone_patch_is_registered_and_documented(self):
        patch_name = "0299-ahoi-system-default-microphone-selection.patch"
        patch_path = ROOT / "patches/chromium" / patch_name
        self.assertTrue(patch_path.is_file(), f"missing patch: {patch_path}")

        series = [
            line.strip()
            for line in (ROOT / "patches/chromium/series")
            .read_text(encoding="utf-8")
            .splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        ]
        self.assertIn(patch_name, series)

        readme = (ROOT / "patches/chromium/README.md").read_text(encoding="utf-8")
        self.assertIn(f"## `{patch_name}`", readme)

        patch_text = patch_path.read_text(encoding="utf-8")
        self.assertIn(
            "a/chrome/browser/ui/views/media_preview/mic_preview/mic_coordinator.cc",
            patch_text,
        )
        self.assertIn(
            "a/chrome/browser/ui/webui/settings/settings_media_devices_selection_handler.cc",
            patch_text,
        )
        self.assertNotIn("new file mode", patch_text)


if __name__ == "__main__":
    unittest.main()
