import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SYNC_TYPES = ROOT / "overlay/chromium/src/ahoi/browser/sync/extension_setup_types.h"
SYNC_TYPES_CC = ROOT / "overlay/chromium/src/ahoi/browser/sync/extension_setup_types.cc"
SYNC_TYPES_TEST = (
    ROOT / "overlay/chromium/src/ahoi/browser/sync/extension_setup_types_unittest.cc"
)
WISH_TEST = (
    ROOT / "overlay/chromium/src/ahoi/browser/sync/extension_setup_wish_unittest.cc"
)
ARC_TARGET_TEST = (
    ROOT / "overlay/chromium/src/ahoi/browser/importer/arc/arc_extension_target_unittest.cc"
)
SYNC_BUILD = ROOT / "overlay/chromium/src/ahoi/browser/sync/BUILD.gn"
ARC_BUILD = ROOT / "overlay/chromium/src/ahoi/browser/importer/arc/BUILD.gn"
SYNC_SETTING = (
    ROOT / "overlay/chromium/src/ahoi/browser/sync/extension_setup_setting.cc"
)
ARC_HANDLER = (
    ROOT / "overlay/chromium/src/ahoi/browser/importer/arc/arc_extension_handler.cc"
)
ARC_INVENTORY = (
    ROOT / "overlay/chromium/src/ahoi/browser/importer/arc/arc_extension_inventory.cc"
)
PRODUCT_CONFIG = (
    ROOT / "overlay/chromium/src/ahoi/browser/extensions/ubo_product_config.h"
)
NATIVE_OPERATION = (
    ROOT / "overlay/chromium/src/ahoi/browser/extensions/native_extension_setup_operation.cc"
)
SERIES = ROOT / "patches/chromium/series"
ICON_PATCH = ROOT / "patches/chromium/0111-ahoi-webstore-icon-is-optional.patch"
COMPATIBILITY = ROOT / "docs/EXTENSION_COMPATIBILITY.md"

LITE_ID = "ddkjiahejlhfcafbddmgiahcphecmpfh"
CLASSIC_ID = "fkgkibajhfbepljeaefdnfnegdcjomkh"
FORMER_CLASSIC_ID = "cjpalhdlnbpafiamejdnhcphjbkeiagm"


def declared_ids(path: pathlib.Path) -> dict[str, str]:
    source = path.read_text(encoding="utf-8")
    return {
        name: value
        for name, value in re.findall(
            r'k(Ubo\w+ExtensionId)\[\]\s*=\s*\n?\s*"([a-p]{32})"', source
        )
    }


def patch_added_lines(path: pathlib.Path) -> list[str]:
    return [
        line[1:]
        for line in path.read_text(encoding="utf-8").splitlines()
        if line.startswith("+") and not line.startswith("+++")
    ]


def patch_removed_lines(path: pathlib.Path) -> list[str]:
    return [
        line[1:]
        for line in path.read_text(encoding="utf-8").splitlines()
        if line.startswith("-") and not line.startswith("---")
    ]


