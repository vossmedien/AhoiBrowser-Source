import os
import pathlib
import plistlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
MOBILE = ROOT / "apps" / "AhoiMobile"
PREFLIGHT = MOBILE / "scripts" / "release-preflight.sh"
COMMIT = "a" * 40

PUBLIC = {
    "AHOI_APPLE_TEAM_ID": "ABCDE12345",
    "AHOI_MOBILE_BUNDLE_ID": "app.ahoibrowser.AhoiBrowser",
    "AHOI_MOBILE_CORE_BUNDLE_ID": "app.ahoibrowser.AhoiBrowser.core",
    "AHOI_MOBILE_TEST_BUNDLE_ID": "app.ahoibrowser.AhoiBrowser.tests",
    "AHOI_MOBILE_UI_TEST_BUNDLE_ID": "app.ahoibrowser.AhoiBrowser.uitests",
    "AHOI_CLOUDKIT_CONTAINER_ID": "iCloud.app.ahoibrowser.AhoiBrowser",
    "AHOI_APP_GROUP_ID": "group.app.ahoibrowser.AhoiBrowser",
    "AHOI_CLOUDKIT_ZONE_NAME": "AhoiBrowserSyncV3",
    "AHOI_CLOUDKIT_SUBSCRIPTION_ID": "AhoiBrowserSyncSubscription",
    "AHOI_SYNC_KEYCHAIN_ACCESS_GROUP": "ABCDE12345.app.ahoibrowser.sync",
    "AHOI_SYNC_KEYCHAIN_SERVICE": "app.ahoibrowser.sync.payload-key",
    "AHOI_SYNC_KEYCHAIN_ACCOUNT": "payload-key",
    "AHOI_SYNC_KEY_VERSION": "1",
    "AHOI_COMMAND_KEYCHAIN_ACCESS_GROUP": "ABCDE12345.app.ahoibrowser.commands",
    "AHOI_COMMAND_KEYCHAIN_SERVICE": "app.ahoibrowser.remote-command.signing-key",
    "AHOI_COMMAND_KEYCHAIN_ACCOUNT": "device-signing-key",
}

MODE_CONTRACT = {
    "DebugLocal": ("AhoiMobile.Local.entitlements.template", "", ""),
    "PerformanceDevelopment": ("", "", ""),
    "CloudKitDevelopment": (
        "AhoiMobile.entitlements.template",
        "development",
        "Development",
    ),
    "TestFlightBootstrap": (
        "AhoiMobile.entitlements.template",
        "production",
        "Production",
    ),
    "DefaultBrowserDevelopment": (
        "AhoiMobile.DefaultBrowser.entitlements.template",
        "development",
        "Development",
    ),
    "ReleasePostGrant": (
        "AhoiMobile.DefaultBrowser.entitlements.template",
        "production",
        "Production",
    ),
}


def mode_environment(mode: str) -> dict[str, str]:
    entitlements, aps, cloud = MODE_CONTRACT[mode]
    values = {
        **os.environ,
        **PUBLIC,
        "SRCROOT": str(MOBILE),
        "CONFIGURATION": mode,
        "AHOI_BUILD_MODE": mode,
        "AHOI_SYNC_ACCEPTANCE_SCOPE_ID": "",
        "AHOI_SOURCE_COMMIT": COMMIT
        if mode in {"PerformanceDevelopment", "TestFlightBootstrap", "ReleasePostGrant"}
        else "NOT_AVAILABLE",
        "AHOI_MOBILE_MARKETING_VERSION": "1.0",
        "AHOI_MOBILE_BUILD_NUMBER": "42",
        "AHOI_APP_USES_NON_EXEMPT_ENCRYPTION": "NO",
        "AHOI_APS_ENVIRONMENT": aps,
        "AHOI_CLOUDKIT_CONTAINER_ENVIRONMENT": cloud,
        "CODE_SIGN_ENTITLEMENTS": entitlements,
        "CODE_SIGN_STYLE": "Automatic",
        "AHOI_PROVISIONING_PROFILE_SPECIFIER": "",
        "AHOI_MANUAL_SIGNING_FALLBACK": "NO",
        "CODE_SIGN_IDENTITY": "",
        "SWIFT_OPTIMIZATION_LEVEL": "-O"
        if mode == "PerformanceDevelopment"
        else "-Onone",
        "SWIFT_ACTIVE_COMPILATION_CONDITIONS": "DEBUG"
        if mode == "PerformanceDevelopment"
        else "",
    }
    if cloud == "Production":
        values["AHOI_SYNC_KEYCHAIN_ACCOUNT"] += ".production"
    if mode in {"DebugLocal", "PerformanceDevelopment"}:
        for name in (
            "AHOI_CLOUDKIT_CONTAINER_ID",
            "AHOI_SYNC_KEYCHAIN_ACCESS_GROUP",
            "AHOI_SYNC_KEYCHAIN_SERVICE",
            "AHOI_SYNC_KEYCHAIN_ACCOUNT",
            "AHOI_SYNC_KEY_VERSION",
            "AHOI_COMMAND_KEYCHAIN_ACCESS_GROUP",
            "AHOI_COMMAND_KEYCHAIN_SERVICE",
            "AHOI_COMMAND_KEYCHAIN_ACCOUNT",
        ):
            values[name] = ""
    if mode == "PerformanceDevelopment":
        values["AHOI_APP_GROUP_ID"] = ""
    if mode == "DebugLocal":
        values["AHOI_APPLE_TEAM_ID"] = ""
    return values


