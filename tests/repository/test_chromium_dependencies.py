import os
import pathlib
import sys
import tempfile
import unittest
from unittest import mock


ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import build_provenance  # noqa: E402,F401
import chromium_dependencies  # noqa: E402
import chromium_output  # noqa: E402


class ChromiumDependencyContractTests(unittest.TestCase):
    def test_explicit_output_root_is_physical_and_profile_bound(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-output-") as raw:
            scratch = pathlib.Path(raw).resolve()
            source = scratch / "source"
            source.mkdir()
            out_root = scratch / "internal outputs"
            out_root.mkdir()
            with mock.patch.dict(os.environ, {"AHOI_CHROMIUM_OUT_ROOT": str(out_root)}):
                out = chromium_output.profile_output_directory(source, "AhoiDev")
                self.assertEqual(out_root / "AhoiDev", out)
                args = build_provenance.ROOT / "config/build/ahoi-dev.gn"
                plist = {"AhoiBuildProfile": "dev",
                         "AhoiGNArgsSHA256": build_provenance.sha256(args)}
                with mock.patch.object(build_provenance, "CHROMIUM_SRC", source):
                    build_provenance.verify_profile_binding(
                        "dev", out / "AhoiBrowser.app", out, args, plist)
                    self.assertEqual("<chromium-out>/AhoiDev",
                                     build_provenance.logical_path(out))
                    with self.assertRaisesRegex(SystemExit, "requires output"):
                        build_provenance.verify_profile_binding(
                            "dev", source / "out/AhoiDev/AhoiBrowser.app",
                            source / "out/AhoiDev", args, plist)
                    with self.assertRaisesRegex(SystemExit, "requires app"):
                        build_provenance.verify_profile_binding(
                            "dev", out / "Chromium.app", out, args, plist)
                with self.assertRaisesRegex(SystemExit, "unsupported.*profile"):
                    chromium_output.profile_output_directory(source, "Other")
                with self.assertRaisesRegex(SystemExit, "must be below"):
                    chromium_output.validate_output_directory(
                        source, str(source / "out/AhoiDev"))

    def test_output_roots_and_children_reject_redirects_before_mutation(self):
        with tempfile.TemporaryDirectory(prefix="ahoi-output-") as raw:
            scratch = pathlib.Path(raw).resolve()
            source = scratch / "source"
            source.mkdir()
            root = scratch / "outputs"
            root.mkdir()
            outside = scratch / "outside"
            outside.mkdir()
            (scratch / "redirect").symlink_to(outside, target_is_directory=True)
            invalid_roots = (
                ("relative", "must be absolute"),
                (str(root / "missing"), "existing directory"),
                (str(root) + "/../outside", "dot components"),
                (str(root) + "/.\n", "control characters"),
                (str(scratch / "redirect"), "component is a symlink"),
                (str(scratch / "redirect/child"), "component is a symlink"),
            )
            for path, reason in invalid_roots:
                with self.subTest(root=path), mock.patch.dict(
                        os.environ, {"AHOI_CHROMIUM_OUT_ROOT": path}):
                    with self.assertRaisesRegex(SystemExit, reason):
                        chromium_output.configured_output_root(source)
            (root / "AhoiDev").symlink_to(outside, target_is_directory=True)
            (root / "AhoiRelease").write_text("preserve", encoding="utf-8")
            with mock.patch.dict(os.environ, {"AHOI_CHROMIUM_OUT_ROOT": str(root)}):
                for profile, reason in (("AhoiDev", "component is a symlink"),
                                        ("AhoiRelease", "not a directory")):
                    with self.subTest(profile=profile):
                        with self.assertRaisesRegex(SystemExit, reason):
                            chromium_output.profile_output_directory(source, profile)
                with self.assertRaisesRegex(SystemExit, "dot components"):
                    chromium_output.validate_output_directory(
                        source, str(root) + "/AhoiDev/../AhoiFullDev")
                self.assertEqual("preserve", (root / "AhoiRelease").read_text())

    def test_collect_uses_manifest_file_when_stdout_has_worker_messages(self):
        payload = {"src": {"url": "https://example.test/src.git", "rev": "1" * 40}}
        def emit(*command, cwd):
            if "--output-json" in command:
                destination = command[command.index("--output-json") + 1]
                self.assertNotEqual("-", destination)
                pathlib.Path(destination).write_text(__import__("json").dumps(payload))
            return "1> Still working on dependency scan\n"
        with mock.patch.object(chromium_dependencies, "output", side_effect=emit):
            result = chromium_dependencies.collect_revisions(actual=True)
        self.assertEqual("1" * 40, result["src"]["revision"])

    def test_worker_messages_do_not_replace_required_cipd_rows(self):
        name = "src/nested:package/name"
        rows = {name: {"url": "https://chrome-infra-packages.appspot.com/p/package/name/+/version:2", "revision": "tag"}}
        with self.assertRaises(SystemExit):
            chromium_dependencies.restore_expected_cipd_versions(rows, "1> Still working\n")
        with self.assertRaisesRegex(SystemExit, "malformed"):
            chromium_dependencies.restore_expected_cipd_versions(rows, "unexpected text\n")

    def manifests(self):
        source_commit = "1" * 40
        nested_commit = "2" * 40
        expected = {
            "src": {"url": "https://example.test/src.git", "revision": None},
            "src/nested": {
                "url": "https://example.test/nested.git",
                "revision": nested_commit,
            },
        }
        actual = {
            "src": {
                "url": "https://example.test/src.git",
                "revision": source_commit,
            },
            "src/nested": {
                "url": "https://example.test/nested.git",
                "revision": nested_commit,
            },
        }
        return source_commit, expected, actual

    def test_expected_and_actual_git_closure_matches(self):
        source_commit, expected, actual = self.manifests()
        chromium_dependencies.compare_expected_actual(
            expected, actual, source_commit
        )

    def test_wrong_nested_revision_is_rejected(self):
        source_commit, expected, actual = self.manifests()
        actual["src/nested"]["revision"] = "3" * 40
        with self.assertRaisesRegex(SystemExit, "dependency closure mismatch"):
            chromium_dependencies.compare_expected_actual(
                expected, actual, source_commit
            )

    def test_missing_nested_dependency_is_rejected(self):
        source_commit, expected, actual = self.manifests()
        actual.pop("src/nested")
        with self.assertRaisesRegex(SystemExit, "dependency is missing"):
            chromium_dependencies.compare_expected_actual(
                expected, actual, source_commit
            )

    def test_unexpected_actual_dependency_is_rejected(self):
        source_commit, expected, actual = self.manifests()
        actual["src/injected"] = {
            "url": "https://attacker.test/injected.git",
            "revision": "3" * 40,
        }
        with self.assertRaisesRegex(SystemExit, "unexpected actual"):
            chromium_dependencies.compare_expected_actual(
                expected, actual, source_commit
            )

    def test_abbreviated_git_pin_is_rejected(self):
        source_commit, expected, actual = self.manifests()
        expected["src/nested"]["revision"] = "2" * 12
        with self.assertRaisesRegex(SystemExit, "unpinned Git dependency"):
            chromium_dependencies.compare_expected_actual(
                expected, actual, source_commit
            )

    def test_gcs_objects_are_not_misclassified_as_cipd(self):
        source_commit, expected, actual = self.manifests()
        gcs_name = "src/gcs_dep:deadbeef"
        gcs_entry = {
            "url": "gs://chromium-fixture/deadbeef",
            "revision": None,
        }
        expected[gcs_name] = dict(gcs_entry)
        actual[gcs_name] = dict(gcs_entry)

        chromium_dependencies.compare_expected_actual(
            expected, actual, source_commit
        )
        self.assertEqual(set(), chromium_dependencies.resolved_cipd_pins(expected))
        self.assertEqual(set(), chromium_dependencies.actual_cipd_pins(actual))

    def test_gcs_url_or_object_drift_is_rejected(self):
        source_commit, expected, actual = self.manifests()
        name = "src/gcs_dep:deadbeef"
        expected[name] = {
            "url": "gs://chromium-fixture/deadbeef",
            "revision": None,
        }
        actual[name] = {
            "url": "gs://attacker-fixture/deadbeef",
            "revision": None,
        }
        with self.assertRaisesRegex(SystemExit, "GCS dependency closure mismatch"):
            chromium_dependencies.compare_expected_actual(
                expected, actual, source_commit
            )

    def test_full_cipd_version_is_recovered_from_plain_revinfo(self):
        expected = {
            "src": {
                "url": "https://example.test/src.git",
                "revision": None,
            },
            "src/tool:infra/tools/example/mac-${arch}": {
                "url": (
                    "https://chrome-infra-packages.appspot.com/"
                    "infra/tools/example/mac-${arch}"
                ),
                "revision": "version:2",
            },
            "src/data:object": {
                "url": "gs://chromium-fixture/object",
                "revision": None,
            },
        }
        plain = "\n".join(
            (
                "1> Still working on dependency scan",
                "src: https://example.test/src.git",
                (
                    "src/tool:infra/tools/example/mac-${arch}: "
                    "https://chrome-infra-packages.appspot.com/"
                    "infra/tools/example/mac-${arch}@version:2@5.8-release"
                ),
                "src/data:object: gs://chromium-fixture/object",
            )
        )

        recovered = chromium_dependencies.restore_expected_cipd_versions(
            expected, plain
        )

        self.assertEqual(
            "version:2@5.8-release",
            recovered["src/tool:infra/tools/example/mac-${arch}"]["revision"],
        )

    def test_missing_plain_cipd_pin_is_rejected(self):
        expected = {
            "src/tool:infra/tools/example/mac-arm64": {
                "url": (
                    "https://chrome-infra-packages.appspot.com/"
                    "infra/tools/example/mac-arm64"
                ),
                "revision": "version:2",
            }
        }
        with self.assertRaisesRegex(SystemExit, "CIPD dependencies are missing"):
            chromium_dependencies.restore_expected_cipd_versions(expected, "")

    def test_plain_cipd_version_drift_is_rejected(self):
        expected = {
            "src/tool:infra/tools/example/mac-arm64": {
                "url": (
                    "https://chrome-infra-packages.appspot.com/"
                    "infra/tools/example/mac-arm64"
                ),
                "revision": "git_revision:deadbeef",
            }
        }
        plain = (
            "src/tool:infra/tools/example/mac-arm64: "
            "https://chrome-infra-packages.appspot.com/"
            "infra/tools/example/mac-arm64@git_revision:attacker"
        )
        with self.assertRaisesRegex(SystemExit, "CIPD version mismatch"):
            chromium_dependencies.restore_expected_cipd_versions(expected, plain)

    def test_cipd_ensure_file_pins_verified_platform_and_full_version(self):
        expected = {
            "src/tool:infra/tools/example/mac-${arch}": {
                "url": (
                    "https://chrome-infra-packages.appspot.com/"
                    "infra/tools/example/mac-${arch}"
                ),
                "revision": "version:2@5.8-release",
            }
        }

        ensure_file = chromium_dependencies.cipd_ensure_file(expected)

        self.assertIn("$VerifiedPlatform mac-arm64", ensure_file)
        self.assertIn(
            "infra/tools/example/mac-${arch} version:2@5.8-release",
            ensure_file,
        )

    def test_actual_cipd_service_swap_is_rejected(self):
        actual = {
            "src/tool:infra/tools/example/mac-arm64": {
                "url": (
                    "https://attacker.test/p/infra/tools/example/mac-arm64/+/"
                    "immutable-instance"
                ),
                "revision": None,
            }
        }
        with self.assertRaisesRegex(SystemExit, "instance URL is malformed"):
            chromium_dependencies.actual_cipd_pins(actual)

    def test_build_tool_identity_rejects_version_or_binary_swap(self):
        build_provenance.verify_build_tool_identity(
            "GN", "expected", "a" * 64, "expected", "a" * 64
        )
        with self.assertRaisesRegex(SystemExit, "version mismatch"):
            build_provenance.verify_build_tool_identity(
                "GN", "forged", "a" * 64, "expected", "a" * 64
            )
        with self.assertRaisesRegex(SystemExit, "trusted pin"):
            build_provenance.verify_build_tool_identity(
                "GN", "expected", "b" * 64, "expected", "a" * 64
            )

    def test_build_profile_binding_rejects_cli_profile_drift(self):
        root = build_provenance.ROOT
        default_output = build_provenance.CHROMIUM_SRC / "out"
        output = pathlib.Path(os.environ.get("AHOI_CHROMIUM_OUT_ROOT", default_output))
        dev_args = (root / "config/build/ahoi-dev.gn").resolve()
        dev_out = (output / "AhoiDev").resolve()
        dev_app = (dev_out / "AhoiBrowser.app").resolve()
        plist = {
            "AhoiBuildProfile": "dev",
            "AhoiGNArgsSHA256": build_provenance.sha256(dev_args),
        }
        build_provenance.verify_profile_binding(
            "dev", dev_app, dev_out, dev_args, plist
        )
        with self.assertRaisesRegex(SystemExit, "requires"):
            build_provenance.verify_profile_binding(
                "release", dev_app, dev_out, dev_args, plist
            )
        wrong_stamp = dict(plist, AhoiBuildProfile="release")
        with self.assertRaisesRegex(SystemExit, "does not match"):
            build_provenance.verify_profile_binding(
                "dev", dev_app, dev_out, dev_args, wrong_stamp
            )

        full_dev_args = (root / "config/build/ahoi-full-dev.gn").resolve()
        full_dev_out = (output / "AhoiFullDev").resolve()
        full_dev_app = (full_dev_out / "AhoiBrowser.app").resolve()
        full_dev_plist = {
            "AhoiBuildProfile": "full-dev",
            "AhoiGNArgsSHA256": build_provenance.sha256(full_dev_args),
        }
        build_provenance.verify_profile_binding(
            "full-dev",
            full_dev_app,
            full_dev_out,
            full_dev_args,
            full_dev_plist,
        )
        with self.assertRaisesRegex(SystemExit, "requires"):
            build_provenance.verify_profile_binding(
                "dev",
                full_dev_app,
                full_dev_out,
                full_dev_args,
                full_dev_plist,
            )

        full_release_args = (
            root / "config/build/ahoi-full-release.gn"
        ).resolve()
        full_release_out = (output / "AhoiFullRelease").resolve()
        full_release_app = (full_release_out / "AhoiBrowser.app").resolve()
        full_release_plist = {
            "AhoiBuildProfile": "full-release",
            "AhoiGNArgsSHA256": build_provenance.sha256(full_release_args),
        }
        build_provenance.verify_profile_binding(
            "full-release",
            full_release_app,
            full_release_out,
            full_release_args,
            full_release_plist,
        )
        with self.assertRaisesRegex(SystemExit, "requires"):
            build_provenance.verify_profile_binding(
                "release",
                full_release_app,
                full_release_out,
                full_release_args,
                full_release_plist,
            )

    def test_xcode_binding_separates_development_from_the_release_reference(self):
        toolchain = build_provenance.load_json(
            build_provenance.ROOT / "config/toolchain.json"
        )
        dev = build_provenance.expected_xcode_for_kind("dev", toolchain)
        full_dev = build_provenance.expected_xcode_for_kind("full-dev", toolchain)
        release = build_provenance.expected_xcode_for_kind("release", toolchain)
        full_release = build_provenance.expected_xcode_for_kind(
            "full-release", toolchain
        )
        upstream = build_provenance.expected_xcode_for_kind("upstream", toolchain)
        self.assertEqual("compatible-development", dev["mode"])
        # Development follows the installed toolchain (27.3); release keeps the
        # reference pin.
        self.assertEqual("27.3", dev["version"])
        self.assertEqual("27C47", dev["build"])
        self.assertEqual("27.3", dev["macOSSDKVersion"])
        self.assertEqual("26C57", dev["macOSSDKBuild"])
        self.assertEqual("27.3", dev["iOSSDKVersion"])
        self.assertEqual("24C60", dev["iOSSDKBuild"])
        self.assertEqual(dev, full_dev)
        # The 2026-10-16 policy selects the latest stable Xcode in both modes.
        self.assertEqual("pinned-reference", release["mode"])
        self.assertEqual("27.3", release["version"])
        self.assertEqual("27C47", release["build"])
        self.assertEqual("27.3", release["macOSSDKVersion"])
        self.assertEqual("26C57", release["macOSSDKBuild"])
        self.assertEqual("27.3", release["iOSSDKVersion"])
        self.assertEqual("24C60", release["iOSSDKBuild"])
        self.assertEqual(release, upstream)
        self.assertEqual(release, full_release)
        with self.assertRaisesRegex(SystemExit, "unsupported build provenance kind"):
            build_provenance.expected_xcode_for_kind("forged", toolchain)


if __name__ == "__main__":
    unittest.main()
