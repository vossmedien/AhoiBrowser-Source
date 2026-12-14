import importlib.util
import pathlib
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "check_ai_debloat", ROOT / "tools/check_ai_debloat.py"
)
check_ai_debloat = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(check_ai_debloat)

CONFIG = check_ai_debloat.load_config()
PATCH = ROOT / "patches/chromium" / CONFIG["patch"]["name"]
BLINK_FEATURES = ("AIPromptAPI", "AIProofreadingAPI", "AIRewriterAPI",
                  "AISummarizationAPI", "AIWriterAPI")


def denied_features() -> list[str]:
    policy = (ROOT / CONFIG["startupPolicy"]).read_text(encoding="utf-8")
    return check_ai_debloat.disabled_features(policy)


def postimage_source(snippets: list[str]) -> str:
    return "\n".join(snippets) + "\n"


class AiDebloatRepositoryContractTest(unittest.TestCase):
    def test_repository_is_clean(self):
        self.assertEqual([], check_ai_debloat.check_repository(ROOT, CONFIG))

    def test_policy_disables_the_settings_page_trigger_and_model_downloads(self):
        denied = denied_features()
        for name in ("SkillsEnabled", "Glic", "OptimizationGuideModelExecution",
                     "OmniboxOnDeviceHeadProviderNonIncognito"):
            self.assertIn(name, denied)
        self.assertEqual(len(denied), len(set(denied)))
        self.assertNotIn("OptimizationGuideOnDeviceModel", denied)

    def test_lens_stays_available_but_defaults_off(self):
        # Decision D1': Lens is not feature-locked; its profile pref defaults
        # keep the New Tab Page camera and region search off until a pref or
        # policy enables them again.
        self.assertNotIn("LensOverlay", denied_features())
        self.assertNotIn("LensOverlay", CONFIG["requiredDisabledFeatures"])
        defaults = CONFIG["profileDefaults"]
        self.assertEqual(["kLensDesktopNTPSearchEnabled", "kLensRegionSearchEnabled"],
                         defaults["requiredFalse"])
        source = check_ai_debloat.strip_comments(
            (ROOT / defaults["source"]).read_text(encoding="utf-8"))
        for name in defaults["requiredFalse"]:
            self.assertRegex(source, check_ai_debloat.false_default(name))
        self.assertEqual(
            [{"pref": "lens::prefs::kLensOverlaySettings",
              "value": "lens::prefs::LensOverlaySettingsPolicyValue::kDisabled",
              "header": "components/lens/lens_overlay_permission_utils.h"}],
            defaults["requiredEnumValues"])
        for rule in defaults["requiredEnumValues"]:
            self.assertRegex(source, check_ai_debloat.enum_default(
                rule["pref"], rule["value"]))

    def test_patch_carries_every_reviewed_postimage(self):
        payload = PATCH.read_text(encoding="utf-8")
        added = "\n".join(
            line[1:] for line in payload.splitlines() if line.startswith("+")
        )
        removed = "\n".join(
            line[1:] for line in payload.splitlines() if line.startswith("-")
        )
        for relative, rules in CONFIG["patch"]["postimages"].items():
            self.assertIn(f"+++ b/{relative}\n", payload)
            for snippet in rules["required"]:
                for line in snippet.splitlines():
                    self.assertIn(line.strip(), payload)
            for snippet in rules["forbidden"]:
                self.assertIn(snippet, removed)
                self.assertNotIn(snippet, added)

    def test_lens_entry_points_stay_patched_and_reviewed(self):
        # P2: no Lens/AI Mode product surface through a pref, a policy, the
        # app menu, the macOS menus or a context menu.
        for relative in (
            "chrome/browser/ui/lens/lens_overlay_entry_point_controller.cc",
            "chrome/browser/renderer_context_menu/render_view_context_menu.cc",
            "chrome/browser/ui/webui/new_tab_page/core/ntp_load_time_data.cc",
        ):
            self.assertIn(relative, CONFIG["patch"]["postimages"])
        reviewed = CONFIG["entryPoints"]["reviewedCommands"]
        self.assertIn("IDC_CONTENT_CONTEXT_LENS_OVERLAY", reviewed)
        self.assertIn("IDC_CONTENT_CONTEXT_LENS_REGION_SEARCH", reviewed)

    def test_build_runs_the_checkout_gate_before_generating(self):
        builder = (ROOT / "scripts/build-ahoi.sh").read_text(encoding="utf-8")
        self.assertIn("tools/check_ai_debloat.py", builder)
        self.assertIn('--chromium-src "${AHOI_CHROMIUM_SRC}"', builder)
        self.assertLess(builder.index("check_ai_debloat.py"),
                        builder.index("build-chromium-with-dependency-workarounds.sh"))

    def test_missing_required_feature_fails(self):
        config = dict(CONFIG)
        config["requiredDisabledFeatures"] = [
            *CONFIG["requiredDisabledFeatures"], "FutureAiFeature"
        ]
        errors = check_ai_debloat.check_repository(ROOT, config)
        self.assertEqual(["startup policy no longer disables FutureAiFeature"], errors)

    def repository_errors_with_defaults(self, source: str) -> list[str]:
        defaults = CONFIG["profileDefaults"]
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp)
            for relative in (CONFIG["startupPolicy"], "patches/chromium/series",
                             *CONFIG["gnArgs"]["profiles"]):
                (root / relative).parent.mkdir(parents=True, exist_ok=True)
                (root / relative).write_text(
                    (ROOT / relative).read_text(encoding="utf-8"), encoding="utf-8")
            (root / defaults["source"]).parent.mkdir(parents=True, exist_ok=True)
            (root / defaults["source"]).write_text(source, encoding="utf-8")
            return check_ai_debloat.check_repository(root, CONFIG)

    def test_lens_entry_point_default_must_stay_false(self):
        defaults = CONFIG["profileDefaults"]
        source = (ROOT / defaults["source"]).read_text(encoding="utf-8")
        self.assertEqual(
            [f"{defaults['source']}: kLensDesktopNTPSearchEnabled no longer "
             "defaults to false"],
            self.repository_errors_with_defaults(source.replace(
                "prefs::kLensDesktopNTPSearchEnabled,\n                         "
                "base::Value(false)",
                "prefs::kLensDesktopNTPSearchEnabled,\n                         "
                "base::Value(true)")))

    def test_lens_overlay_default_must_stay_disabled(self):
        defaults = CONFIG["profileDefaults"]
        source = (ROOT / defaults["source"]).read_text(encoding="utf-8")
        self.assertIn("LensOverlaySettingsPolicyValue::kDisabled", source)
        self.assertEqual(
            [f"{defaults['source']}: lens::prefs::kLensOverlaySettings no longer "
             "defaults to lens::prefs::LensOverlaySettingsPolicyValue::kDisabled"],
            self.repository_errors_with_defaults(source.replace(
                "LensOverlaySettingsPolicyValue::kDisabled",
                "LensOverlaySettingsPolicyValue::kEnabled")))


