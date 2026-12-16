import json
import os
import pathlib
import re
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_json(relative_path: str):
    with (ROOT / relative_path).open(encoding="utf-8") as handle:
        return json.load(handle)


class RepositoryContractTests(unittest.TestCase):
    def test_registry_covers_every_master_test_id(self):
        master = (ROOT / "outputs/AhoiBrowser-Master-Zielprompt.md").read_text(encoding="utf-8")
        expected_rows = re.findall(
            r"^- `([A-Z][A-Z0-9]*(?:-[A-Z0-9]+)*-\d{2,3}[A-Z]?)`: (.+)$",
            master,
            re.MULTILINE,
        )
        expected = dict(expected_rows)
        self.assertEqual(len(expected_rows), len(expected), "master test IDs must be unique")
        mobile_ids = {f"MOB-USER-{number:02d}" for number in range(1, 16)}
        registry = load_json("config/test-registry.json")["tests"]
        actual = {entry["id"]: entry for entry in registry}
        self.assertEqual(len(registry), len(actual), "test IDs must be unique")
        self.assertEqual(set(expected) | mobile_ids, set(actual))
        for entry in registry:
            with self.subTest(test_id=entry["id"]):
                if entry["id"] in expected:
                    self.assertEqual(expected[entry["id"]], entry["description"])
                self.assertEqual(entry["id"].rsplit("-", 1)[0], entry["suite"])
                self.assertEqual("NOT_RUN", entry["status"])
                self.assertTrue(entry["releaseCritical"])
                self.assertIn(entry["primaryClass"], {"UNIT", "INTEGRATION", "CU_E2E", "ASSISTED_E2E"})
                self.assertEqual(
                    len(entry["requiredEvidenceClasses"]),
                    len(set(entry["requiredEvidenceClasses"])),
                    "required evidence classes must be unique",
                )
                self.assertIn("UNIT", entry["requiredEvidenceClasses"])
                self.assertIn("INTEGRATION", entry["requiredEvidenceClasses"])
                self.assertIn(entry["primaryClass"], entry["requiredEvidenceClasses"])

    def test_physical_or_user_authenticated_journeys_require_assistance(self):
        registry = {
            entry["id"]: entry
            for entry in load_json("config/test-registry.json")["tests"]
        }
        assisted = {
            "WS-03",
            "NAV-09",
            "MEDIA-07",
            "AUTH-24",
            "DEV-23",
            "EXT-06",
            "EXT-07",
            "SPLIT-26",
            "PERM-01",
            "PERM-02",
            "PERM-03",
            "RECOVERY-MAC-07",
        }
        for test_id in assisted:
            with self.subTest(test_id=test_id):
                self.assertEqual("ASSISTED_E2E", registry[test_id]["primaryClass"])
                self.assertIn(
                    "ASSISTED_E2E", registry[test_id]["requiredEvidenceClasses"]
                )
                self.assertNotIn("CU_E2E", registry[test_id]["requiredEvidenceClasses"])

    def test_required_documents_exist(self):
        required = {
            "README.md",
            "LICENSE",
            "CONTRIBUTING.md",
            "SECURITY.md",
            "docs/PRODUCT_PRINCIPLES.md",
            "docs/ARCHITECTURE.md",
            "docs/UPSTREAM.md",
            "docs/BUILDING.md",
            "docs/SECURITY.md",
            "docs/THREAT_MODEL.md",
            "docs/PRIVACY.md",
            "docs/NETWORK.md",
            "docs/EXTENSION_COMPATIBILITY.md",
            "docs/SYNC.md",
            "docs/HTTP_AUTH.md",
            "docs/spikes/HTTP_AUTH_FIXTURE.md",
            "docs/spikes/CLOUDKIT.md",
            "docs/UI_SYSTEM.md",
            "docs/SPLIT_VIEW.md",
            "docs/TESTING.md",
            "docs/RELEASING.md",
            "docs/LEGAL.md",
            "docs/PHASE0_FEASIBILITY.md",
            "schemas/e2e-result.schema.json",
            "config/version.json",
            "config/split-view.json",
            "config/gclient.py",
            "tools/chromium_dependencies.py",
            "tools/chromium_roll.py",
            "tools/chromium_roll_candidate.py",
            "tools/chromium_roll_discovery.py",
            "tools/chromium_roll_git.py",
            "tools/chromium_roll_hydration.py",
            "tools/chromium_roll_output.py",
            "tools/compose_overlay.py",
            "tools/verify_chromium_pin.py",
            "tools/check_dco.py",
            "tools/overlay_fingerprint.py",
            "tools/overlay_state.py",
            "tools/overlay_state_storage.py",
            "tools/verify_macos_entitlements.py",
            "scripts/run-chromium-hooks.sh",
            "scripts/restore-overlay.sh",
            "outputs/AhoiBrowser-Master-Zielprompt.md",
            "fixtures/http-auth/README.md",
            "fixtures/http-auth/fixture_server.py",
            "fixtures/http-auth/manage.py",
            "fixtures/http-auth/tests/test_http_auth_fixture.py",
            "spikes/cloudkit/Package.swift",
            "spikes/cloudkit/Sources/AhoiCloudKitSpike/AppleCloudKitAdapter.swift",
            "spikes/cloudkit/Sources/AhoiCloudKitSpike/SyncBoundary.swift",
        }
        missing = sorted(path for path in required if not (ROOT / path).is_file())
        self.assertEqual([], missing)

    def test_chromium_pin_is_concrete(self):
        # validate_config enforces format, Stable/Mac, the rollout policy
        # (staged-stable since 5 October 2026) and the official source.
        result = subprocess.run(
            ["python3", "-c", "import json,sys; sys.path.insert(0, 'tools');"
             "from verify_chromium_pin import validate_config;"
             "validate_config(json.load(open('config/chromium.json')))"],
            cwd=ROOT, capture_output=True, text=True, check=False)
        self.assertEqual(0, result.returncode, result.stderr)

    def test_product_version_has_apple_and_channel_components(self):
        version = load_json("config/version.json")
        self.assertRegex(version["marketingVersion"], r"^\d+(?:\.\d+){2}$")
        self.assertRegex(version["buildNumber"], r"^[1-9]\d*$")
        self.assertIn(version["channel"], {"nightly", "beta", "stable"})
        self.assertEqual(
            (ROOT / "VERSION").read_text(encoding="utf-8").strip(),
            version["displayVersion"],
        )

    def test_depot_tools_pin_is_concrete(self):
        pin = load_json("config/depot-tools.json")
        self.assertRegex(pin["commit"], r"^[0-9a-f]{40}$")
        self.assertTrue(pin["source"].startswith("https://chromium.googlesource.com/"))

    def test_depot_tools_bootstrap_is_explicit_absolute_and_reverified(self):
        bootstrap = (ROOT / "scripts/bootstrap-depot-tools.sh").read_text(encoding="utf-8")
        common = (ROOT / "scripts/lib/common.sh").read_text(encoding="utf-8")

        export_call = "ahoi_export_depot_tools_environment"
        ensure_call = '"${AHOI_DEPOT_TOOLS_DIR}/ensure_bootstrap"'
        enable_call = "ahoi_enable_depot_tools"
        self.assertLess(bootstrap.index(export_call), bootstrap.index(ensure_call))
        self.assertLess(bootstrap.index(ensure_call), bootstrap.index(enable_call))
        self.assertLess(bootstrap.index(enable_call), bootstrap.index("depot_tools ready"))
        self.assertIn('export DEPOT_TOOLS_DIR="${AHOI_DEPOT_TOOLS_DIR}"', common)
        self.assertIn('export DEPOT_TOOLS_UPDATE=0', common)
        self.assertIn("ahoi_require_depot_tools_python", common)

    def test_depot_tools_python_pointer_validation_fails_closed(self):
        def validate(work_root: pathlib.Path) -> subprocess.CompletedProcess[str]:
            environment = os.environ.copy()
            environment["AHOI_WORK_ROOT"] = str(work_root)
            return subprocess.run(
                [
                    "/bin/bash",
                    "-c",
                    'source "$1/scripts/lib/common.sh"; ahoi_require_depot_tools_python',
                    "ahoi-depot-tools-test",
                    str(ROOT),
                ],
                cwd=ROOT,
                env=environment,
                capture_output=True,
                text=True,
                check=False,
            )

        with tempfile.TemporaryDirectory() as temporary_directory:
            work_root = pathlib.Path(temporary_directory).resolve()
            depot_tools = work_root / "depot_tools"
            python_directory = depot_tools / "bootstrap-python" / "python3" / "bin"
            python_directory.mkdir(parents=True)
            python_binary = python_directory / "python3"
            python_binary.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
            python_binary.chmod(0o755)
            pointer = depot_tools / "python3_bin_reldir.txt"

            missing = validate(work_root)
            self.assertNotEqual(0, missing.returncode)
            self.assertIn("missing regular bootstrap pointer", missing.stderr)

            pointer.write_text("bootstrap-python/python3/bin", encoding="utf-8")
            valid = validate(work_root)
            self.assertEqual(0, valid.returncode, valid.stderr)

            python_binary.chmod(0o644)
            non_executable = validate(work_root)
            self.assertNotEqual(0, non_executable.returncode)
            self.assertIn("bootstrap Python is not executable", non_executable.stderr)
            python_binary.chmod(0o755)

            pointer.write_text(str(python_directory), encoding="utf-8")
            absolute = validate(work_root)
            self.assertNotEqual(0, absolute.returncode)
            self.assertIn("bootstrap pointer must be relative", absolute.stderr)

            outside_python = work_root / "outside" / "python3"
            outside_python.parent.mkdir()
            outside_python.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
            outside_python.chmod(0o755)
            pointer.write_text("../outside", encoding="utf-8")
            traversal = validate(work_root)
            self.assertNotEqual(0, traversal.returncode)
            self.assertIn("bootstrap Python must resolve inside depot_tools", traversal.stderr)

            pointer.write_text("missing/python3/bin", encoding="utf-8")
            missing_binary = validate(work_root)
            self.assertNotEqual(0, missing_binary.returncode)
            self.assertIn("bootstrap Python must resolve inside depot_tools", missing_binary.stderr)

    def test_foundation_python_version_is_explicit(self):
        toolchain = load_json("config/toolchain.json")
        self.assertRegex(toolchain["python"]["minimumVersion"], r"^\d+\.\d+$")
        host_check = (ROOT / "scripts/check-host.sh").read_text(encoding="utf-8")
        self.assertIn("python.minimumVersion", host_check)
        self.assertIn('df -P "${work_parent}"', host_check)
        self.assertIn('diskutil info "${work_device}"', host_check)

    def test_evidence_schema_uses_strict_statuses_and_installed_bundle(self):
        schema = load_json("schemas/e2e-result.schema.json")
        statuses = load_json("config/test-statuses.json")["allowed"]
        self.assertEqual(statuses, schema["properties"]["status"]["enum"])
        serialized = json.dumps(schema)
        self.assertEqual(2, schema["properties"]["schemaVersion"]["const"])
        self.assertIn("/Applications/AhoiBrowser.app", serialized)
        self.assertIn("notarizationVerified", serialized)
        self.assertIn("hardenedRuntimeVerified", serialized)
        self.assertIn("executedBy", schema["required"])
        self.assertIn("requirement", schema["required"])
        self.assertIn("source", schema["required"])
        self.assertIn("BLOCKED_ENTITLEMENT", serialized)
        validator = (ROOT / "tools/evidence.py").read_text(encoding="utf-8")
        self.assertIn("testClass does not match registry", validator)
        self.assertIn('"xcrun", "stapler", "validate"', validator)
        release_gate = load_json("config/release-evidence.json")
        self.assertEqual(1, release_gate["schemaVersion"])
        self.assertIs(False, release_gate["releasePassEnabled"])
        self.assertEqual(
            {
                "build-provenance",
                "signed-package-provenance",
                "notarization-receipt",
                "installed-bundle-binding",
            },
            set(release_gate["requiredChain"]),
        )
        self.assertIn("release_evidence_chain_ready", validator)

    def test_sync_never_contains_secrets(self):
        policy = load_json("config/sync-policy.json")
        required_denials = {
            "cookies",
            "passwords",
            "autofill",
            "siteData",
            "cache",
            "permissions",
            "extensionStorage",
            "incognito",
            "keychainSecrets",
            "secretHeaders",
            "httpAuthSecrets",
            # e7abcff (unified sync format three) syncs logical split groups
            # but never native split handles, geometry, focus or website
            # session state; the blanket "splitTopology" denial was retired.
            "nativeSplitHandles",
            "windowGeometry",
            "liveFocus",
            "websiteSessionState",
        }
        self.assertTrue(required_denials.issubset(policy["neverSync"]))
        self.assertIn("logicalSplitGroups", policy["sync"])
        self.assertTrue(set(policy["sync"]).isdisjoint(policy["neverSync"]))

    def test_theme_and_shortcut_contract(self):
        theme = load_json("config/theme.json")
        self.assertEqual(["system", "light", "dark"], theme["appearances"])
        self.assertTrue(theme["workspaceAccentOverride"])
        self.assertTrue(theme["glass"]["reducedTransparencyFallback"])
        self.assertTrue(theme["glass"]["neverRequiredForLayout"])
        self.assertGreaterEqual(theme["accessibility"]["minimumTextContrast"], 4.5)
        shortcuts = load_json("config/shortcuts.json")
        self.assertEqual("Command+L", shortcuts["commands"]["focusCommandBar"])
        self.assertEqual("Command+T", shortcuts["commands"]["newTemporaryTab"])
        self.assertEqual("Option+Space", shortcuts["commands"]["quickWindow"])
        self.assertEqual("g ", shortcuts["commandPrefixes"]["googleSearch"])

    def test_split_view_contract_is_bounded_native_and_release_critical(self):
        contract = load_json("config/split-view.json")
        self.assertEqual(1, contract["schemaVersion"])
        self.assertEqual(2, contract["minimumPanes"])
        self.assertEqual(4, contract["maximumPanes"])
        self.assertEqual(
            {
                "two-columns",
                "two-rows",
                "three-columns",
                "three-rows",
                "four-grid",
                "main-left",
                "main-right",
                "main-top",
                "main-bottom",
            },
            set(contract["layouts"]),
        )
        self.assertTrue(contract["dragAndDrop"]["pageRowBeforeAfterReorders"])
        self.assertTrue(contract["dragAndDrop"]["folderCenterNests"])
        self.assertTrue(contract["dragAndDrop"]["pageRowCenterCreatesSplit"])
        self.assertTrue(contract["dragAndDrop"]["cancelIsAtomic"])
        self.assertEqual(
            "add-as-four-grid-with-visible-preview",
            contract["dragAndDrop"]["fourthPanePolicy"],
        )
        self.assertEqual(
            "reject-with-visible-explanation",
            contract["dragAndDrop"]["fifthPanePolicy"],
        )
        self.assertTrue(contract["dragAndDrop"]["sidebarMirrorsContentLayout"])
        self.assertFalse(contract["dragAndDrop"]["normalIncognitoMixing"])
        self.assertTrue(contract["persistence"]["normalWindowWorkspaceSession"])
        self.assertFalse(contract["persistence"]["incognito"])
        # The September product decision permits logical split sync. Runtime
        # handles/focus/site state remain local, and this contract is not consent.
        self.assertTrue(contract["persistence"]["cloudSync"])
        self.assertEqual(
            "logical-normal-split-metadata",
            contract["persistence"]["cloudSyncScope"],
        )
        self.assertEqual(
            "config/sync-format.json",
            contract["persistence"]["syncFormatContract"],
        )
        policy = load_json("config/sync-policy.json")
        self.assertIn("logicalSplitGroups", policy["sync"])
        self.assertFalse(policy["enabledByDefault"])
        local_state = set(contract["persistence"]["deviceLocalState"])
        self.assertEqual(
            {"nativeSplitHandles", "windowGeometry", "liveFocus", "websiteSessionState"},
            local_state,
        )
        self.assertTrue(local_state.issubset(policy["neverSync"]))
        wire = load_json(contract["persistence"]["syncFormatContract"])
        split_record = next(r for r in wire["records"] if r["dataClass"] == "splitGroup")
        self.assertEqual(3, split_record["wireModelVersion"])
        self.assertEqual(
            {"workspace_id", "topology", "ratios", "tombstone"},
            set(split_record["fieldGroups"]),
        )
        self.assertTrue(contract["security"]["oneActivePane"])
        self.assertTrue(contract["security"]["activePaneIndicatorRequired"])
        self.assertTrue(contract["security"]["originIndicatorForEveryPane"])
        self.assertTrue(contract["security"]["siteIsolationPreserved"])

        spec = (ROOT / "docs/SPLIT_VIEW.md").read_text(encoding="utf-8")
        architecture = (ROOT / "docs/ARCHITECTURE.md").read_text(encoding="utf-8")
        ui_system = (ROOT / "docs/UI_SYSTEM.md").read_text(encoding="utf-8")
        for required in (
            "TabStripModel",
            "SplitTabCollection",
            "MultiContentsView",
            "ContentsContainerView",
            "SessionService",
            "exactly two, three, or four",
            "OffTheRecordProfile",
            "DevTools",
            "Picture in Picture",
        ):
            self.assertIn(required, spec)
        self.assertIn("SplitViewService", architecture)
        self.assertIn("parallel Ahoi-specific pane controller is prohibited", architecture)
        self.assertIn("page creates a real split", ui_system)
        self.assertIn("fifth pane is rejected visibly", ui_system)

        split_tests = [
            entry
            for entry in load_json("config/test-registry.json")["tests"]
            if entry["suite"] == "SPLIT"
        ]
        # 7c33562 registered SPLIT-01..39 plus SPLIT-06A (drag lifecycle).
        self.assertEqual(40, len(split_tests))
        self.assertIn("SPLIT-06A", {entry["id"] for entry in split_tests})
        self.assertEqual(
            {"SPLIT-01", "SPLIT-02", "SPLIT-03", "SPLIT-04", "SPLIT-36"},
            {
                entry["id"]
                for entry in split_tests
                if entry["primaryClass"] == "INTEGRATION"
            },
        )
        self.assertEqual(
            {"SPLIT-26"},
            {
                entry["id"]
                for entry in split_tests[4:]
                if entry["primaryClass"] == "ASSISTED_E2E"
            },
        )
        self.assertTrue(
            all(
                entry["primaryClass"] in {
                    "INTEGRATION",
                    "CU_E2E",
                    "ASSISTED_E2E",
                }
                for entry in split_tests[4:]
            )
        )

    def test_only_pass_is_release_success(self):
        statuses = load_json("config/test-statuses.json")
        self.assertEqual(["PASS"], statuses["releaseSuccess"])
        self.assertIn("NOT_RUN", statuses["allowed"])
        self.assertIn("BLOCKED_ENTITLEMENT", statuses["allowed"])

    def test_external_feature_and_static_bootstrap_defaults(self):
        gates = load_json("config/feature-gates.json")["gates"]
        for name in ("widevine", "crashUpload"):
            with self.subTest(name=name):
                self.assertFalse(gates[name]["default"])
        # User decision of 12 November 2026 (ADR 0014): H.264/AAC are compiled
        # into the Ahoi profiles; publication stays behind the legal review.
        self.assertTrue(gates["proprietaryCodecs"]["default"])
        self.assertEqual(
            [
                "ahoi-dev",
                "ahoi-full-dev",
                "ahoi-release",
                "ahoi-full-release",
            ],
            gates["proprietaryCodecs"]["enabledBuildProfiles"],
        )
        self.assertEqual(
            ["legal-review", "distribution-review", "runtime-e2e"],
            gates["proprietaryCodecs"]["requires"],
        )
        self.assertTrue(gates["selectiveUboClassicMv2"]["default"])
        self.assertEqual(
            [
                "ahoi-dev",
                "ahoi-full-dev",
                "ahoi-release",
                "ahoi-full-release",
            ],
            gates["selectiveUboClassicMv2"]["enabledBuildProfiles"],
        )
        self.assertEqual(
            [
                "signed-browser-static-bootstrap",
                "package-and-key-hash",
                "normal-permission-prompt",
                "runtime-e2e",
            ],
            gates["selectiveUboClassicMv2"]["requires"],
        )
        external = {entry["id"]: entry for entry in load_json("config/external-gates.json")["gates"]}
        self.assertEqual("blocked-entitlement", external["widevine-mla"]["state"])
        self.assertEqual("blocked-legal-review", external["proprietary-codecs"]["state"])
        self.assertEqual("product-legal", external["proprietary-codecs"]["owner"])
        self.assertIn(
            "before public binaries", external["proprietary-codecs"]["condition"]
        )
        self.assertTrue(
            {
                "chrome-web-store",
                "google-api-services",
                "safe-browsing-service",
                "onepassword-additional-browser",
                "ubo-catalog-hosting-and-signing",
                "ubo-official-github-release-bootstrap-provenance",
                "ubo-redistribution",
            }.issubset(external)
        )

    def test_build_profiles_preserve_security(self):
        forbidden = ("--no-sandbox", "--ignore-certificate-errors", "site_isolation=false")
        for path in (ROOT / "config/build").glob("*.gn"):
            content = path.read_text(encoding="utf-8")
            with self.subTest(path=path.name):
                self.assertIn('target_cpu = "arm64"', content)
                self.assertIn('target_os = "mac"', content)
                self.assertFalse(any(item in content for item in forbidden))
        release = (ROOT / "config/build/ahoi-release.gn").read_text(encoding="utf-8")
        self.assertIn("is_component_build = false", release)
        self.assertIn("is_official_build = true", release)
        self.assertIn('branding_file_path = "//ahoi/branding/BRANDING"', release)
        self.assertIn('branding_path_component = "chromium"', release)
        build = ROOT / "config/build"
        public = build / "ahoi-public-release.gn"
        for profile in ("ahoi-dev.gn", "ahoi-full-dev.gn", "ahoi-release.gn", "ahoi-full-release.gn"):
            with self.subTest(profile=profile):
                content = (build / profile).read_text(encoding="utf-8")
                open_only = public.is_file() and profile == "ahoi-release.gn"
                enabled = "false" if open_only else "true"
                branding = "Chromium" if open_only else "Chrome"
                expected = {"proprietary_codecs": enabled, "ffmpeg_branding": f'"{branding}"',
                            "enable_ahoi_ubo_classic": enabled}
                if open_only:
                    self.assertEqual(public.read_text(encoding="utf-8"), content)
                    expected["enable_widevine"] = "false"
                for key, value in expected.items():
                    self.assertEqual([value], re.findall(rf"^[ \t]*{key} *= *(.+)$", content, re.M))
        # The unmodified upstream control keeps the Chromium codec defaults.
        upstream = (ROOT / "config/build/upstream-release.gn").read_text(
            encoding="utf-8"
        ).splitlines()
        self.assertEqual(1, upstream.count("proprietary_codecs = false"))
        self.assertEqual(1, upstream.count('ffmpeg_branding = "Chromium"'))
        branding = (ROOT / "overlay/chromium/src/ahoi/branding/BRANDING").read_text(encoding="utf-8")
        self.assertIn("PRODUCT_FULLNAME=AhoiBrowser", branding)
        self.assertIn("MAC_BUNDLE_ID=app.ahoibrowser.AhoiBrowser", branding)
        self.assertNotIn("Google Chrome", branding)

    def test_patch_series_references_existing_files(self):
        series = ROOT / "patches/chromium/series"
        for raw in series.read_text(encoding="utf-8").splitlines():
            entry = raw.strip()
            if not entry or entry.startswith("#"):
                continue
            self.assertTrue((series.parent / entry).is_file(), entry)

    def test_ahoi_shortcuts_remain_extension_compatible_fallthroughs(self):
        patch = (
            ROOT
            / "patches/chromium/0026-ahoi-extension-accelerator-compatibility.patch"
        ).read_text(encoding="utf-8")
        added_lines = "\n".join(
            line[1:]
            for line in patch.splitlines()
            if line.startswith("+") and not line.startswith("+++")
        )
        self.assertIn("kAhoiFallthroughPriority =", added_lines)
        self.assertIn("ui::AcceleratorManager::kNormalPriority", added_lines)
        self.assertNotIn("kHighPriority", added_lines)
        self.assertGreaterEqual(added_lines.count("kAhoiFallthroughPriority"), 13)

    def test_installed_app_verifier_targets_only_ahoibrowser(self):
        verifier = (ROOT / "scripts/verify-installed-app.sh").read_text(encoding="utf-8")
        self.assertIn('/Applications/AhoiBrowser.app', verifier)
        self.assertIn("codesign --verify --deep --strict", verifier)
        self.assertIn("spctl --assess", verifier)
        self.assertIn("stapler validate", verifier)
        self.assertIn("get-task-allow", verifier)
        self.assertIn("AHOI_TEAM_ID", verifier)
        self.assertIn("AHOI_CODESIGN_IDENTITY", verifier)
        self.assertIn("TeamIdentifier", verifier)
        self.assertIn("Hardened Runtime", verifier)
        self.assertIn('AhoiBuildProfile=release', verifier)
        self.assertIn("verify_macos_entitlements.py", verifier)
        self.assertNotIn("|| true", verifier)
        self.assertIn('find "${app_path}" -type f -print0', verifier)
        self.assertNotIn("-perm -111", verifier)
        self.assertIn('lipo -archs "${candidate}"', verifier)
        self.assertIn('architectures}" = "arm64"', verifier)

    def test_branded_build_never_accepts_chromium_as_product_output(self):
        builder = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        self.assertIn('app_path="${out_dir}/AhoiBrowser.app"', builder)
        self.assertNotIn('app_path="${out_dir}/Chromium.app"', builder)
        self.assertIn("branded AhoiBrowser.app was not produced", builder)
        self.assertIn("stamp-built-app.sh", builder)
        self.assertIn("build_provenance.py", builder)

    def test_component_development_bundle_is_staged_portably(self):
        builder = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        stager = (ROOT / "scripts/stage-component-runtime.sh").read_text(
            encoding="utf-8"
        )
        verifier = (ROOT / "scripts/verify-built-app.sh").read_text(
            encoding="utf-8"
        )
        self.assertIn("stage-component-runtime.sh", builder)
        self.assertIn("sign-development-app.sh", builder)
        self.assertLess(
            builder.index("stage-component-runtime.sh"),
            builder.index("stamp-built-app.sh"),
        )
        self.assertLess(
            builder.index("stamp-built-app.sh"),
            builder.index("sign-development-app.sh"),
        )
        self.assertLess(
            builder.index("sign-development-app.sh"),
            builder.index("verify-built-app.sh"),
        )
        self.assertIn("is_component_build = true", stager)
        self.assertIn("AhoiBrowser Framework.framework", stager)
        self.assertIn("ditto", stager)
        self.assertIn(".ahoi-framework-stage.", stager)
        self.assertIn("previous.framework", stager)
        self.assertIn("staged component framework file differs", stager)
        self.assertIn("staged component framework symlink differs", stager)
        self.assertIn("libc++_chrome.dylib", stager)
        self.assertIn("ahoi-component-runtime.sha256", stager)
        self.assertIn("ahoi-component-framework-resources.sha256", stager)
        self.assertIn("libc++_chrome.dylib", verifier)
        self.assertIn("shasum -a 256 -s -c", verifier)
        self.assertIn("ahoi-component-framework-resources.sha256", verifier)
        signer = (ROOT / "scripts/sign-development-app.sh").read_text(
            encoding="utf-8"
        )
        self.assertIn("AhoiBuildProfile", signer)
        # 00a9c3a widened the allowlist to both development profiles; any
        # other (release) profile is still rejected.
        self.assertIn(
            'case "${build_profile}" in\n'
            "  dev|full-dev) ;;\n"
            '  *) ahoi_die "development signing is restricted to development profiles" ;;\n'
            "esac",
            signer,
        )
        self.assertIn("tools/development_signing.py", signer)
        self.assertIn("--preserve-metadata=entitlements", signer)
        self.assertIn("designated => cdhash", signer)
        self.assertNotIn("Developer ID Application", signer)
        self.assertIn("codesign --verify --deep --strict", signer)

    def test_component_stager_replaces_stale_framework_atomically(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            work_root = pathlib.Path(temporary_directory) / "work"
            chromium_src = work_root / "chromium" / "src"
            out_dir = chromium_src / "out" / "AhoiDev"
            app_path = out_dir / "AhoiBrowser.app"
            runtime_dir = app_path / "Contents" / "Frameworks"
            app_resources = app_path / "Contents" / "Resources"
            source_framework = out_dir / "AhoiBrowser Framework.framework"
            destination_framework = runtime_dir / "AhoiBrowser Framework.framework"
            source_version = source_framework / "Versions" / "1.0"

            (chromium_src / "buildtools" / "mac").mkdir(parents=True)
            fake_gn = chromium_src / "buildtools" / "mac" / "gn"
            fake_gn.write_text(
                "#!/bin/sh\nprintf 'is_component_build = true\\n'\n",
                encoding="utf-8",
            )
            fake_gn.chmod(0o755)

            (source_version / "Resources" / "en.lproj").mkdir(parents=True)
            (source_version / "Helpers").mkdir()
            framework_binary = source_version / "AhoiBrowser Framework"
            framework_binary.write_bytes(b"current-framework-binary")
            framework_binary.chmod(0o755)
            source_locale = source_version / "Resources" / "en.lproj" / "locale.pak"
            source_locale.write_bytes(b"current-locale-pack")
            (source_framework / "Versions" / "Current").symlink_to("1.0")
            (source_framework / "Resources").symlink_to(
                "Versions/Current/Resources"
            )
            (source_framework / "Helpers").symlink_to("Versions/Current/Helpers")
            (source_framework / "AhoiBrowser Framework").symlink_to(
                "Versions/Current/AhoiBrowser Framework"
            )

            destination_framework.mkdir(parents=True)
            (destination_framework / "stale-resource.txt").write_text(
                "must disappear", encoding="utf-8"
            )
            app_resources.mkdir(parents=True)
            (out_dir / "libc++_chrome.dylib").write_bytes(b"runtime")

            environment = os.environ.copy()
            environment["AHOI_WORK_ROOT"] = str(work_root)
            subprocess.run(
                [
                    str(ROOT / "scripts" / "stage-component-runtime.sh"),
                    str(out_dir),
                    str(app_path),
                ],
                cwd=ROOT,
                env=environment,
                check=True,
                capture_output=True,
                text=True,
            )

            destination_locale = (
                destination_framework
                / "Versions"
                / "1.0"
                / "Resources"
                / "en.lproj"
                / "locale.pak"
            )
            self.assertEqual(source_locale.read_bytes(), destination_locale.read_bytes())
            self.assertFalse((destination_framework / "stale-resource.txt").exists())
            self.assertEqual(
                "1.0", os.readlink(destination_framework / "Versions" / "Current")
            )
            framework_manifest = (
                app_resources / "ahoi-component-framework-resources.sha256"
            )
            self.assertIn("locale.pak", framework_manifest.read_text(encoding="utf-8"))
            subprocess.run(
                ["shasum", "-a", "256", "-s", "-c", str(framework_manifest)],
                cwd=destination_framework,
                check=True,
                capture_output=True,
                text=True,
            )
            self.assertEqual(
                b"runtime", (runtime_dir / "libc++_chrome.dylib").read_bytes()
            )

    def test_http_auth_fixture_is_loopback_only_and_honest_about_scope(self):
        server = (ROOT / "fixtures/http-auth/fixture_server.py").read_text(
            encoding="utf-8"
        )
        fixture_docs = (ROOT / "docs/spikes/HTTP_AUTH_FIXTURE.md").read_text(
            encoding="utf-8"
        )
        self.assertIn('LOOPBACK_HOST = "127.0.0.1"', server)
        self.assertIn('"authorization": "[REDACTED]"', server)
        self.assertIn("The fixture closes no release gate on its own", fixture_docs)
        self.assertIn("AUTH-27", fixture_docs)

    def test_cloudkit_spike_uses_native_encrypted_values_and_denies_secrets(self):
        adapter = (
            ROOT
            / "spikes/cloudkit/Sources/AhoiCloudKitSpike/AppleCloudKitAdapter.swift"
        ).read_text(encoding="utf-8")
        boundary = (
            ROOT / "spikes/cloudkit/Sources/AhoiCloudKitSpike/SyncBoundary.swift"
        ).read_text(encoding="utf-8")
        spike_docs = (ROOT / "docs/spikes/CLOUDKIT.md").read_text(encoding="utf-8")
        self.assertIn("encryptedValues", adapter)
        for denied_case in (
            ".cookie",
            ".password",
            ".incognito",
            ".keychainSecret",
            ".headerSecret",
            ".httpAuthSecret",
        ):
            self.assertIn(denied_case, boundary)
        self.assertIn("Kein behaupteter CloudKit-Roundtrip", spike_docs)

    def test_extension_phase_zero_controls_are_narrow_and_honest(self):
        mv3 = load_json("fixtures/extensions/mv3-smoke/manifest.json")
        denied_mv2 = load_json(
            "fixtures/extensions/mv2-denied-control/manifest.json"
        )
        self.assertEqual(3, mv3["manifest_version"])
        self.assertEqual({"storage", "tabs"}, set(mv3["permissions"]))
        self.assertNotIn("host_permissions", mv3)
        self.assertEqual(2, denied_mv2["manifest_version"])
        denied_docs = (
            ROOT / "fixtures/extensions/mv2-denied-control/README.md"
        ).read_text(encoding="utf-8")
        self.assertIn("must reject", denied_docs)


if __name__ == "__main__":
    unittest.main()
