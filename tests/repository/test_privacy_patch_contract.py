"""Each privacy patch must be in the series and must have its stated effect.

A patch that is listed but does not change the default is a documentation lie;
a patch that changes the default but is not listed never reaches a build. Both
fail here. When an applied overlay checkout exists, the effect is also checked
in the composed tree, not only in the patch text.
"""

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
PATCH_ROOT = ROOT / "patches/chromium"
SERIES = (PATCH_ROOT / "series").read_text(encoding="utf-8").splitlines()
CHROMIUM = ROOT / ".work/chromium/src"


def series_entries():
    return [line.strip() for line in SERIES if line.strip() and not line.strip().startswith("#")]


def patch_text(name):
    return (PATCH_ROOT / name).read_text(encoding="utf-8")


def applied(path):
    """Return the composed file text, or None when no overlay is applied."""

    if not (CHROMIUM / "ahoi/browser").is_dir():
        return None
    candidate = CHROMIUM / path
    return candidate.read_text(encoding="utf-8", errors="ignore") if candidate.is_file() else None


class PrivacyPatchContractTest(unittest.TestCase):
    def assert_patch(self, name, needles, applied_path, applied_needles, applied_absent=()):
        with self.subTest(patch=name):
            self.assertIn(name, series_entries(), f"{name} is missing from series")
            text = patch_text(name)
            for needle in needles:
                self.assertIn(needle, text)
            composed = applied(applied_path)
            if composed is None:
                return
            for needle in applied_needles:
                self.assertIn(needle, composed, f"{applied_path} lacks {needle!r}")
            for needle in applied_absent:
                self.assertNotIn(needle, composed, f"{applied_path} still has {needle!r}")

    def test_certificate_transparency_is_enforced(self):
        self.assert_patch(
            "0105-ahoi-certificate-transparency-enforced.patch",
            [
                "+// Ahoi enforces CT",
                "-#if BUILDFLAG(GOOGLE_CHROME_BRANDING)",
                "-             base::FEATURE_DISABLED_BY_DEFAULT);",
                "-#endif  // BUILDFLAG(GOOGLE_CHROME_BRANDING)",
            ],
            "chrome/browser/browser_features.cc",
            ["Ahoi enforces CT"],
            ["#if BUILDFLAG(GOOGLE_CHROME_BRANDING)\n             base::FEATURE_ENABLED_BY_DEFAULT"],
        )

    def test_network_time_queries_are_off(self):
        self.assert_patch(
            "0106-ahoi-network-time-off.patch",
            [
                "-  return is_initialized() &&",
                "+  // Ahoi: no time queries to Google.",
                "+  return false;",
            ],
            "components/network_time/network_time_tracker.cc",
            ["Ahoi: no time queries to Google."],
            ["return is_initialized() &&\n         base::FeatureList::IsEnabled(kNetworkTimeServiceQuerying);"],
        )

    def test_intranet_redirect_detector_never_runs(self):
        self.assert_patch(
            "0107-ahoi-intranet-redirect-detector-off.patch",
            [
                "-  const IntranetRedirectDetector* const detector =",
                "+  // Ahoi: the detector never runs, so no origin redirects.",
                "-  browser_process_->intranet_redirect_detector();",
            ],
            "chrome/browser/intranet_redirect_detector.cc",
            ["Ahoi: the detector never runs"],
            ["g_browser_process->intranet_redirect_detector();"],
        )
        main = applied("chrome/browser/chrome_browser_main.cc")
        if main is not None:
            self.assertNotIn("browser_process_->intranet_redirect_detector();", main)

    def test_autofill_sends_no_crowdsourcing_data(self):
        self.assert_patch(
            "0108-ahoi-autofill-crowdsourcing-off.patch",
            [
                "+// Ahoi: off, so Autofill sends no form signatures or votes to Google.",
                "+BASE_FEATURE(kAutofillServerCommunication, base::FEATURE_DISABLED_BY_DEFAULT);",
            ],
            "components/autofill/core/common/autofill_debug_features.cc",
            ["kAutofillServerCommunication, base::FEATURE_DISABLED_BY_DEFAULT"],
            ["kAutofillServerCommunication, base::FEATURE_ENABLED_BY_DEFAULT"],
        )

    def test_update_checks_send_no_pings(self):
        self.assert_patch(
            "0109-ahoi-update-pings-off.patch",
            [
                "+        // Ahoi: no active-day or roll-call counters.",
                "+        std::nullopt, std::nullopt));",
                "+      pings_enabled_(false),",
                "+      ping_mode_(NO_PING),",
            ],
            "components/update_client/update_checker.cc",
            ["Ahoi: no active-day or roll-call counters."],
            ["MakeProtocolPing(app_id, config_->GetPersistedData(),"],
        )
        configurator = applied("components/component_updater/configurator_impl.cc")
        if configurator is not None:
            self.assertIn("pings_enabled_(false)", configurator)
        manifest = applied("extensions/browser/updater/manifest_fetch_data.cc")
        if manifest is not None:
            self.assertIn("ping_mode_(NO_PING)", manifest)


if __name__ == "__main__":
    unittest.main()