class AiDebloatCheckoutContractTest(unittest.TestCase):
    """Runs the checkout gate on a minimal synthetic Chromium tree."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.src = pathlib.Path(self.temp.name)
        self.features = [
            name for name in denied_features() if name not in BLINK_FEATURES
        ]
        self.write_tree()

    def tearDown(self):
        self.temp.cleanup()

    def write(self, relative: str, text: str):
        path = self.src / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def write_tree(self, settings_values=None, policies=None, features=None):
        features = self.features if features is None else features
        lines = [
            f"BASE_FEATURE(k{name}, base::FEATURE_ENABLED_BY_DEFAULT);"
            for name in features[1:]
        ]
        # Explicitly named features span two lines in Chromium sources.
        lines.append(f'BASE_FEATURE(kRenamedConstant,\n             "{features[0]}",\n'
                     "             base::FEATURE_ENABLED_BY_DEFAULT);")
        self.write("components/fixture/features.cc", "\n".join(lines) + "\n")
        self.write(check_ai_debloat.BLINK_FEATURES, "".join(
            f'    {{\n      name: "{name}",\n    }},\n' for name in BLINK_FEATURES))

        postimages = CONFIG["patch"]["postimages"]
        values = (CONFIG["reviewedAiSettingsValues"]
                  if settings_values is None else settings_values)
        # Both upstream spellings: the AI control table and one-off values.
        entries = "".join(
            f'  {{"{key}", false}},\n' if index % 2 else
            f'  html_source->AddBoolean(\n      "{key}", false);\n'
            for index, key in enumerate(values))
        settings_rules = postimages[check_ai_debloat.SETTINGS_UI]["required"]
        self.write(check_ai_debloat.SETTINGS_UI,
                   '  html_source->AddBoolean("signinAvailable", false);\n'
                   + entries + postimage_source(settings_rules))

        policies = (CONFIG["reviewedComponentInstallerPolicies"]
                    if policies is None else policies)
        for index, name in enumerate(policies):
            base = "component_updater::ComponentInstallerPolicy"
            # Product paths that merely contain "test" must stay visible.
            directory = ("components/fixture/attestation" if index % 2
                         else "components/fixture/latest")
            self.write(f"{directory}/installer_{index}.h",
                       f"class {name} final\n    : public {base} {{}};\n")
        for relative in ("chrome/browser/fixture_unittest.cc",
                         "chrome/browser/fixture_browsertest.cc",
                         "chrome/browser/fixture_test.h",
                         "components/fixture/test/test_installer.h"):
            self.write(relative, "class TestOnlyInstallerPolicy"
                       " : public ComponentInstallerPolicy {};\n")

        self.write(CONFIG["profileDefaults"]["prefNames"], "".join(
            f'inline constexpr char {name}[] = "policy.{index}";\n'
            for index, name in enumerate(CONFIG["profileDefaults"]["requiredFalse"])))

        for rule in CONFIG["profileDefaults"]["requiredEnumValues"]:
            self.write(rule["header"], "".join(
                f"{symbol.rsplit('::', 1)[-1]}\n"
                for symbol in (rule["pref"], rule["value"])))

        for relative, rules in postimages.items():
            if relative != check_ai_debloat.SETTINGS_UI:
                self.write(relative, postimage_source(rules["required"]))

        for relative in CONFIG["entryPoints"]["sources"]:
            if not (self.src / relative).exists():
                self.write(relative, "".join(
                    f"case {name}:\n"
                    for name in CONFIG["entryPoints"]["reviewedCommands"]))

    def errors(self):
        return check_ai_debloat.check_checkout(ROOT, self.src, CONFIG)

    def test_reviewed_tree_is_clean(self):
        self.assertEqual([], self.errors())

    def test_new_ai_settings_value_fails(self):
        self.write_tree(settings_values=[*CONFIG["reviewedAiSettingsValues"],
                                         "showGeminiAutofillEntry"])
        errors = self.errors()
        self.assertEqual(1, len(errors))
        self.assertIn("new AI settings value showGeminiAutofillEntry", errors[0])

    def test_new_component_installer_policy_fails(self):
        self.write_tree(policies=[*CONFIG["reviewedComponentInstallerPolicies"],
                                  "GeminiNanoComponentInstallerPolicy"])
        errors = self.errors()
        self.assertEqual(1, len(errors))
        self.assertIn("GeminiNanoComponentInstallerPolicy", errors[0])

    def test_renamed_deny_listed_feature_fails(self):
        self.write_tree(features=[f for f in self.features if f != "SkillsEnabled"])
        self.assertEqual(
            ["deny-listed feature SkillsEnabled no longer exists in the checkout; "
             "find its successor and update the startup policy"],
            self.errors(),
        )

    def test_new_ai_entry_point_command_fails(self):
        self.write("chrome/browser/ui/toolbar/app_menu_model.cc",
                   "".join(f"case {name}:\n"
                           for name in CONFIG["entryPoints"]["reviewedCommands"])
                   + "case IDC_SHOW_GEMINI_PROMO:\n")
        self.assertEqual(
            ["new AI entry point command IDC_SHOW_GEMINI_PROMO: review it, "
             "disable it if it is an AI entry point, then add it to "
             "config/ai-debloat.json"],
            self.errors(),
        )

    def test_gone_ai_entry_point_source_fails(self):
        (self.src / "chrome/browser/ui/toolbar/app_menu_model.cc").unlink()
        self.assertIn(
            "chrome/browser/ui/toolbar/app_menu_model.cc: AI entry point source "
            "is gone; find its successor and update config/ai-debloat.json",
            self.errors(),
        )

    def test_returned_lens_menu_toggle_fails(self):
        path = self.src / "chrome/browser/ui/cocoa/main_menu_builder.mm"
        path.write_text(
            path.read_text(encoding="utf-8")
            + "Item(IDS_CONTEXT_MENU_SHOW_GOOGLE_LENS_SHORTCUT)\n"
            ".command_id(IDC_SHOW_GOOGLE_LENS_SHORTCUT),\n",
            encoding="utf-8",
        )
        self.assertIn(
            "chrome/browser/ui/cocoa/main_menu_builder.mm: forbidden upstream "
            "line returned: '.command_id(IDC_SHOW_GOOGLE_LENS_SHORTCUT)'",
            self.errors(),
        )

    def test_lens_pref_must_not_drive_entry_points_again(self):
        path = self.src / "chrome/browser/ui/lens/lens_overlay_entry_point_controller.cc"
        path.write_text(
            path.read_text(encoding="utf-8")
            + "  pref_service->GetInteger(lens::prefs::kLensOverlaySettings);\n",
            encoding="utf-8",
        )
        self.assertIn(
            "chrome/browser/ui/lens/lens_overlay_entry_point_controller.cc: "
            "forbidden upstream line returned: 'lens::prefs::kLensOverlaySettings'",
            self.errors(),
        )

    def test_renamed_defaulted_pref_fails(self):
        path = self.src / CONFIG["profileDefaults"]["prefNames"]
        path.write_text(path.read_text(encoding="utf-8").replace(
            "kLensRegionSearchEnabled[]", "kLensRegionSearchAllowed[]"), encoding="utf-8")
        self.assertEqual(
            ["defaulted pref kLensRegionSearchEnabled no longer exists in "
             "chrome/common/pref_names.h; find its successor and update the "
             "profile defaults"],
            self.errors(),
        )

    def test_renamed_defaulted_enum_value_fails(self):
        rule = CONFIG["profileDefaults"]["requiredEnumValues"][0]
        path = self.src / rule["header"]
        path.write_text(path.read_text(encoding="utf-8").replace(
            "kLensOverlaySettings", "kLensOverlayPolicy"), encoding="utf-8")
        self.assertEqual(
            ["defaulted value lens::prefs::kLensOverlaySettings no longer exists "
             "in components/lens/lens_overlay_permission_utils.h; find its "
             "successor and update the profile defaults"],
            self.errors(),
        )

    def test_upstream_ai_page_visibility_fails(self):
        path = self.src / check_ai_debloat.SETTINGS_UI
        text = path.read_text(encoding="utf-8")
        path.write_text(
            text.replace('AddBoolean("showAiPage", false);',
                         'AddBoolean("showAiPage", show_ai_features_section);')
            + '    update.Set("showAiPage", true);\n',
            encoding="utf-8",
        )
        errors = self.errors()
        self.assertEqual(2, len(errors))
        self.assertTrue(all(check_ai_debloat.SETTINGS_UI in e for e in errors))


if __name__ == "__main__":
    unittest.main()
