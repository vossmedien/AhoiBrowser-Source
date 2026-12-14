#!/usr/bin/env python3
"""Generate fixtures/sync-conformance/setting_values_v3.json.

PermittedSetting records merge `value_json` as opaque RFC JSON; the value rules
of the browser-setting catalogue are enforced by each platform's adapter:
C++ `ValidateBrowserSettingValue` (browser_setting_catalog.cc) and Swift
`CompanionBrowserSettingCatalog.validatesValue`. These hand-derived boundary
cases let both runners prove the same accept/reject decision per value.
`catalogueIds` is checked against both source files by the repository test.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "fixtures/sync-conformance/setting_values_v3.json"

SEARCH = "ahoi.browser.default_search_engine"
BOOLEAN_IDS = [
    "ahoi.appearance.glass_enabled", "ahoi.appearance.sidebar_page_tint_enabled",
    "ahoi.navigation.floating_auto_hide_enabled",
    "ahoi.navigation.floating_reveal_notch_enabled",
    "browser.show_home_button", "browser.show_forward_button",
    "browser.pin_split_tab_button", "browser.split_view_drag_and_drop_enabled",
    "download.prompt_for_download", "plugins.always_open_pdf_externally",
    "browser.enable_spellchecking", "translate.enabled",
    "settings.a11y.read_anything.links_enabled",
    "settings.a11y.read_anything.images_enabled",
    "enable_do_not_track", "search.suggest_enabled",
]
DELAY = "ahoi.navigation.floating_auto_hide_delay_ms"
CHARSET = "intl.charset_default"
FONT = "settings.a11y.read_anything.font_scale"
COLOR = "settings.a11y.read_anything.color_info"
SPACING = ["settings.a11y.read_anything.line_spacing",
           "settings.a11y.read_anything.letter_spacing"]
PREDICTION = "net.network_prediction_options"
ROUTING = "ahoi.navigation.link_routing"
SHORTCUTS = "ahoi.shortcuts.bindings"
CATALOGUE = sorted([SEARCH, *BOOLEAN_IDS, DELAY, CHARSET, FONT, COLOR, *SPACING, PREDICTION,
                    ROUTING, SHORTCUTS])

# #23: link routing format 1 and shortcut bindings in their native wire shape
# (navigation_setting_values.cc and its Swift mirror).
RULE_ID = "0f6c2a8e-3b1d-4c5e-9a7f-1d2e3f405162"
WORKSPACE = "7a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d"


def routing(rules: str = "", target: str = "last_active", version: str = "1") -> str:
    return (f'{{"version":{version},"enabled":true,"rules":[{rules}],'
            f'"default":{{"target":"{target}","mode":"normal_tab"}}}}')


def rule(host: str = "example.org", extra: str = "", rule_id: str = RULE_ID) -> str:
    return (f'{{"id":"{rule_id}","enabled":true,"host":"{host}","include_subdomains":true,'
            f'{extra}"target_workspace_id":"{WORKSPACE}","mode":"quick_window"}}')


ROUTING_RULES = [
    (ROUTING, routing(), True, "empty routing settings"),
    (ROUTING, routing(rule(), WORKSPACE), True, "rule to a logical Workspace UUID"),
    (ROUTING, routing(rule(extra='"path_prefix":"/docs",')), True, "canonical path prefix"),
    (ROUTING, routing(rule("[::1]")), True, "bracketed IPv6 literal"),
    (ROUTING, routing(rule(".example.org")), True, "empty label kept by GURL"),
    (ROUTING, routing(rule("xn--bcher-kva.example")), True, "punycode host"),
    (ROUTING, routing(rule("Example.org")), False, "host is not canonical lowercase"),
    (ROUTING, routing(rule("example.org:8080")), False, "port in host"),
    (ROUTING, routing(rule("example.org.")), False, "trailing dot in host"),
    (ROUTING, routing(rule(extra='"path_prefix":"/docs/",')), False, "trailing slash in path"),
    (ROUTING, routing(rule(extra='"path_prefix":"/a?b",')), False, "query in path"),
    (ROUTING, routing(rule(extra='"extra":1,')), False, "unknown rule key"),
    (ROUTING, routing(rule() + "," + rule()), False, "duplicate rule id"),
    (ROUTING, routing(rule(rule_id=RULE_ID.upper())), False, "rule id is not lowercase"),
    (ROUTING, routing(target="Sync-Test"), False, "default target is a name, not a UUID"),
    (ROUTING, routing(version="2"), False, "another routing format version"),
    (ROUTING, routing(version="1.0"), False, "version must be a JSON integer"),
    (ROUTING, '"example.org"', False, "routing must be a dictionary"),
]
SHORTCUT_RULES = [
    (SHORTCUTS, "{}", True, "no custom bindings"),
    (SHORTCUTS, '{"browser.command-bar":["cmd+shift+75"]}', True, "changed command bar"),
    (SHORTCUTS, '{"workspace.3":[]}', True, "deliberate unbind"),
    (SHORTCUTS, '{"future.command":["cmd+ctrl+alt+shift+123"]}', True,
     "unknown command id stays portable"),
    (SHORTCUTS, '{"browser.command-bar":["shift+cmd+75"]}', False, "modifier order"),
    (SHORTCUTS, '{"browser.command-bar":["cmd+0"]}', False, "key code below range"),
    (SHORTCUTS, '{"browser.command-bar":["cmd+256"]}', False, "key code above range"),
    (SHORTCUTS, '{"browser.command-bar":["cmd+K"]}', False, "key must be a code"),
    (SHORTCUTS, '{"browser.command-bar":["cmd+75","cmd+75"]}', False, "duplicate accelerator"),
    (SHORTCUTS, '{"browser.command-bar":"cmd+75"}', False, "accelerators must be a list"),
    (SHORTCUTS, '{"Browser.Command":["cmd+75"]}', False, "command id is not lowercase"),
    (SHORTCUTS, '["cmd+75"]', False, "bindings must be a dictionary"),
]

# (setting id, value_json, valid, reason)
RULES = [
    (SEARCH, '"duckDuckGo"', True, "allowlisted engine"),
    (SEARCH, '"google"', True, "allowlisted engine"),
    (SEARCH, '"bing"', True, "allowlisted engine"),
    (SEARCH, '"DuckDuckGo"', False, "engine names are case-sensitive"),
    (SEARCH, '"yahoo"', False, "not allowlisted"),
    (SEARCH, "1", False, "engine must be a string"),
    (DELAY, "100", True, "lower bound inclusive"),
    (DELAY, "10000", True, "upper bound inclusive"),
    (DELAY, "99", False, "below lower bound"),
    (DELAY, "10001", False, "above upper bound"),
    (DELAY, "1500.0", True, "integral double is an integer"),
    (DELAY, "1e3", True, "exponent form of an integer"),
    (DELAY, "150.5", False, "fraction for an integer setting"),
    (DELAY, "true", False, "boolean is not a number"),
    (DELAY, '"500"', False, "string is not a number"),
    (CHARSET, '"UTF-8"', True, "canonical charset"),
    (CHARSET, '"windows-1252"', True, "canonical charset"),
    (CHARSET, '"utf-8"', False, "aliases are not admitted"),
    (CHARSET, '"latin1"', False, "aliases are not admitted"),
    (FONT, "0.5", True, "lower bound inclusive"),
    (FONT, "4.5", True, "upper bound inclusive"),
    (FONT, "2", True, "integer inside the double range"),
    (FONT, "0.49", False, "below lower bound"),
    (FONT, "4.51", False, "above upper bound"),
    (COLOR, "0", True, "exposed color"),
    (COLOR, "5", True, "exposed color"),
    (COLOR, "6", False, "deprecated low-contrast color"),
    (COLOR, "7", True, "exposed color"),
    (COLOR, "8", True, "exposed color"),
    (COLOR, "9", False, "unknown color"),
    (PREDICTION, "0", True, "prediction option"),
    (PREDICTION, "1", True, "registered default"),
    (PREDICTION, "1.0", True, "integral double"),
    (PREDICTION, "3", True, "prediction option"),
    (PREDICTION, "4", False, "unknown option"),
    (PREDICTION, "-1", False, "unknown option"),
    ("ahoi.unknown.setting", "true", False, "unknown id"),
    ("ahoi.unknown.setting", "null", False, "reset only for a known id"),
    (BOOLEAN_IDS[0], "tru", False, "not JSON"),
]
RULES += ROUTING_RULES + SHORTCUT_RULES
for spacing in SPACING:
    RULES += [(spacing, "1", True, "exposed spacing"), (spacing, "3", True, "exposed spacing"),
              (spacing, "0", False, "deprecated tight spacing"), (spacing, "4", False, "unknown")]
for setting in BOOLEAN_IDS:
    RULES += [(setting, "true", True, "boolean"), (setting, "false", True, "boolean"),
              (setting, "1", False, "number is not a boolean"),
              (setting, '"true"', False, "string is not a boolean")]
for setting in CATALOGUE:
    RULES.append((setting, "null", True, "explicit reset of a known id"))


def generate() -> dict:
    cases = []
    for index, (setting, value, valid, reason) in enumerate(RULES):
        cases.append({"name": f"{index:03d}.{setting}", "settingId": setting,
                      "valueJson": value, "valid": valid, "reason": reason})
    return {"schemaVersion": 1,
            "contract": "Ahoi browser-setting catalogue value conformance",
            "generatedBy": "tools/sync_conformance/generate_setting_value_vectors.py",
            "catalogueIds": CATALOGUE, "cases": cases}


def render(data: dict) -> str:
    return json.dumps(data, indent=2, sort_keys=True, ensure_ascii=False) + "\n"


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    text = render(generate())
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text() != text:
            print(f"{OUTPUT.relative_to(ROOT)} is stale", file=sys.stderr)
            return 1
        return 0
    OUTPUT.write_text(text)
    print(f"wrote {len(generate()['cases'])} cases to {OUTPUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
