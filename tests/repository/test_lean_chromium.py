import hashlib
import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock


ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import measure_lean_bundles  # noqa: E402
import lean_bundle_common  # noqa: E402


def load_json(relative: str):
    return json.loads((ROOT / relative).read_text(encoding="utf-8"))


def sha256(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def effective_lines(path: pathlib.Path) -> list:
    return [
        line
        for line in path.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    ]


class LeanChromiumContractTests(unittest.TestCase):
    def test_full_profiles_are_the_pre_wave_one_baselines_plus_h264(self):
        matrix = load_json("config/lean-chromium-components.json")
        contract = matrix["fullBaselineContract"]
        allowed_delta = contract["allowedLeanDelta"]
        expected = {
            profile["argsPath"]: profile["expectedGnArgsSha256"]
            for profile in matrix["profiles"]
        }
        # `preWave1ArgsSha256` is the historical wave-1 baseline (full profiles
        # with uBO Classic since 75e20c1) and stays recorded as such. Since the
        # H.264/AAC decision of 12 November 2026 (ADR 0014) the full profiles
        # differ from it by exactly the codec block below: reverting that block
        # reproduces the baseline bytes, and `expectedGnArgsSha256` pins the
        # current ones.
        pairs = (
            (
                "ahoi-dev.gn",
                "ahoi-full-dev.gn",
                "development",
                "e777f03b6b399dbfd20d686b72d60a6270fa0e2e63a16fdb7f88c8a9eeba6739",
            ),
            (
                "ahoi-release.gn",
                "ahoi-full-release.gn",
                "release",
                "31e26e961823603220792329db5f16cc1c4453dfcb318b2a5ca925af16203c0d",
            ),
        )
        # gn gen normalizes args.gn with a blank line before a comment block,
        # so the profiles carry it and the generated args stay byte-equal.
        codec_block = (
            "\n"
            "# H.264/AAC playback (user decision 12 November 2026, ADR 0014). Public\n"
            "# distribution stays gated on the `proprietary-codecs` legal review in\n"
            "# config/external-gates.json. Widevine is a separate decision"
            " and stays off.\n"
            "proprietary_codecs = true\n"
            'ffmpeg_branding = "Chrome"\n'
        )
        pre_codec_block = 'proprietary_codecs = false\nffmpeg_branding = "Chromium"\n'
        for lean_name, full_name, contract_key, pre_wave_one_hash in pairs:
            lean = ROOT / "config/build" / lean_name
            full = ROOT / "config/build" / full_name
            with self.subTest(profile=lean_name):
                self.assertEqual(
                    pre_wave_one_hash, contract[contract_key]["preWave1ArgsSha256"]
                )
                self.assertEqual(
                    expected[f"config/build/{full_name}"], sha256(full)
                )
                full_text = full.read_text(encoding="utf-8")
                self.assertEqual(1, full_text.count(codec_block))
                reverted = full_text.replace(codec_block, pre_codec_block)
                self.assertEqual(
                    pre_wave_one_hash,
                    hashlib.sha256(reverted.encode("utf-8")).hexdigest(),
                )
                # The lean profile is the full one plus the allowed delta as
                # one block; comments and blank lines carry no build input.
                lean_lines = effective_lines(lean)
                starts = [
                    i
                    for i in range(len(lean_lines) - len(allowed_delta) + 1)
                    if lean_lines[i : i + len(allowed_delta)] == allowed_delta
                ]
                self.assertEqual(1, len(starts))
                start = starts[0]
                self.assertEqual(
                    effective_lines(full),
                    lean_lines[:start] + lean_lines[start + len(allowed_delta) :],
                )

    def test_wave_one_has_exactly_two_active_exclusions(self):
        matrix = load_json("config/lean-chromium-components.json")
        self.assertEqual(
            ["compose", "pdf-save-to-drive"], matrix["scope"]["activeExclusions"]
        )
        decisions = {
            component["id"]: component["decision"]
            for component in matrix["components"]
        }
        self.assertEqual(
            {
                "lens-desktop",
                "compose",
                "structured-metrics",
                "pdf-save-to-drive",
                "legacy-platform-apps",
                "legacy-hosted-apps",
            },
            set(decisions),
        )
        self.assertEqual(
            {"compose", "pdf-save-to-drive"},
            {
                component_id
                for component_id, decision in decisions.items()
                if decision == "exclude-from-lean-profiles"
            },
        )
        for profile_name in ("ahoi-dev.gn", "ahoi-release.gn"):
            profile = (ROOT / "config/build" / profile_name).read_text(
                encoding="utf-8"
            )
            self.assertEqual(1, profile.count("enable_compose = false"))
            self.assertEqual(1, profile.count("enable_pdf_save_to_drive = false"))
            for protected_arg in (
                "enable_extensions",
                "enable_pdf =",
                "enable_printing",
                "safe_browsing_mode",
            ):
                self.assertNotIn(protected_arg, profile)

    def test_matrix_test_ids_resolve_to_the_registry(self):
        matrix = load_json("config/lean-chromium-components.json")
        registry = load_json("config/test-registry.json")
        known_test_ids = {entry["id"] for entry in registry["tests"]}
        referenced = set(matrix["verificationPolicy"]["testIds"])
        referenced.update(matrix["rollPolicy"]["testIds"])
        for capability in matrix["protectedCapabilities"]:
            referenced.update(capability["testIds"])
        for component in matrix["components"]:
            referenced.update(component["testIds"])
        self.assertTrue(referenced)
        self.assertEqual(set(), referenced - known_test_ids)

    def test_measurement_manifest_binds_profile_hashes_and_matrix_pin(self):
        matrix = load_json("config/lean-chromium-components.json")
        manifest = load_json("config/lean-bundle-measurement.json")
        expected_receipts = {
            "upstream-control": (
                "chromium/src/out/AhoiUpstreamRelease/args.gn",
                "artifacts/build/upstream-build.json",
                "unmodified-upstream-control",
            ),
            "ahoi-full-release": (
                "chromium/src/out/AhoiFullRelease/args.gn",
                "artifacts/build/ahoi-full-release-build.json",
                "ahoi-full-release",
            ),
            "ahoi-release": (
                "chromium/src/out/AhoiRelease/args.gn",
                "artifacts/build/ahoi-release-build.json",
                "ahoi-release",
            ),
        }
        self.assertEqual(matrix["chromium"], manifest["chromium"])
        pin = load_json("config/chromium.json")
        self.assertEqual(
            {key: pin[key] for key in ("milestone", "version", "commit")},
            matrix["chromium"],
        )
        for profile in matrix["profiles"]:
            self.assertEqual(
                sha256(ROOT / profile["argsPath"]), profile["expectedGnArgsSha256"]
            )
        self.assertEqual(
            set(expected_receipts),
            {profile["id"] for profile in manifest["profiles"]},
        )
        for profile in manifest["profiles"]:
            with self.subTest(profile=profile["id"]):
                self.assertEqual(
                    expected_receipts[profile["id"]],
                    (
                        profile["generatedArgsPath"],
                        profile["receiptPath"],
                        profile["expectedReceiptKind"],
                    ),
                )
                self.assertEqual(
                    profile["expectedArgsSha256"],
                    sha256(ROOT / profile["argsPath"]),
                )
        self.assertEqual(
            {
                "passWhen": "all-comparisons-pass",
                "otherwise": "product-decision-required",
                "testIds": ["LEAN-06"],
            },
            manifest["gate"],
        )
        measure_lean_bundles.validate_manifest(manifest)

        swapped = json.loads(json.dumps(manifest))
        swapped["profiles"][0]["bundlePath"] = swapped["profiles"][1]["bundlePath"]
        with self.assertRaises(SystemExit):
            measure_lean_bundles.validate_manifest(swapped)

        for field, invalid_value in (
            ("passWhen", "any-comparison-passes"),
            ("otherwise", "warn-only"),
        ):
            invalid = json.loads(json.dumps(manifest))
            invalid["gate"][field] = invalid_value
            with self.subTest(field=field), self.assertRaises(SystemExit):
                measure_lean_bundles.validate_manifest(invalid)

    def test_internal_output_resolution_matches_profile_receipt_paths(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-lean-outputs-") as directory:
            root = pathlib.Path(directory).resolve()
            work = root / "work"
            output = root / "internal-output"
            output.mkdir()
            release = output / "AhoiRelease"
            release.mkdir()
            app = release / "AhoiBrowser.app"
            app.mkdir()
            args = release / "args.gn"
            args.write_text("is_debug = false\n")
            with mock.patch.dict("os.environ", {"AHOI_CHROMIUM_OUT_ROOT": str(output)}):
                self.assertEqual(
                    app,
                    lean_bundle_common.resolve_output_artifact(
                        work, "chromium/src/out/AhoiRelease/AhoiBrowser.app",
                        "bundlePath", kind="directory",
                    ),
                )
                self.assertEqual(
                    "<chromium-out>/AhoiRelease/args.gn",
                    lean_bundle_common.provenance_logical_path(args, work),
                )
                for invalid in ("other/AhoiRelease/args.gn",
                                "chromium/src/out/Unknown/args.gn",
                                "chromium/src/out/AhoiRelease/../args.gn"):
                    with self.subTest(path=invalid), self.assertRaises(SystemExit):
                        lean_bundle_common.resolve_output_artifact(
                            work, invalid, "generatedArgsPath", kind="file"
                        )
                link = release / "redirect.gn"
                link.symlink_to(args)
                with self.assertRaises(SystemExit):
                    lean_bundle_common.resolve_output_artifact(
                        work, "chromium/src/out/AhoiRelease/redirect.gn",
                        "generatedArgsPath", kind="file",
                    )

    def test_roll_checks_cover_every_m152_feature_reference(self):
        matrix = load_json("config/lean-chromium-components.json")
        components = {
            component["id"]: component for component in matrix["components"]
        }
        expected_paths = {
            "compose": {
                "build/config/android/internal_rules.gni",
                "chrome/browser/BUILD.gn",
                "chrome/browser/compose/BUILD.gn",
                "chrome/browser/glic/BUILD.gn",
                "chrome/browser/renderer_context_menu/BUILD.gn",
                "chrome/browser/resources/BUILD.gn",
                "chrome/browser/ui/BUILD.gn",
                "chrome/browser/ui/android/bricks/internal/BUILD.gn",
                "chrome/browser/ui/autofill/BUILD.gn",
                "chrome/browser/ui/webui/BUILD.gn",
                "chrome/browser/ui/webui/compose/BUILD.gn",
                "chrome/browser/ui/webui/settings/BUILD.gn",
                "chrome/chrome_paks.gni",
                "chrome/common/features.gni",
                "chrome/test/BUILD.gn",
                "chrome/test/data/webui/BUILD.gn",
                "components/BUILD.gn",
                "components/compose/BUILD.gn",
                "components/compose/features.gni",
                "components/segmentation_platform/embedder/default_model/BUILD.gn",
            },
            "pdf-save-to-drive": {
                "chrome/browser/extensions/api/pdf_viewer_private/BUILD.gn",
                "chrome/browser/resources/pdf/BUILD.gn",
                "chrome/browser/save_to_drive/BUILD.gn",
                "chrome/browser/ui/BUILD.gn",
                "chrome/browser/ui/hats/BUILD.gn",
                "chrome/browser/ui/save_to_drive/BUILD.gn",
                "chrome/browser/ui/views/save_to_drive/BUILD.gn",
                "chrome/common/BUILD.gn",
                "chrome/common/features.gni",
                "chrome/test/BUILD.gn",
                "chrome/test/data/pdf/BUILD.gn",
                "components/strings/BUILD.gn",
                "pdf/BUILD.gn",
                "pdf/features.gni",
                "pdf/mojom/BUILD.gn",
            },
        }
        for component_id, expected in expected_paths.items():
            roll_check = components[component_id]["rollCheck"]
            actual = set(roll_check["declarations"])
            actual.update(roll_check["guardPaths"])
            actual.update(roll_check["assertionPaths"])
            if "buildflagPath" in roll_check:
                actual.add(roll_check["buildflagPath"])
            with self.subTest(component=component_id):
                self.assertEqual(expected, actual)

    def test_measurement_fails_closed_on_provenance_and_size_gate(self):
        # The measurement spans the tool and its two helper modules.
        source = "\n".join(
            (ROOT / "tools" / name).read_text(encoding="utf-8")
            for name in (
                "measure_lean_bundles.py",
                "lean_bundle_common.py",
                "lean_bundle_provenance.py",
            )
        )
        for marker in (
            'receipt.get("schemaVersion") != 2',
            "actual_bundle_sha256 = bundle_hash(bundle)",
            'source.get("repositoryDirty") is not False',
            'source.get("repositoryCommit") != repository_commit',
            'source.get("chromiumDepsSha256") != expected_deps_sha256',
            'raise SystemExit("current Chromium checkout differs from the pin")',
            'raise SystemExit("current depot_tools checkout differs from the pin")',
            'raise SystemExit("current Chromium .gclient differs from the '
            'canonical config")',
            "if toolchain != expected_toolchain",
            "if build_tools != expected_build_tools",
            '("overlayFingerprint", "checkoutDeltaFingerprint")',
            '"sha256": sha256_file(receipt_path)',
        ):
            with self.subTest(marker=marker):
                self.assertIn(marker, source)
        report_write = source.index("atomic_write_json(output_path.resolve(), report)")
        gate_exit = source.index('return 0 if gate_status == "PASS" else 2')
        self.assertLess(report_write, gate_exit)

    def test_bundle_inventory_is_repeatable_and_classifies_entries(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-lean-measure-") as directory:
            bundle = pathlib.Path(directory) / "Fixture.app"
            resources = bundle / "Contents/Resources"
            frameworks = bundle / "Contents/Frameworks"
            resources.mkdir(parents=True)
            frameworks.mkdir(parents=True)
            (resources / "value.txt").write_bytes(b"deterministic")
            (frameworks / "fixture.dylib").write_bytes(
                bytes.fromhex("cffaedfe") + b"fixture"
            )
            (bundle / "Contents/current").symlink_to("Resources/value.txt")

            first = measure_lean_bundles.inventory_bundle(bundle)
            second = measure_lean_bundles.inventory_bundle(bundle)
            self.assertEqual(first, second)
            self.assertEqual(2, first["regularFileCount"])
            self.assertEqual(1, first["symlinkCount"])
            self.assertEqual(1, first["categories"]["resources"]["regularFileCount"])
            self.assertEqual(
                1,
                first["categories"]["frameworks-and-libraries"][
                    "regularFileCount"
                ],
            )
            self.assertEqual(1, first["categories"]["mach-o"]["regularFileCount"])

    def test_full_release_cannot_enter_the_shipping_release_chain(self):
        signer = (ROOT / "tools/release/signing.py").read_text(encoding="utf-8")
        chain = (ROOT / "tools/release/chain.py").read_text(encoding="utf-8")
        installed_verifier = (ROOT / "scripts/verify-installed-app.sh").read_text(
            encoding="utf-8"
        )
        self.assertIn('build_provenance.get("kind") != "ahoi-release"', signer)
        self.assertIn('build.get("kind") != "ahoi-release"', chain)
        self.assertIn('"buildProfile": "release"', chain)
        self.assertIn('[ "${installed_profile}" = "release" ]', installed_verifier)
        self.assertNotIn("full-release", signer)
        self.assertNotIn("full-release", chain)
        self.assertNotIn("full-release", installed_verifier)


if __name__ == "__main__":
    unittest.main()