EXTENSIONS = {
    "share": ("app.ahoibrowser.AhoiBrowser.share", "Extensions/AhoiShareExtension-Info.plist"),
    "widgets": ("app.ahoibrowser.AhoiBrowser.widgets", "Extensions/AhoiWidgets-Info.plist"),
}


def extension_environment(mode: str, kind: str) -> dict[str, str]:
    """The extension targets' settings as project.yml resolves them."""
    bundle, info = EXTENSIONS[kind]
    performance = mode == "PerformanceDevelopment"
    return {
        **os.environ,
        "SRCROOT": str(MOBILE),
        "CONFIGURATION": mode,
        "AHOI_BUILD_MODE": mode,
        "PRODUCT_BUNDLE_IDENTIFIER": bundle,
        "INFOPLIST_FILE": info,
        "CODE_SIGN_ENTITLEMENTS": "" if performance else "AhoiMobileExtension.entitlements.template",
        "AHOI_APP_GROUP_ID": "" if performance else PUBLIC["AHOI_APP_GROUP_ID"],
        "CODE_SIGN_STYLE": "Automatic",
        "AHOI_PROVISIONING_PROFILE_SPECIFIER": "",
        "AHOI_MANUAL_SIGNING_FALLBACK": "NO",
        "CODE_SIGN_IDENTITY": "",
    }


def run_preflight(*arguments: str, env: dict[str, str] | None = None):
    return subprocess.run(
        [str(PREFLIGHT), *arguments],
        cwd=ROOT,
        env=env or {**os.environ, "SRCROOT": str(MOBILE)},
        check=False,
        capture_output=True,
        text=True,
    )


def materialize_export(template_name: str, path: pathlib.Path) -> dict:
    raw = (MOBILE / template_name).read_text(encoding="utf-8")
    raw = raw.replace("$(AHOI_MOBILE_BUNDLE_ID)", PUBLIC["AHOI_MOBILE_BUNDLE_ID"])
    raw = raw.replace("$(AHOI_APPLE_TEAM_ID)", PUBLIC["AHOI_APPLE_TEAM_ID"])
    payload = plistlib.loads(raw.encode("utf-8"))
    path.write_bytes(plistlib.dumps(payload, sort_keys=True))
    return payload


