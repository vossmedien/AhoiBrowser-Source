import hashlib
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


class RepositoryBuildContractTests(unittest.TestCase):
    def check_budget(self, phase, available, growth="", override="1"):
        return subprocess.run(
            ["bash", "-c", (
                'source "$1"; '
                'ahoi_free_bytes() { printf "%s\\n" "$AHOI_TEST_FREE_BYTES"; }; '
                'ahoi_require_phase_free_space "$2"'
            ), "ahoi-budget-test", str(ROOT / "scripts/lib/common.sh"), phase],
            cwd=ROOT, env={**os.environ, "AHOI_WORK_ROOT": str(ROOT / ".work"),
                           "AHOI_TEST_FREE_BYTES": str(available),
                           "AHOI_PLANNED_GROWTH_BYTES": growth,
                           "AHOI_ALLOW_LOW_DISK": override},
            capture_output=True, text=True, check=False,
        )

    def test_existing_checkout_update_uses_phase_budget(self):
        policy = load_json("config/toolchain.json")["diskSpace"]
        required = policy["estimatedGrowthBytes"]["update"] + policy["safetyReserveBytes"]
        for available, succeeds in ((required, True), (required - 1, False)):
            result = self.check_budget("update", available)
            self.assertEqual(succeeds, result.returncode == 0, result.stderr)
            if not succeeds:
                self.assertIn("existing files retained", result.stderr)
        fetch = (ROOT / "scripts/fetch-chromium.sh").read_text(encoding="utf-8")
        self.assertLess(fetch.index("ahoi_require_clean_git_checkout"),
                        fetch.index("ahoi_require_update_free_space"))
        self.assertLess(fetch.index("ahoi_require_gclient_config"),
                        fetch.index("ahoi_require_update_free_space"))
        self.assertEqual(3, fetch.count("ahoi_require_update_free_space"))

    def test_dependency_wrapper_rejects_out_dir_escape_before_receipt_mutation(self):
        wrapper = ROOT / "scripts/build-chromium-with-dependency-workarounds.sh"
        receipt_name = load_json("config/dependency-build-workarounds.json")[
            "chromiumRustDepfileSpacePaths"
        ]["receiptName"]
        with tempfile.TemporaryDirectory(prefix="ahoi-out-dir-") as raw:
            work = pathlib.Path(raw) / "work"
            source = work / "chromium/src"
            out = source / "out"
            outside = source / "outside"
            out.mkdir(parents=True)
            outside.mkdir()
            receipt = outside / receipt_name
            receipt.write_text("preserve\n", encoding="utf-8")
            args_file = pathlib.Path(raw) / "args.gn"
            args_file.write_text("is_debug = true\n", encoding="utf-8")
            environment = {**os.environ, "AHOI_WORK_ROOT": str(work)}
            environment.pop("AHOI_CHROMIUM_OUT_ROOT", None)
            # This fixture checks out-dir validation; the single documented
            # exception lets it reach that code on any host.
            environment["AHOI_CHROMIUM_BUILD_HOST_EXCEPTION"] = (
                "2026-11-11 out-dir contract fixture"
            )

            traversal = subprocess.run(
                [
                    "bash",
                    str(wrapper),
                    str(out / ".." / "outside"),
                    str(args_file),
                    "chrome",
                ],
                cwd=ROOT,
                env=environment,
                check=False,
                capture_output=True,
                text=True,
            )

            linked_outside = pathlib.Path(raw) / "linked-outside"
            linked_outside.mkdir()
            linked_receipt = linked_outside / receipt_name
            linked_receipt.write_text("preserve linked\n", encoding="utf-8")
            (out / "linked").symlink_to(linked_outside, target_is_directory=True)
            symlink = subprocess.run(
                [
                    "bash",
                    str(wrapper),
                    str(out / "linked"),
                    str(args_file),
                    "chrome",
                ],
                cwd=ROOT,
                env=environment,
                check=False,
                capture_output=True,
                text=True,
            )

            self.assertNotEqual(0, traversal.returncode)
            self.assertIn("dot components", traversal.stderr)
            self.assertEqual("preserve\n", receipt.read_text(encoding="utf-8"))
            self.assertNotEqual(0, symlink.returncode)
            self.assertIn("component is a symlink", symlink.stderr)
            self.assertEqual(
                "preserve linked\n", linked_receipt.read_text(encoding="utf-8")
            )

            internal = pathlib.Path(raw).resolve() / "internal"
            internal.mkdir()
            (internal / "AhoiDev").symlink_to(linked_outside, target_is_directory=True)
            explicit = subprocess.run(
                ["bash", str(wrapper), str(internal / "AhoiDev"),
                 str(args_file), "chrome"],
                cwd=ROOT, env={**environment, "AHOI_CHROMIUM_OUT_ROOT": str(internal)},
                check=False, capture_output=True, text=True,
            )
            self.assertNotEqual(0, explicit.returncode)
            self.assertIn("component is a symlink", explicit.stderr)
            self.assertEqual("preserve linked\n", linked_receipt.read_text(encoding="utf-8"))

    def test_phase_growth_budget_and_safety_reserve_cannot_be_bypassed(self):
        policy = load_json("config/toolchain.json")["diskSpace"]
        reserve = policy["safetyReserveBytes"]
        for phase in ("checkout", "build"):
            required = policy["estimatedGrowthBytes"][phase] + reserve
            for available, succeeds in ((required, True), (required - 1, False)):
                result = self.check_budget(phase, available)
                self.assertEqual(succeeds, result.returncode == 0, result.stderr)
            # A declared incremental estimate changes growth, never the reserve.
            self.assertEqual(0, self.check_budget(phase, reserve + 1024, "1024").returncode)
            self.assertNotEqual(0, self.check_budget(phase, reserve + 1023, "1024").returncode)
            self.assertNotEqual(0, self.check_budget(phase, reserve - 1, "0").returncode)
        self.assertNotEqual(0, self.check_budget("build", 10**12, "-1").returncode)

    def test_build_provenance_is_external_work_root_safe_and_fail_closed(self):
        provenance = (ROOT / "tools/build_provenance.py").read_text(
            encoding="utf-8"
        )
        dependency_check = (ROOT / "tools/chromium_dependencies.py").read_text(
            encoding="utf-8"
        )
        self.assertIn('os.environ.get("AHOI_WORK_ROOT")', provenance)
        self.assertIn('"--kind"', provenance)
        for build_kind in (
            "upstream",
            "dev",
            "full-dev",
            "release",
            "full-release",
        ):
            self.assertIn(f'"{build_kind}"', provenance)
        self.assertIn("collect_revisions", provenance)
        self.assertIn("verify_deps_pins", provenance)
        self.assertIn("logical_path", provenance)
        self.assertNotIn("optional_output", provenance)
        self.assertIn("verify_build_tool_identity", provenance)
        self.assertIn("verify_profile_binding", provenance)
        self.assertIn('"bundleSha256": bundle_hash(app)', provenance)
        self.assertIn('"bundleTreeSha256": tree_sha256(app)', provenance)
        self.assertIn('"version": clang_version_line', provenance)
        self.assertNotIn('"version": clang_version,', provenance)
        for key in (
            "gnBinarySha256",
            "ninjaBinarySha256",
            "clangArchiveSha256",
            "clangBinarySha256",
            "lldBinarySha256",
        ):
            self.assertRegex(
                load_json("config/toolchain.json")["buildTools"][key],
                r"^[0-9a-f]{64}$",
            )
        self.assertIn('"--actual"', dependency_check)
        self.assertIn('"--output-json"', dependency_check)

    def test_upstream_control_uses_full_build_provenance(self):
        builder = (ROOT / "scripts/build-upstream.sh").read_text(encoding="utf-8")
        self.assertIn("build_provenance.py", builder)
        self.assertIn("--kind upstream", builder)
        self.assertGreaterEqual(builder.count('"${SCRIPT_DIR}/verify-upstream.sh"'), 2)
        self.assertIn("unexpectedly contains an x86_64 slice", builder)

    def test_chromium_builds_are_refused_off_the_build_host(self):
        # The guard itself, both host cases, the dated exception and the
        # ordering in every gn/ninja entry point live in the self-test.
        result = subprocess.run(
            ["/bin/bash", str(ROOT / "scripts/test-build-host-guard.sh")],
            cwd=ROOT,
            env={**os.environ, "AHOI_WORK_ROOT": str(ROOT / ".work")},
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.assertIn("build-host guard self-test passed", result.stdout)
        for entry in (
            "scripts/build-ahoi.sh",
            "scripts/build-upstream.sh",
            "scripts/build-chromium-with-dependency-workarounds.sh",
        ):
            text = (ROOT / entry).read_text(encoding="utf-8")
            self.assertIn("ahoi_require_chromium_build_host", text, entry)

    def test_release_build_requires_sparkle_values_before_compilation(self):
        ahoi = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        guard = ahoi.index("release builds need AHOI_SPARKLE_FEED_URL")
        self.assertLess(guard, ahoi.index("ahoi_select_xcode"))
        self.assertLess(
            guard, ahoi.index("build-chromium-with-dependency-workarounds.sh")
        )

    def test_fetch_and_build_rerun_hooks_under_the_pinned_toolchain(self):
        fetch = (ROOT / "scripts/fetch-chromium.sh").read_text(encoding="utf-8")
        hooks = (ROOT / "scripts/run-chromium-hooks.sh").read_text(
            encoding="utf-8"
        )
        upstream = (ROOT / "scripts/build-upstream.sh").read_text(
            encoding="utf-8"
        )
        ahoi = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        self.assertIn("--nohooks", fetch)
        self.assertIn('gclient_jobs="${AHOI_GCLIENT_JOBS:-1}"', fetch)
        self.assertIn('gclient sync -j "${gclient_jobs}"', fetch)
        self.assertIn("ahoi_require_gclient_config", fetch)
        self.assertIn("config/gclient.py", fetch)
        self.assertIn('"${SCRIPT_DIR}/check-host.sh"', hooks)
        self.assertIn("gclient runhooks", hooks)
        self.assertIn('"${SCRIPT_DIR}/run-chromium-hooks.sh"', upstream)
        self.assertIn('hook_args=(--allow-source-overlay)', ahoi)
        self.assertIn("--compatible-dev-xcode", ahoi)
        wrapper_call = 'build-chromium-with-dependency-workarounds.sh'
        self.assertIn(wrapper_call, upstream)
        self.assertIn(wrapper_call, ahoi)
        self.assertIn('targets=("chrome" "$@")', ahoi)
        self.assertIn('"${targets[@]}"', ahoi)
        self.assertLess(
            upstream.index('"${SCRIPT_DIR}/run-chromium-hooks.sh"'),
            upstream.index(wrapper_call),
        )
        self.assertLess(
            ahoi.index('"${SCRIPT_DIR}/run-chromium-hooks.sh"'),
            ahoi.index(wrapper_call),
        )
        self.assertGreaterEqual(ahoi.count("ahoi_require_overlay_state"), 2)

    def test_space_path_workarounds_are_exact_temporary_and_provenanced(self):
        build_tools = load_json("config/toolchain.json")["buildTools"]
        self.assertEqual(
            "265bd2c1415c0a364db2e3f48f2a5f43be3a8dbb",
            build_tools["gnRevision"],
        )
        self.assertEqual("2660 (265bd2c1415c)", build_tools["gnVersionOutput"])
        self.assertEqual(
            "9de91985987e21291e5ebff2e4b7982691bb4c577ee28890d6462ff3948eecc6",
            build_tools["gnBinarySha256"],
        )
        self.assertEqual(
            "253ebfc3d644e5234cd410d225fc164a93f9d733",
            build_tools["sisoRevision"],
        )
        self.assertEqual(
            "llvmorg-24-init-22876-g87a9299d-2", build_tools["clangPackage"]
        )
        self.assertEqual(
            "ee6995217a7e419e9394b4f362745f511fa3601a6d6bd3eec33ec71963ef700a",
            build_tools["clangArchiveSha256"],
        )
        self.assertEqual(
            "5b64039e043e299a81172a25db3d362d9c9ddb44b343fc07779445410d37a76a",
            build_tools["clangBinarySha256"],
        )
        self.assertEqual(
            "426043733659740c3875f068f4295e9c6e2b045c3215b3ca34c922a74e74a26a",
            build_tools["lldBinarySha256"],
        )
        config = load_json("config/dependency-build-workarounds.json")
        self.assertEqual(3, config["schemaVersion"])
        rust_workaround = config["chromiumRustDepfileSpacePaths"]
        self.assertEqual("apply", rust_workaround["mode"])
        self.assertEqual(
            "5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6",
            rust_workaround["upstreamCommit"],
        )
        self.assertEqual(
            "build/rust/gni_impl/rustc_wrapper.py",
            rust_workaround["targetPath"],
        )
        self.assertEqual(
            "15ccd62cf6190e0ae1ce67225f3f82a584b43e8030a7c439668a4d0706b34ebc",
            rust_workaround["targetSha256"],
        )
        self.assertIsNone(rust_workaround["upstreamFixCommit"])
        rust_patch = ROOT / rust_workaround["patchPath"]
        self.assertEqual(
            rust_workaround["patchSha256"],
            hashlib.sha256(rust_patch.read_bytes()).hexdigest(),
        )
        rust_patch_text = rust_patch.read_text(encoding="utf-8")
        self.assertEqual(1, rust_patch_text.count("diff --git "))
        self.assertIn("split_depfile_paths", rust_patch_text)
        self.assertIn("escape_depfile_path", rust_patch_text)
        self.assertIn(
            "parseable_depline = depline.replace(\n"
            "+        abs_build_root, escape_depfile_path(abs_build_root)\n"
            "+    )",
            rust_patch_text,
        )
        self.assertIn("(?:\\\\ |[^ ])*", rust_patch_text)

        workaround = config["v8InspectorProtocolRelativeDepfilePaths"]
        self.assertEqual("upstream", workaround["mode"])
        self.assertEqual(
            "0270a46d728e10b4a1c09f079da0fcf6b4bd2ff8",
            workaround["upstreamCommit"],
        )
        self.assertEqual(
            "369afb2ffe24f7c953dcd3eed71b3f1529670732",
            workaround["upstreamFixCommit"],
        )
        self.assertEqual(
            "third_party/inspector_protocol/code_generator.py",
            workaround["targetPath"],
        )
        self.assertEqual(
            "15e0f8640f4bef9b60a4a11016d42cdfb7e4d3436bb9053d02059c659d792c14",
            workaround["targetSha256"],
        )
        self.assertEqual(
            "deps = sorted(os.path.relpath(p) for p in source_set)",
            workaround["upstreamVerificationText"],
        )
        self.assertNotIn("patchPath", workaround)
        self.assertNotIn("patchSha256", workaround)

        wrapper = (
            ROOT / "scripts/build-chromium-with-dependency-workarounds.sh"
        ).read_text(encoding="utf-8")
        self.assertIn("ahoi_require_clean_git_checkout", wrapper)
        self.assertIn("git -C \"${AHOI_CHROMIUM_SRC}\" apply --check", wrapper)
        self.assertNotIn("git -C \"${v8_root}\" apply --check", wrapper)
        self.assertIn("V8 upstream workaround verification is missing", wrapper)
        self.assertIn("trap restore_on_exit EXIT", wrapper)
        self.assertIn('unlink "${receipt}"', wrapper)
        self.assertIn("retained Chromium recovery backup", wrapper)
        self.assertIn(
            'cmp -s "${chromium_backup}" "${chromium_target_path}"', wrapper
        )
        self.assertIn("preserve_original_mtime", wrapper)
        self.assertIn("reference_stat.st_mtime_ns", wrapper)
        self.assertIn("sourceMtimePreserved", wrapper)
        self.assertLess(
            wrapper.index('preserve_original_mtime "${chromium_backup}"'),
            wrapper.index("gn gen"),
        )
        self.assertIn("gn gen", wrapper)
        self.assertIn("autoninja -C", wrapper)
        self.assertIn('targets=("$@")', wrapper)
        self.assertIn('"${targets[@]}"', wrapper)
        self.assertNotIn('[ "${target}" = "chrome" ]', wrapper)
        self.assertIn("unsafe Chromium build target", wrapper)
        self.assertLess(wrapper.index("git -C"), wrapper.index("gn gen"))
        self.assertLess(
            wrapper.index("gn gen"), wrapper.rindex("restore_workarounds")
        )
        self.assertLess(wrapper.index('unlink "${receipt}"'), wrapper.index("gn gen"))

        host_check = (ROOT / "scripts/check-host.sh").read_text(encoding="utf-8")
        self.assertNotIn("work path must not contain spaces", host_check)
        provenance = (ROOT / "tools/build_provenance.py").read_text(
            encoding="utf-8"
        )
        self.assertIn("verify_dependency_build_workarounds", provenance)
        self.assertIn('"dependencyBuildWorkarounds"', provenance)
        self.assertIn("from dependency_build_workarounds import verify as verify_workarounds", provenance)
        self.assertIn("return verify_workarounds(", provenance)
        verifier = (ROOT / "tools/dependency_build_workarounds.py").read_text(
            encoding="utf-8"
        )
        self.assertIn('if sha256(patch) != workaround["patchSha256"]:', verifier)

    def test_forged_hook_state_cannot_bypass_a_build_hook_run(self):
        for relative in ("scripts/build-upstream.sh", "scripts/build-ahoi.sh"):
            builder = (ROOT / relative).read_text(encoding="utf-8")
            with self.subTest(builder=relative):
                self.assertNotIn("ahoi_require_hook_state", builder)
                self.assertEqual(
                    1,
                    builder.count('"${SCRIPT_DIR}/run-chromium-hooks.sh"'),
                )

    def test_hook_state_is_invalidated_and_atomically_published(self):
        fetch = (ROOT / "scripts/fetch-chromium.sh").read_text(encoding="utf-8")
        hooks = (ROOT / "scripts/run-chromium-hooks.sh").read_text(
            encoding="utf-8"
        )
        common = (ROOT / "scripts/lib/common.sh").read_text(encoding="utf-8")
        self.assertLess(
            fetch.index("ahoi_invalidate_hook_state"), fetch.index("gclient sync")
        )
        self.assertLess(
            hooks.index("ahoi_invalidate_hook_state"), hooks.index("gclient runhooks")
        )
        self.assertLess(hooks.index("gclient runhooks"), hooks.index("os.replace"))
        self.assertIn('rm -f -- "$(ahoi_hook_state_file)"', common)
        self.assertIn("tempfile.mkstemp", hooks)
        self.assertEqual(2, hooks.count("os.replace("))
        self.assertNotIn("path.write_text", hooks)
        self.assertIn('"schemaVersion": 3', hooks)
        self.assertIn('"toolchainMode": toolchain_mode', hooks)

    def test_xcode27_is_development_and_release_reference(self):
        toolchain = load_json("config/toolchain.json")
        compatible = toolchain["xcode"]["compatibleDevelopment"]
        self.assertEqual("27.3", toolchain["xcode"]["requiredVersion"])
        self.assertEqual("27C47", toolchain["xcode"]["requiredBuild"])
        self.assertEqual("27.3", compatible["version"])
        self.assertEqual("27C47", compatible["build"])
        self.assertEqual(
            "/Applications/Xcode-27.3.app/Contents/Developer",
            compatible["developerDirectory"],
        )
        self.assertIn("latest stable Xcode", compatible["scope"])
        macos_sdk = toolchain["sdks"]["macOS"]
        self.assertEqual("27.3", macos_sdk["testedVersion"])
        self.assertEqual("26C57", macos_sdk["pinnedReferenceBuild"])
        self.assertEqual("27.0", macos_sdk["chromiumOfficialVersion"])
        self.assertEqual("26A425", macos_sdk["chromiumOfficialBuild"])
        self.assertEqual("27.3", macos_sdk["compatibleDevelopmentVersion"])
        self.assertEqual("26C57", macos_sdk["compatibleDevelopmentBuild"])
        ios_sdk = toolchain["sdks"]["iOS"]
        self.assertEqual("27.3", ios_sdk["testedVersion"])
        self.assertEqual("24C60", ios_sdk["pinnedReferenceBuild"])
        self.assertEqual("27.3", ios_sdk["compatibleDevelopmentVersion"])
        self.assertEqual("24C60", ios_sdk["compatibleDevelopmentBuild"])
        self.assertNotIn("testedBuild", ios_sdk)
        builder = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        self.assertIn("dev)", builder)
        self.assertIn('toolchain_mode="compatible-development"', builder)
        self.assertIn("release)", builder)
        self.assertIn('toolchain_mode="pinned-reference"', builder)
        provenance = (ROOT / "tools/build_provenance.py").read_text(
            encoding="utf-8"
        )
        self.assertIn("expected_xcode_for_kind", provenance)
        host_check = (ROOT / "scripts/check-host.sh").read_text(encoding="utf-8")
        common = (ROOT / "scripts/lib/common.sh").read_text(encoding="utf-8")
        self.assertIn('ahoi_expected_macos_sdk_version "${xcode_mode}"', host_check)
        self.assertIn('ahoi_expected_macos_sdk_build "${xcode_mode}"', host_check)
        self.assertIn('ahoi_expected_ios_sdk_version "${xcode_mode}"', host_check)
        self.assertIn('ahoi_expected_ios_sdk_build "${xcode_mode}"', host_check)
        self.assertIn("ahoi_expected_macos_sdk_version", common)
        self.assertIn("ahoi_expected_macos_sdk_build", common)
        self.assertIn("ahoi_expected_ios_sdk_version", common)
        self.assertIn("ahoi_expected_ios_sdk_build", common)
        self.assertIn('"${expected_ios_sdk_build}"', common)
        self.assertIn('expected_xcode["iOSSDKBuild"]', provenance)

        helper_script = ROOT / "scripts/lib/common.sh"
        for mode, expected in (
            ("pinned-reference", ("27.3", "26C57", "27.3", "24C60")),
            ("compatible-development", ("27.3", "26C57", "27.3", "24C60")),
        ):
            with self.subTest(toolchain_mode=mode):
                completed = subprocess.run(
                    [
                        "bash",
                        "-c",
                        'source "$1"; '
                        'ahoi_expected_macos_sdk_version "$2"; '
                        'ahoi_expected_macos_sdk_build "$2"; '
                        'ahoi_expected_ios_sdk_version "$2"; '
                        'ahoi_expected_ios_sdk_build "$2"',
                        "ahoi-sdk-test",
                        str(helper_script),
                        mode,
                    ],
                    cwd=ROOT,
                    check=True,
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(expected, tuple(completed.stdout.splitlines()))
        forged = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1"; ahoi_expected_ios_sdk_build forged',
                "ahoi-sdk-test",
                str(helper_script),
            ],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, forged.returncode)
        self.assertIn("unsupported Xcode toolchain mode", forged.stderr)

    def test_gclient_config_is_canonical_and_minimal(self):
        config = (ROOT / "config/gclient.py").read_text(encoding="utf-8")
        self.assertEqual(1, config.count('"name"        : \'src\''))
        self.assertIn("https://chromium.googlesource.com/chromium/src.git", config)
        self.assertIn('"custom_vars": {}', config)
        self.assertNotIn("target_os", config)
        common = (ROOT / "scripts/lib/common.sh").read_text(encoding="utf-8")
        provenance = (ROOT / "tools/build_provenance.py").read_text(
            encoding="utf-8"
        )
        self.assertIn("ahoi_require_gclient_config", common)
        self.assertIn("canonical config", provenance)

    def test_no_obvious_committed_secret_files(self):
        forbidden_suffixes = {
            ".p12",
            ".pfx",
            ".p8",
            ".mobileprovision",
            ".provisionprofile",
            ".key",
            ".pem",
        }
        candidates = subprocess.run(
            ["git", "ls-files", "--cached", "--others", "--exclude-standard"],
            cwd=ROOT,
            check=True,
            capture_output=True,
            text=True,
        ).stdout.splitlines()
        offenders = [
            relative
            for relative in candidates
            if pathlib.Path(relative).suffix in forbidden_suffixes
        ]
        self.assertEqual([], offenders)

    def test_github_actions_are_immutable(self):
        workflows = "\n".join(
            path.read_text(encoding="utf-8")
            for path in sorted((ROOT / ".github/workflows").glob("*.yml"))
        )
        action_references = re.findall(r"uses:\s*[^@\s]+@([^\s#]+)", workflows)
        self.assertTrue(action_references)
        for reference in action_references:
            with self.subTest(reference=reference):
                self.assertRegex(reference, r"^[0-9a-f]{40}$")

    def test_github_enforces_lint_secrets_and_dco(self):
        workflow = (
            ROOT / ".github/workflows/repository-contract.yml"
        ).read_text(encoding="utf-8")
        self.assertIn("action-shellcheck@", workflow)
        self.assertIn("actionlint/actionlint", workflow)
        self.assertIn("gitleaks/gitleaks-action@", workflow)
        self.assertIn("tools/check_dco.py", workflow)
        self.assertIn("fetch-depth: 0", workflow)

    def test_directly_invoked_scripts_are_executable(self):
        for path in sorted((ROOT / "scripts").glob("*.sh")):
            with self.subTest(path=path.name):
                self.assertTrue(path.stat().st_mode & 0o111, path)
        for relative in (
            "tools/evidence.py",
            "tools/build_provenance.py",
            "tools/chromium_dependencies.py",
            "tools/compose_overlay.py",
            "tools/verify_chromium_pin.py",
            "tools/check_dco.py",
            "tools/overlay_fingerprint.py",
            "tools/overlay_state.py",
            "tools/verify_macos_entitlements.py",
            "tools/verify_mobile_release_evidence.py",
        ):
            path = ROOT / relative
            with self.subTest(path=relative):
                self.assertTrue(path.stat().st_mode & 0o111, path)


if __name__ == "__main__":
    unittest.main()
