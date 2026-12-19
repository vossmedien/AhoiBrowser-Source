import json
import os
import pathlib
import plistlib
import re
import shutil
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
FRAMEWORK = "Contents/Frameworks/AhoiBrowser Framework.framework"
CLEAN = "whole-bundle uBlock Origin and Widevine search: clean"


def read_json(path: pathlib.Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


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

        pins = read_json(ROOT / "config/third-party-pins.json")
        archive = pins["dependencies"]["uBlockOriginClassic"]["archive"]
        self.assertEqual(64, len(archive["sha256"]))
        self.assertGreater(archive["size"], 0)

    def test_only_the_framework_bundle_depends_on_the_package(self):
        label = "//third_party/ahoi_ubo:ubo_package_bundle_data"
        overlay = ROOT / "overlay/chromium/src"
        users = [
            path.relative_to(overlay).as_posix()
            for path in overlay.rglob("BUILD.gn")
            if label in path.read_text(encoding="utf-8")
        ]
        self.assertEqual([], users)
        package = (overlay / "third_party/ahoi_ubo/BUILD.gn").read_text(
            encoding="utf-8"
        )
        self.assertIn('visibility = [ "//chrome:chrome_framework" ]', package)


class WholeBundleSearchTests(unittest.TestCase):
    """Runs the real script on a synthetic bundle.

    The bundle has no Sparkle framework, so a clean one passes the search and
    then stops at the next check. A finding must stop the script before that.
    """

    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="ahoi-verify-ubo-")
        self.addCleanup(directory.cleanup)
        self.repo = pathlib.Path(directory.name).resolve() / "repo"
        shutil.copytree(ROOT / "config", self.repo / "config")
        (self.repo / "scripts/lib").mkdir(parents=True)
        for name in ("scripts/verify-built-app.sh", "scripts/lib/common.sh"):
            shutil.copy2(ROOT / name, self.repo / name)
        identity = ["-c", "user.name=test", "-c", "user.email=test@example.invalid"]
        for command in (
            ["init", "-q"],
            [*identity, "commit", "-q", "--allow-empty", "-m", "fixture"],
        ):
            subprocess.run(["git", "-C", str(self.repo), *command], check=True)

    def make_bundle(self, *, channel: str = "nightly", ubo: bool = True):
        version_path = self.repo / "config/version.json"
        version = read_json(version_path)
        version["channel"] = channel
        version_path.write_text(json.dumps(version), encoding="utf-8")
        profile = self.repo / "config/build/ahoi-dev.gn"
        profile.write_text(
            re.sub(
                r"(?m)^enable_ahoi_ubo_classic *=.*$",
                f"enable_ahoi_ubo_classic = {str(ubo).lower()}",
                profile.read_text(encoding="utf-8"),
            ),
            encoding="utf-8",
        )
        chromium = read_json(self.repo / "config/chromium.json")
        pins = read_json(self.repo / "config/third-party-pins.json")

        def output(*command: str) -> str:
            return subprocess.run(
                command, capture_output=True, text=True, check=True
            ).stdout.split()[0]

        app = self.repo.parent / "AhoiBrowser.app"
        self.framework = app / FRAMEWORK / "Versions" / chromium["version"]
        self.pinned = self.framework / "Resources/ubo_classic.crx"
        for part in (
            app / "Contents/Resources",
            self.framework / "Resources",
            self.framework / "Helpers/AhoiBrowser Helper.app/Contents/Resources",
            app / "Contents/Frameworks/Other.framework/Versions/B/XPCServices"
            / "Installer.xpc/Contents/Resources",
        ):
            part.mkdir(parents=True)
        with (app / "Contents/Info.plist").open("wb") as stream:
            plistlib.dump(
                {
                    "CFBundleName": "AhoiBrowser",
                    "CFBundleIdentifier": read_json(
                        self.repo / "config/product.json"
                    )["bundleId"],
                    "CFBundleExecutable": "AhoiBrowser",
                    "CFBundleShortVersionString": version["marketingVersion"],
                    "CFBundleVersion": version["buildNumber"],
                    "AhoiProductVersion": version["displayVersion"],
                    "AhoiUpdateChannel": channel,
                    "AhoiSourceCommit": output(
                        "git", "-C", str(self.repo), "rev-parse", "HEAD"
                    ),
                    "AhoiChromiumVersion": chromium["version"],
                    "AhoiChromiumCommit": chromium["commit"],
                    "AhoiGNArgsSHA256": output(
                        "shasum", "-a", "256", str(profile)
                    ),
                    "AhoiBuildProfile": "dev",
                    "AhoiSparkleVersion": pins["dependencies"]["sparkle"]["version"],
                    "AhoiSparkleFeedConfigured": False,
                    "SURequireSignedFeed": True,
                    "SUVerifyUpdateBeforeExtraction": True,
                    "SUSendProfileInfo": False,
                    "SUEnableAutomaticChecks": False,
                },
                stream,
            )
        return app

    def verify(self, app: pathlib.Path) -> tuple[str, str]:
        result = subprocess.run(
            ["bash", str(self.repo / "scripts/verify-built-app.sh"), str(app)],
            capture_output=True,
            text=True,
            check=False,
            # The shared work root would start the disk reserve check, which
            # the fixture repository does not contain.
            env={**os.environ, "AHOI_WORK_ROOT": str(self.repo / ".work")},
        )
        self.assertNotEqual(0, result.returncode)
        return result.stdout, result.stderr

    def assert_clean(self, app: pathlib.Path):
        stdout, stderr = self.verify(app)
        self.assertIn(CLEAN, stdout, stderr)
        self.assertIn("bundled Sparkle.framework missing", stderr)

    def assert_rejected(self, app: pathlib.Path, finding: pathlib.Path):
        stdout, stderr = self.verify(app)
        self.assertNotIn(CLEAN, stdout)
        self.assertIn(f"restricted bundle content: {finding}", stderr)
        self.assertIn("1 unexpected uBlock Origin or Widevine item(s)", stderr)

    def test_internal_bundle_may_hold_only_the_pinned_package(self):
        app = self.make_bundle()
        self.pinned.write_bytes(b"crx")
        self.assert_clean(app)

    def test_internal_bundle_rejects_a_copy_in_a_helper(self):
        app = self.make_bundle()
        self.pinned.write_bytes(b"crx")
        copy = (
            self.framework
            / "Helpers/AhoiBrowser Helper.app/Contents/Resources/ubo_classic.crx"
        )
        copy.write_bytes(b"crx")
        self.assert_rejected(app, copy)

    def test_every_bundle_kind_and_name_pattern_is_searched(self):
        xpc = "Contents/Frameworks/Other.framework/Versions/B/XPCServices/Installer.xpc"
        for relative in (
            "Contents/Resources/ubo_classic.crx",
            "Contents/Resources/UBO-assets",
            "Contents/Resources/my-uBlock-copy.zip",
            f"{xpc}/Contents/Resources/other.crx",
            "Contents/Frameworks/Other.framework/Versions/B/libwidevinecdm.dylib",
        ):
            with self.subTest(relative=relative):
                self.setUp()
                app = self.make_bundle()
                self.pinned.write_bytes(b"crx")
                finding = app / relative
                finding.write_bytes(b"x")
                self.assert_rejected(app, finding)

    def test_a_link_at_the_pinned_path_is_rejected(self):
        app = self.make_bundle()
        self.pinned.symlink_to("/dev/null")
        self.assert_rejected(app, self.pinned)

    def test_public_channel_rejects_every_package(self):
        for ubo in (False, True):
            with self.subTest(ubo=ubo):
                self.setUp()
                app = self.make_bundle(channel="stable", ubo=ubo)
                self.pinned.write_bytes(b"crx")
                self.assert_rejected(app, self.pinned)

    def test_public_channel_rejects_the_internal_profile(self):
        _, stderr = self.verify(self.make_bundle(channel="stable", ubo=True))
        self.assertIn("must be built with enable_ahoi_ubo_classic = false", stderr)

    def test_public_bundle_rejects_a_copy_in_a_helper(self):
        app = self.make_bundle(channel="stable", ubo=False)
        self.assert_clean(app)
        copy = (
            self.framework
            / "Helpers/AhoiBrowser Helper.app/Contents/Resources/ubo_classic.crx"
        )
        copy.write_bytes(b"crx")
        self.assert_rejected(app, copy)


if __name__ == "__main__":
    unittest.main()