class ExtensionInstallRepositoryContractTest(unittest.TestCase):
    def test_ubo_identities_match_the_product_config(self):
        sync_ids = declared_ids(SYNC_TYPES)
        product_ids = declared_ids(PRODUCT_CONFIG)
        self.assertEqual(sync_ids, product_ids)
        self.assertEqual(sync_ids["UboClassicExtensionId"], CLASSIC_ID)
        self.assertEqual(
            sync_ids["UboFormerClassicWebStoreExtensionId"], FORMER_CLASSIC_ID
        )
        self.assertEqual(sync_ids["UboLiteExtensionId"], LITE_ID)

    def test_lite_is_refused_as_a_store_target(self):
        source = SYNC_TYPES_CC.read_text(encoding="utf-8")
        store_branch = source.split("case ExtensionInstallSource::kChromeWebStore:")[1]
        store_branch = store_branch.split("case ExtensionInstallSource::")[0]
        self.assertIn("kUboLiteExtensionId", store_branch)
        self.assertIn("kUboClassicExtensionId", store_branch)
        self.assertIn("kUboFormerClassicWebStoreExtensionId", store_branch)

    # The behavioural proof lives in the gtest binaries below. This repository
    # contract only locks the wiring and the build membership, never a comment,
    # so it cannot stay green while the mapping has no caller.
    def test_lite_wish_mapping_is_wired_into_the_restore_path(self):
        setting = SYNC_SETTING.read_text(encoding="utf-8")
        decode = setting.split("DecodeExtensionSetupSetting(")[1]
        self.assertIn("ResolveExtensionRestoreWish", decode)
        operation = NATIVE_OPERATION.read_text(encoding="utf-8")
        start = operation.split("void Start() override {")[0]
        self.assertIn("ResolveExtensionRestoreWish", start)
        self.assertIn("desired_", start)

    def test_arc_target_decision_is_wired_into_the_handler(self):
        handler = ARC_HANDLER.read_text(encoding="utf-8")
        self.assertIn("DecideArcExtensionTargetAction", handler)
        self.assertIn("ArcExtensionIsAlreadyInstalled", handler)
        inventory = ARC_INVENTORY.read_text(encoding="utf-8")
        decision = inventory.split(
            "ArcExtensionTargetAction DecideArcExtensionTargetAction(")[1]
        decision = decision.split("ArcExtensionIsAlreadyInstalled(")[0]
        self.assertIn("kUboClassicExtensionId", decision)

    def test_behaviour_tests_are_part_of_their_build_targets(self):
        sync_build = SYNC_BUILD.read_text(encoding="utf-8")
        target = sync_build.split('test("ahoi_extension_setup_types_unittest")')[1]
        self.assertIn("extension_setup_wish_unittest.cc", target)
        self.assertIn("extension_setup_setting.cc", target)
        arc_build = ARC_BUILD.read_text(encoding="utf-8")
        self.assertIn("arc_extension_target_unittest.cc", arc_build)
        self.assertIn("SyncedLiteWishDecodesAsTheClassicWish",
                      WISH_TEST.read_text(encoding="utf-8"))
        self.assertIn("LiteWithoutClassicOpensTheClassicDialog",
                      ARC_TARGET_TEST.read_text(encoding="utf-8"))

    @unittest.skipUnless(
        (ROOT / "tools/desktop_e2e/extension_download_journey.mjs").exists(),
        "journey tool lives on the review-6 branch; guard applies once it lands",
    )
    def test_download_journey_never_defaults_to_a_ubo_identity(self):
        journey = (
            ROOT / "tools/desktop_e2e/extension_download_journey.mjs"
        ).read_text(encoding="utf-8")
        default_line = [
            line for line in journey.splitlines()
            if "args.extension ||" in line
        ]
        self.assertEqual(len(default_line), 1, default_line)
        for identity in (LITE_ID, CLASSIC_ID, FORMER_CLASSIC_ID):
            self.assertNotIn(identity, default_line[0])

    def test_failed_installs_are_terminal_per_revision(self):
        controller = (
            ROOT
            / "overlay/chromium/src/ahoi/browser/sync/native_extension_setup_controller.cc"
        ).read_text(encoding="utf-8")
        # A passive refresh reconciles a pending/needs-confirmation attempt by
        # readback only; it must never restart a download.
        self.assertIn("no implicit retry", controller)
        service = (
            ROOT
            / "overlay/chromium/src/ahoi/browser/sync/profile_sync_service_extension_setup.cc"
        ).read_text(encoding="utf-8")
        # The retry marker is consumed once (std::exchange) and handed to the
        # controller only for the record the user retried explicitly.
        self.assertIn("std::exchange(extension_setup_retry_, std::nullopt)", service)
        self.assertIn("retry && *retry == desired->extension_id", service)
        self.assertIn("no automatic retry", service)

    def test_store_logo_is_optional_and_in_the_series(self):
        series = SERIES.read_text(encoding="utf-8").split()
        self.assertIn("0111-ahoi-webstore-icon-is-optional.patch", series)
        removed = " ".join(patch_removed_lines(ICON_PATCH))
        added_code = [
            line
            for line in patch_added_lines(ICON_PATCH)
            if not line.lstrip().startswith("//")
        ]
        added = " ".join(added_code)
        self.assertIn("kIconError", removed)
        self.assertIn("kImageDecodeError", removed)
        self.assertNotIn("kIconError", added)
        self.assertIn("WebstoreParsedData", added)

    def test_compatibility_doc_names_the_optional_logo_and_lite_rule(self):
        doc = COMPATIBILITY.read_text(encoding="utf-8")
        self.assertIn("Image decode failed", doc)
        self.assertIn("Ahoi never installs Lite itself", doc)
        self.assertIn("Classic wish", doc)

    def test_background_sync_auto_installs_cws_with_guards_and_keeps_ubo_bundled(self):
        operation = NATIVE_OPERATION.read_text(encoding="utf-8")
        start = operation.split("void Start() override {")[1]
        self.assertIn("StartWebstoreSilentInstall(", start)
        self.assertIn("options.activation_authorization = authorization_;", start)
        self.assertIn("options.install_disabled = !desired.enabled;", start)
        # Pinned uBO Classic must still be rejected before the CWS route.
        self.assertLess(
            start.index("desired.source != sync::ExtensionInstallSource::kChromeWebStore"),
            start.index("StartWebstoreSilentInstall("),
        )
        # Non-ordinary disable causes (e.g. permission escalation) still require confirmation.
        self.assertIn("if (!ordinary_disable)", start)
        self.assertIn("Finish(Disposition::kNeedsConfirmation);", start)


if __name__ == "__main__":
    unittest.main()
