"""Chromium security baseline: tracked CVEs must be fixed in the pinned build.

A browser's real defence is being newer than the fixed Chromium release. This
test makes that mechanical: `config/chromium.json` names the pinned release, and
every entry in `TRACKED_CVES` has to be fixed at or below it. When the applied
checkout exists, the test also verifies that the fix is in the tree, that the
affected sandbox path is closed, and that our own build does not switch the GPU
sandbox off.
"""

import json
import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
PIN = ROOT / "config/chromium.json"
BUILD_ARGS = sorted((ROOT / "config/build").glob("ahoi-*.gn"))
OVERLAY = ROOT / "overlay/chromium/src"
CHROMIUM = ROOT / ".work/chromium/src"
REVIEW = ROOT / "docs/control/SECURITY-REVIEW.md"
RELEASE_FIXTURES = ROOT / "fixtures/security/chromium-release-security-fixes.json"

# One row per CVE whose Chromium base we have evaluated. `fixed_in` is the first
# release that contains the vendor fix; `checked` names the invariant this test
# verifies in the applied checkout.
TRACKED_CVES = (
    {
        "id": "CVE-2026-106378",
        "fixed_in": "155.0.8059.39",
        "summary": "macOS GPU sandbox escape via synthetic desktop keyboard input",
        "method": "bool DisclaimResponsibility() override",
        "guard": "return !base::IsCurrentProcessSelfResponsible();",
        "policy": "sandbox/policy/mac/gpu.sb",
        # The PoC reached WindowServer from the GPU sandbox; the policy must not
        # grant that lookup at all.
        "forbidden_in_policy": "WindowServer",
    },
)


def release_security_fixes():
    """Load the complete vendor fix register kept outside this test module."""
    return json.loads(RELEASE_FIXTURES.read_text(encoding="utf-8"))


def version_tuple(text):
    return tuple(int(part) for part in text.strip().split("."))


def pinned_version():
    return json.loads(PIN.read_text(encoding="utf-8"))["version"]


class ChromiumSecurityBaselineTest(unittest.TestCase):
    def test_pinned_release_is_newer_than_every_tracked_fix(self):
        pinned = version_tuple(pinned_version())
        for cve in TRACKED_CVES:
            with self.subTest(cve=cve["id"]):
                self.assertGreaterEqual(
                    pinned, version_tuple(cve["fixed_in"]),
                    f"{cve['id']} is only fixed in {cve['fixed_in']}; the pin is "
                    f"{'.'.join(map(str, pinned))}")

    def test_build_args_do_not_switch_the_gpu_sandbox_off(self):
        self.assertTrue(BUILD_ARGS, "no Ahoi build args found")
        forbidden = ("disable-gpu-sandbox", "--no-sandbox",
                     "MacDisclaimGpuTccResponsibility")
        for path in BUILD_ARGS:
            text = path.read_text(encoding="utf-8")
            for needle in forbidden:
                with self.subTest(args=path.name, needle=needle):
                    self.assertNotIn(needle, text)

    def test_our_overlay_does_not_touch_the_sandbox_policy(self):
        # The overlay may add product code; it must not rewrite Chromium's
        # seatbelt profiles or pass sandbox-disabling switches.
        offenders = []
        for path in OVERLAY.rglob("*"):
            if not path.is_file() or path.suffix not in {".cc", ".mm", ".h",
                                                         ".gn", ".gni", ".sb"}:
                continue
            text = path.read_text(encoding="utf-8", errors="ignore")
            if re.search(r"disable-gpu-sandbox|--no-sandbox", text):
                offenders.append(str(path.relative_to(ROOT)))
        self.assertEqual([], offenders)

    def test_pinned_release_registers_every_published_security_fix(self):
        pinned = pinned_version()
        releases = release_security_fixes()
        with self.subTest(release=pinned):
            self.assertIn(
                pinned, releases,
                f"no security-fix register for the pinned release {pinned}",
            )
        release = releases[pinned]
        self.assertEqual(
            release["fixCount"], len(release["cves"]),
            "the register must list exactly the published fix count",
        )
        self.assertTrue(
            release["source"].startswith("https://chromereleases.googleblog.com/"),
            "the register must cite the official release note",
        )

    def test_every_registered_fix_is_documented_and_no_newer_than_the_pin(self):
        pinned = pinned_version()
        review = REVIEW.read_text(encoding="utf-8")
        for version, release in release_security_fixes().items():
            with self.subTest(release=version):
                self.assertLessEqual(version_tuple(version), version_tuple(pinned))
                for cve in release["cves"]:
                    with self.subTest(cve=cve):
                        self.assertIn(cve, review)

    def test_release_fixture_has_the_required_schema(self):
        releases = release_security_fixes()
        self.assertTrue(releases, "the security-fix register must not be empty")
        for version, release in releases.items():
            with self.subTest(release=version):
                self.assertEqual(4, len(version_tuple(version)))
                self.assertIsInstance(release["fixCount"], int)
                self.assertGreaterEqual(release["fixCount"], 0)
                self.assertIsInstance(release["cves"], dict)
                self.assertEqual(release["fixCount"], len(release["cves"]))
                self.assertRegex(release["retrieved"], r"^20\d{2}-\d{2}-\d{2}$")
                self.assertTrue(
                    release["source"].startswith(
                        "https://chromereleases.googleblog.com/"
                    )
                )

    def test_review_documents_every_tracked_cve(self):
        review = REVIEW.read_text(encoding="utf-8")
        for cve in TRACKED_CVES:
            with self.subTest(cve=cve["id"]):
                self.assertIn(cve["id"], review)


@unittest.skipUnless(
    (CHROMIUM / "chrome/VERSION").is_file(),
    "needs an applied Chromium checkout under .work/chromium/src",
)
class AppliedCheckoutSecurityTest(unittest.TestCase):
    def test_checkout_matches_the_recorded_pin(self):
        text = (CHROMIUM / "chrome/VERSION").read_text(encoding="utf-8")
        parts = dict(line.split("=", 1) for line in text.strip().splitlines())
        checkout = ".".join(parts[key] for key in
                            ("MAJOR", "MINOR", "BUILD", "PATCH"))
        self.assertEqual(pinned_version(), checkout)

    def test_tracked_fixes_are_present_in_the_tree(self):
        for cve in TRACKED_CVES:
            with self.subTest(cve=cve["id"]):
                source = (CHROMIUM / "content/browser/gpu/gpu_process_host.cc"
                          ).read_text(encoding="utf-8")
                # M160 removed the feature switch. Require the unconditional
                # macOS override, with no switch or early return before it.
                uncommented = re.sub(r"//[^\n]*", "", source)
                self.assertRegex(
                    uncommented,
                    r"#if BUILDFLAG\(IS_MAC\)\s+" + re.escape(cve["method"])
                    + r"\s*\{\s*" + re.escape(cve["guard"]) + r"\s*\}\s*#endif",
                )

                policy = (CHROMIUM / cve["policy"]).read_text(encoding="utf-8")
                self.assertNotIn(cve["forbidden_in_policy"], policy)


if __name__ == "__main__":
    unittest.main()