class MobileSigningModeTests(unittest.TestCase):
    def assert_preflight_passes(self, mode: str):
        completed = run_preflight("--build-settings", env=mode_environment(mode))
        self.assertEqual(0, completed.returncode, completed.stderr + completed.stdout)

    def assert_preflight_rejects(self, mode: str, **overrides: str):
        environment = mode_environment(mode)
        environment.update(overrides)
        completed = run_preflight("--build-settings", env=environment)
        self.assertNotEqual(0, completed.returncode, completed.stdout)
        self.assertIn("ERROR:", completed.stderr)

    def test_all_modes_accept_only_their_exact_positive_contract(self):
        for mode in MODE_CONTRACT:
            with self.subTest(mode=mode):
                self.assert_preflight_passes(mode)

    def test_production_must_not_use_development_sync_key(self):
        for mode in ("TestFlightBootstrap", "ReleasePostGrant"):
            self.assert_preflight_rejects(mode, AHOI_SYNC_KEYCHAIN_ACCOUNT="payload-key")
        self.assert_preflight_rejects("CloudKitDevelopment", AHOI_SYNC_KEYCHAIN_ACCOUNT="payload-key.production")

    def test_debug_local_stays_provider_free_without_entitlements(self):
        environment = mode_environment("DebugLocal")
        environment.update({"CODE_SIGN_ENTITLEMENTS": "", "AHOI_APP_GROUP_ID": ""})
        completed = run_preflight("--build-settings", env=environment)
        self.assertEqual(0, completed.returncode, completed.stderr)

    def test_app_group_is_the_public_one_and_only_where_allowed(self):
        foreign = "group.com.example.foreign"
        for mode in MODE_CONTRACT:
            if mode == "PerformanceDevelopment":
                continue
            with self.subTest(mode=mode):
                self.assert_preflight_rejects(mode, AHOI_APP_GROUP_ID=foreign)
        self.assert_preflight_rejects("DebugLocal", AHOI_APP_GROUP_ID="")
        self.assert_preflight_rejects(
            "PerformanceDevelopment", AHOI_APP_GROUP_ID=PUBLIC["AHOI_APP_GROUP_ID"]
        )

    def test_extensions_accept_only_their_bundle_and_the_app_group(self):
        for mode in MODE_CONTRACT:
            for kind in EXTENSIONS:
                with self.subTest(mode=mode, kind=kind):
                    completed = run_preflight(
                        "--extension-build-settings", kind, env=extension_environment(mode, kind)
                    )
                    self.assertEqual(0, completed.returncode, completed.stderr + completed.stdout)

    def test_extensions_reject_sync_entitlements_foreign_groups_and_bundles(self):
        cases = (
            ("DebugLocal", "share", {"CODE_SIGN_ENTITLEMENTS": "AhoiMobile.entitlements.template"}),
            ("TestFlightBootstrap", "widgets", {"CODE_SIGN_ENTITLEMENTS": "AhoiMobile.Local.entitlements.template"}),
            ("CloudKitDevelopment", "share", {"AHOI_APP_GROUP_ID": "group.com.example.foreign"}),
            ("ReleasePostGrant", "widgets", {"AHOI_APP_GROUP_ID": ""}),
            ("DebugLocal", "share", {"PRODUCT_BUNDLE_IDENTIFIER": "com.example.share"}),
            ("DebugLocal", "widgets", {"PRODUCT_BUNDLE_IDENTIFIER": EXTENSIONS["share"][0]}),
            ("DebugLocal", "share", {"INFOPLIST_FILE": ""}),
            ("DebugLocal", "share", {"CONFIGURATION": "ReleasePostGrant"}),
            ("PerformanceDevelopment", "share", {"AHOI_APP_GROUP_ID": PUBLIC["AHOI_APP_GROUP_ID"]}),
            (
                "PerformanceDevelopment",
                "widgets",
                {"CODE_SIGN_ENTITLEMENTS": "AhoiMobileExtension.entitlements.template"},
            ),
        )
        for mode, kind, overrides in cases:
            with self.subTest(mode=mode, kind=kind, overrides=overrides):
                completed = run_preflight(
                    "--extension-build-settings",
                    kind,
                    env={**extension_environment(mode, kind), **overrides},
                )
                self.assertNotEqual(0, completed.returncode, completed.stdout)
                self.assertIn("ERROR:", completed.stderr)
        completed = run_preflight(
            "--extension-build-settings", "keyboard", env=extension_environment("DebugLocal", "share")
        )
        self.assertNotEqual(0, completed.returncode, completed.stdout)

    def test_debug_local_rejects_every_provider_capability(self):
        self.assert_preflight_rejects(
            "DebugLocal",
            AHOI_CLOUDKIT_CONTAINER_ID=PUBLIC["AHOI_CLOUDKIT_CONTAINER_ID"],
        )
        self.assert_preflight_rejects(
            "DebugLocal", CODE_SIGN_ENTITLEMENTS="AhoiMobile.entitlements.template"
        )

    def test_development_accepts_only_a_bound_isolated_sync_scope(self):
        scope = "bba96b17-f044-4923-9d40-67b15014d59e"
        environment = mode_environment("CloudKitDevelopment")
        environment.update({
            "AHOI_SOURCE_COMMIT": COMMIT,
            "AHOI_SYNC_ACCEPTANCE_SCOPE_ID": scope,
            "AHOI_CLOUDKIT_ZONE_NAME": f"AhoiSyncAcceptance-{scope}",
            "AHOI_CLOUDKIT_SUBSCRIPTION_ID": f"AhoiSyncAcceptanceSubscription-{scope}",
            "AHOI_SYNC_KEYCHAIN_ACCOUNT": f"payload-key.acceptance-{scope}",
        })
        completed = run_preflight("--build-settings", env=environment)
        self.assertEqual(0, completed.returncode, completed.stderr)
        for key, invalid in (
            ("AHOI_SYNC_ACCEPTANCE_SCOPE_ID", ""),
            ("AHOI_CLOUDKIT_SUBSCRIPTION_ID", PUBLIC["AHOI_CLOUDKIT_SUBSCRIPTION_ID"]),
            ("AHOI_SYNC_KEYCHAIN_ACCOUNT", PUBLIC["AHOI_SYNC_KEYCHAIN_ACCOUNT"]),
            ("AHOI_CLOUDKIT_CONTAINER_ENVIRONMENT", "Production"),
            ("AHOI_SOURCE_COMMIT", "NOT_AVAILABLE"),
        ):
            with self.subTest(key=key):
                completed = run_preflight(
                    "--build-settings", env={**environment, key: invalid}
                )
                self.assertNotEqual(0, completed.returncode, completed.stdout)
                self.assertIn("ERROR:", completed.stderr)

    def test_other_modes_reject_isolated_sync_scopes(self):
        for mode in ("DebugLocal", "PerformanceDevelopment", "TestFlightBootstrap", "ReleasePostGrant"):
            with self.subTest(mode=mode):
                self.assert_preflight_rejects(
                    mode, AHOI_SYNC_ACCEPTANCE_SCOPE_ID="bba96b17-f044-4923-9d40-67b15014d59e"
                )

    def test_performance_mode_is_optimized_source_bound_and_provider_free(self):
        self.assert_preflight_rejects(
            "PerformanceDevelopment", SWIFT_OPTIMIZATION_LEVEL="-Onone"
        )
        self.assert_preflight_rejects(
            "PerformanceDevelopment", SWIFT_ACTIVE_COMPILATION_CONDITIONS=""
        )
        self.assert_preflight_rejects(
            "PerformanceDevelopment", AHOI_SOURCE_COMMIT="NOT_AVAILABLE"
        )
        self.assert_preflight_rejects(
            "PerformanceDevelopment",
            CODE_SIGN_ENTITLEMENTS="AhoiMobile.entitlements.template",
        )
        self.assert_preflight_rejects(
            "PerformanceDevelopment",
            AHOI_CLOUDKIT_CONTAINER_ID=PUBLIC["AHOI_CLOUDKIT_CONTAINER_ID"],
        )

    def test_pregrant_modes_reject_default_browser_entitlement(self):
        for mode in ("CloudKitDevelopment", "TestFlightBootstrap"):
            with self.subTest(mode=mode):
                self.assert_preflight_rejects(
                    mode,
                    CODE_SIGN_ENTITLEMENTS="AhoiMobile.DefaultBrowser.entitlements.template",
                )

    def test_postgrant_modes_require_default_browser_entitlement(self):
        for mode in ("DefaultBrowserDevelopment", "ReleasePostGrant"):
            with self.subTest(mode=mode):
                self.assert_preflight_rejects(
                    mode, CODE_SIGN_ENTITLEMENTS="AhoiMobile.entitlements.template"
                )

    def test_public_identity_environment_and_groups_fail_closed(self):
        self.assert_preflight_rejects(
            "CloudKitDevelopment",
            AHOI_CLOUDKIT_CONTAINER_ID="iCloud.de.vossmedien.DisplayPilot",
        )
        self.assert_preflight_rejects(
            "CloudKitDevelopment",
            AHOI_COMMAND_KEYCHAIN_ACCESS_GROUP="ABCDE12345.foreign.commands",
        )
        self.assert_preflight_rejects(
            "TestFlightBootstrap", AHOI_CLOUDKIT_CONTAINER_ENVIRONMENT="Development"
        )
        self.assert_preflight_rejects(
            "TestFlightBootstrap", AHOI_APS_ENVIRONMENT="development"
        )

    def test_candidate_modes_require_exact_source_commit(self):
        for mode in ("TestFlightBootstrap", "ReleasePostGrant"):
            with self.subTest(mode=mode):
                self.assert_preflight_rejects(
                    mode, AHOI_SOURCE_COMMIT="__AHOI_SOURCE_COMMIT_UNRESOLVED__"
                )

    def test_automatic_is_default_and_manual_is_explicit_fallback(self):
        self.assert_preflight_rejects(
            "CloudKitDevelopment",
            CODE_SIGN_STYLE="Manual",
            CODE_SIGN_IDENTITY="Apple Development",
            AHOI_PROVISIONING_PROFILE_SPECIFIER="Ahoi Development",
        )
        environment = mode_environment("CloudKitDevelopment")
        environment.update(
            {
                "CODE_SIGN_STYLE": "Manual",
                "CODE_SIGN_IDENTITY": "Apple Development",
                "AHOI_PROVISIONING_PROFILE_SPECIFIER": "Ahoi Development",
                "AHOI_MANUAL_SIGNING_FALLBACK": "YES",
            }
        )
        completed = run_preflight("--build-settings", env=environment)
        self.assertEqual(0, completed.returncode, completed.stderr)

    def test_export_templates_are_public_testflight_eligible_and_automatic(self):
        pairs = (
            ("ExportOptions.plist.template", "TestFlightBootstrap"),
            ("ExportOptions.ReleasePostGrant.plist.template", "ReleasePostGrant"),
        )
        with tempfile.TemporaryDirectory(prefix="ahoi-export-tests-") as raw:
            for index, (template, mode) in enumerate(pairs):
                with self.subTest(mode=mode):
                    path = pathlib.Path(raw) / f"export-{index}.plist"
                    materialize_export(template, path)
                    completed = run_preflight(
                        "--export-options", str(path), "--mode", mode
                    )
                    self.assertEqual(0, completed.returncode, completed.stderr)

    def test_internal_only_bootstrap_and_automatic_profile_pin_are_rejected(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-export-negative-") as raw:
            path = pathlib.Path(raw) / "export.plist"
            payload = materialize_export("ExportOptions.plist.template", path)
            payload["testFlightInternalTestingOnly"] = True
            path.write_bytes(plistlib.dumps(payload, sort_keys=True))
            completed = run_preflight(
                "--export-options", str(path), "--mode", "TestFlightBootstrap"
            )
            self.assertNotEqual(0, completed.returncode)
            payload["testFlightInternalTestingOnly"] = False
            payload["provisioningProfiles"] = {
                PUBLIC["AHOI_MOBILE_BUNDLE_ID"]: "Pinned Profile"
            }
            path.write_bytes(plistlib.dumps(payload, sort_keys=True))
            completed = run_preflight(
                "--export-options", str(path), "--mode", "TestFlightBootstrap"
            )
            self.assertNotEqual(0, completed.returncode)

    def test_reviewed_manual_export_fallback_is_supported(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-export-manual-") as raw:
            path = pathlib.Path(raw) / "export.plist"
            payload = materialize_export("ExportOptions.plist.template", path)
            payload.update(
                {
                    "signingStyle": "manual",
                    "signingCertificate": "Apple Distribution",
                    "provisioningProfiles": {
                        PUBLIC["AHOI_MOBILE_BUNDLE_ID"]: "Ahoi App Store"
                    },
                }
            )
            path.write_bytes(plistlib.dumps(payload, sort_keys=True))
            environment = {
                **os.environ,
                "SRCROOT": str(MOBILE),
                "AHOI_MANUAL_SIGNING_FALLBACK": "YES",
            }
            completed = run_preflight(
                "--export-options",
                str(path),
                "--mode",
                "TestFlightBootstrap",
                env=environment,
            )
            self.assertEqual(0, completed.returncode, completed.stderr)

    def test_project_and_entitlement_sources_expose_the_six_mode_topology(self):
        project = (MOBILE / "project.yml").read_text(encoding="utf-8")
        for mode in MODE_CONTRACT:
            self.assertIn(f"  {mode}:", project)
            self.assertIn(f"Configurations/{mode}.xcconfig", project)
        self.assertIn('AhoiSourceCommit: "$(AHOI_SOURCE_COMMIT)"', project)
        self.assertIn('AhoiBuildMode: "$(AHOI_BUILD_MODE)"', project)
        self.assertIn("SWIFT_STRICT_CONCURRENCY: complete", project)
        common = plistlib.loads(
            (MOBILE / "AhoiMobile.entitlements.template").read_bytes()
        )
        postgrant = plistlib.loads(
            (MOBILE / "AhoiMobile.DefaultBrowser.entitlements.template").read_bytes()
        )
        self.assertNotIn("com.apple.developer.web-browser", common)
        self.assertIs(postgrant["com.apple.developer.web-browser"], True)
        self.assertEqual(
            ["$(AHOI_CLOUDKIT_CONTAINER_ID)"],
            common["com.apple.developer.icloud-container-identifiers"],
        )


if __name__ == "__main__":
    unittest.main()
