"""Contract for prompt-free extension installs through the control surface.

The user decided on 30.10.2026 that `extension.install` may skip Chromium's
permission prompt for the verified uBO Classic build and for Web Store
extensions by ID, guarded by the admin scope, `confirm:true`, the audit log and
a settings switch that is off by default. These tests pin each guard as text;
a Chromium checkout is not required.
"""

import json
import pathlib
import re
import unittest

from integration_seam_family import family_text


ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "overlay/chromium/src"
CONTROL = SRC / "ahoi/browser/control"
EXTENSIONS = SRC / "ahoi/browser/extensions"


def _read(path):
    return path.read_text(encoding="utf-8")


def _body(source, signature):
    body = source[source.index(signature):]
    return body[:body.index("\n}\n")]


class SilentExtensionInstallTest(unittest.TestCase):
    def test_switch_is_device_local_and_off_by_default(self):
        prefs = _read(CONTROL / "control_prefs.cc")
        self.assertIn(
            "RegisterBooleanPref(kControlSilentExtensionInstallPref, false)",
            prefs)
        header = _read(CONTROL / "control_prefs.h")
        self.assertIn('"ahoi.control.allow_silent_extension_install"', header)

    def test_only_the_authorized_settings_page_writes_the_switch(self):
        handler = _read(SRC / "ahoi/browser/ui/settings/ahoi_settings_control.cc")
        body = _body(handler,
                     "void AhoiSettingsHandler::HandleSetControlSilentInstall(")
        self.assertIn("IsAuthorizedSettingsPage()", body)
        writers = [path for path in CONTROL.rglob("*.cc")
                   if "SetSilentExtensionInstallAllowed(" in _read(path)
                   and path.name != "control_prefs.cc"]
        self.assertEqual([], writers, "the control surface only reads the switch")

    def test_silent_path_needs_confirm_and_the_switch(self):
        source = _read(CONTROL / "handlers/extension_actions.cc")
        body = _body(source, "void InstallDeferred(")
        self.assertIn('params.FindBool("confirm").value_or(false)', body)
        self.assertIn("IsSilentExtensionInstallAllowed(", body)
        self.assertRegex(body, r"if \(!source \|\| !confirmed \|\| !allowed\)")
        registry = _read(CONTROL / "control_registry.cc")
        spec = registry[registry.index('"extension.install"'):]
        spec = spec[:spec.index(");")]
        self.assertIn("Scope::kAdmin", spec)
        self.assertIn("&InstallDeferred", spec)

    def test_store_packages_need_the_web_store_publisher_proof(self):
        source = _read(EXTENSIONS / "webstore_silent_installer.cc")
        self.assertIn("GetWebstoreVerifierFormat(", source)
        self.assertIn("set_expected_id(extension_id_)", source)
        self.assertIn("GetWebstoreUpdateUrl()", source)
        # An off-store reason would drop the publisher-proof requirement.
        self.assertNotIn("set_off_store_install_allow_reason", source)
        self.assertIn("blocklisted_extensions().Contains", source)
        self.assertIn("ReleaseSoon(", source)

    def test_ubo_silent_flag_never_outlives_its_transaction(self):
        service = _read(EXTENSIONS / "ubo_service.cc")
        reset = _body(service, "void UboService::ResetUserInstallTracking()")
        self.assertIn("silent_install_ = false;", reset)
        coordinator = _read(EXTENSIONS / "ubo_install_coordinator.cc")
        self.assertIn("set_allow_silent_install(silent_)", coordinator)
        # Verification and the MV2 authorization commit stay on both paths.
        self.assertIn("BeginUboInstallAuthorization(", coordinator)
        self.assertIn("file_info.require_expected_hash = true;", coordinator)

    def test_schema_publishes_confirm_and_the_silent_result(self):
        tools = json.loads(_read(ROOT / "schemas/control-tools.json"))["tools"]
        tool = next(t for t in tools if t["name"] == "extension.install")
        self.assertEqual("admin", tool["scope"])
        self.assertEqual("boolean", tool["params"]["properties"]["confirm"]["type"])
        self.assertIn("silent", tool["result"]["properties"])

    def test_strings_are_registered_and_translated(self):
        patch = family_text()
        for name in ("IDS_SETTINGS_AHOI_CONTROL_SILENT_INSTALL\"",
                     "IDS_SETTINGS_AHOI_CONTROL_SILENT_INSTALL_SUBLABEL\""):
            self.assertIn(f'<message name="{name}', patch)
        self.assertRegex(patch, r'\{"ahoiControlSilentInstall",')
        self.assertIn('id="8564439192523230879"', patch)
        self.assertIn('id="8786417023747770994"', patch)
        template = _read(SRC / "chrome/browser/resources/settings/ahoi_page/"
                         "ahoi_control.html.ts")
        self.assertIn("$i18n{ahoiControlSilentInstall}", template)
        self.assertTrue(re.search(r'id="ahoiControlSilentInstall"', template))


if __name__ == "__main__":
    unittest.main()
