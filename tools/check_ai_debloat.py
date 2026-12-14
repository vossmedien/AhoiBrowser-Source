#!/usr/bin/env python3
"""Fail closed when AI/Google-bloat surfaces return to AhoiBrowser.

Repository checks (always): the startup deny-list still disables every
required feature, the profile defaults keep Google Lens off (it is not
feature-locked, so a pref or policy can enable it again),
the lean GN args keep Compose out, and the 0102 patch is in the series.

Checkout checks (`--chromium-src`, run by `scripts/build-ahoi.sh` after the
overlay is applied): every deny-listed feature and defaulted pref still exists
under that name in the pinned Chromium, the 0102 postimages are present (no
Lens/AI Mode menu item, no pref- or policy-driven Lens entry point), the
AI-related settings values, the AI entry point commands in menus and context
menus, and all component updater installer policies equal the reviewed lists in
`config/ai-debloat.json`. A roll that renames a feature, adds an AI settings
value or menu command, or ships a new updater component therefore turns the
build red until reviewed. `--print-inventory` prints the current lists.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
CONFIG = ROOT / "config/ai-debloat.json"
SETTINGS_UI = "chrome/browser/ui/webui/settings/settings_ui.cc"
BLINK_FEATURES = "third_party/blink/renderer/platform/runtime_enabled_features.json5"
FEATURE_ROOTS = (
    "chrome", "components", "content", "extensions", "services",
    "third_party/blink/common", "ui",
)

DENY_LIST = re.compile(
    r"kProductDisabledFeatures\s*=\s*std::to_array<std::string_view>\(\{(.*?)\}\);",
    re.DOTALL,
)
BASE_FEATURE = re.compile(r'BASE_FEATURE\(\s*k(\w+)\s*,\s*(?:"(\w+)"\s*,)?')
BLINK_NAME = re.compile(r'^\s*name:\s*"(\w+)"', re.MULTILINE)
# Settings values that name an AI surface, whether set one by one or through
# the AI control table.
SETTINGS_KEY = re.compile(r'(?:AddBoolean\(|\{)\s*"(\w+)"\s*,')
AI_KEY = re.compile(
    r"Ai[A-Z]|Ai$|^ai|AI|Gemini|Glic|Geic|Lens|Skill|Compose|Cue|AtMemory|"
    r"Dictation|Indigo|Wallpaper|Organiz|HistorySearch"
)
INSTALLER_POLICY = re.compile(
    r"class\s+(\w+)(?:\s+final)?\s*:\s*public\s+(?:[\w:]+::)?\w*InstallerPolicy\b"
)
# Commands in menus or context menus that can open a Lens, AI Mode, Glic or
# Skills surface. Every id in the reviewed sources must be reviewed.
ENTRY_POINT_COMMAND = re.compile(r"\bIDC_[A-Z0-9_]+\b")
AI_ENTRY_POINT_MARKER = re.compile(
    r"LENS_OVERLAY|LENS_REGION|LENS_SHORTCUT|SHOW_GOOGLE_LENS|AI_MODE|GLIC|SKILLS|"
    r"GEMINI"
)
POLICY_ROOTS = ("chrome", "components")
# Chromium test sources by naming convention. Narrower than a bare `*test*`,
# which would also skip product paths such as `attestation` or `latest`.
TEST_PATHSPECS = (
    ":!*_test.*", ":!*_test_*", ":!*/test/*", ":!*/tests/*", ":!*/test_*",
    ":!*unittest*", ":!*browsertest*", ":!*uitest*", ":!*apitest*", ":!*fuzztest*",
)


def load_config(path: pathlib.Path = CONFIG) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def strip_comments(text: str) -> str:
    return re.sub(r"//[^\n]*", "", text)


def disabled_features(policy_source: str) -> list[str]:
    match = DENY_LIST.search(policy_source)
    if not match:
        return []
    return re.findall(r'"(\w+)"', strip_comments(match.group(1)))


def false_default(name: str) -> re.Pattern:
    return re.compile(
        rf"SetDefaultIfRegistered\(\s*registry\s*,\s*prefs::{name}\s*,"
        r"\s*base::Value\(false\)\s*\)"
    )


def enum_default(pref: str, value: str) -> re.Pattern:
    return re.compile(
        rf"SetDefaultIfRegistered\(\s*registry\s*,\s*{re.escape(pref)}\s*,"
        rf"\s*base::Value\(\s*static_cast<int>\(\s*{re.escape(value)}\s*\)\s*\)\s*\)"
    )


def check_repository(root: pathlib.Path, config: dict) -> list[str]:
    errors = []
    policy = (root / config["startupPolicy"]).read_text(encoding="utf-8")
    denied = disabled_features(policy)
    if not denied:
        errors.append(f"{config['startupPolicy']}: kProductDisabledFeatures not found")
    for name in config["requiredDisabledFeatures"]:
        if name not in denied:
            errors.append(f"startup policy no longer disables {name}")
    defaults = config["profileDefaults"]
    source = strip_comments((root / defaults["source"]).read_text(encoding="utf-8"))
    for name in defaults["requiredFalse"]:
        if not false_default(name).search(source):
            errors.append(f"{defaults['source']}: {name} no longer defaults to false")
    for rule in defaults.get("requiredEnumValues", []):
        if not enum_default(rule["pref"], rule["value"]).search(source):
            errors.append(
                f"{defaults['source']}: {rule['pref']} no longer defaults to {rule['value']}"
            )
    for profile in config["gnArgs"]["profiles"]:
        lines = {
            line.strip()
            for line in (root / profile).read_text(encoding="utf-8").splitlines()
        }
        for required in config["gnArgs"]["required"]:
            if required not in lines:
                errors.append(f"{profile}: missing `{required}`")
    series = (root / "patches/chromium/series").read_text(encoding="utf-8").split()
    if config["patch"]["name"] not in series:
        errors.append(f"patches/chromium/series lacks {config['patch']['name']}")
    return errors


def defined_features(src: pathlib.Path) -> set[str]:
    pathspecs = [f"{root}/*.{suffix}" for root in FEATURE_ROOTS for suffix in ("cc", "mm")]
    names = set()
    for chunk in git_grep(src, ["-h", "-A2", "BASE_FEATURE("], pathspecs).split("\n--\n"):
        joined = " ".join(line.strip() for line in chunk.splitlines())
        for derived, explicit in BASE_FEATURE.findall(joined):
            names.add(explicit or derived)
    blink = src / BLINK_FEATURES
    if blink.is_file():
        names.update(BLINK_NAME.findall(blink.read_text(encoding="utf-8")))
    return names


def git_grep(src: pathlib.Path, options: list[str], pathspecs: list[str]) -> str:
    """Searches tracked sources, or a plain tree in tests; skips test code."""
    command = ["git", "-C", str(src), "grep"]
    if not (src / ".git").exists():
        command.append("--no-index")
    command += [*options, "--", *pathspecs, *TEST_PATHSPECS, ":!*fake*", ":!*mock*"]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode not in (0, 1):
        raise RuntimeError(f"git grep failed: {result.stderr.strip()}")
    return result.stdout


def ai_settings_values(src: pathlib.Path) -> set[str]:
    settings = (src / SETTINGS_UI).read_text(encoding="utf-8")
    return {key for key in SETTINGS_KEY.findall(settings) if AI_KEY.search(key)}


def installer_policies(src: pathlib.Path) -> set[str]:
    pathspecs = [f"{root}/*.{suffix}" for root in POLICY_ROOTS for suffix in ("h", "cc")]
    files = git_grep(src, ["-l", "InstallerPolicy"], pathspecs).split()
    policies = set()
    for relative in files:
        text = (src / relative).read_text(encoding="utf-8", errors="replace")
        policies.update(INSTALLER_POLICY.findall(text))
    return policies


def ai_entry_point_commands(src: pathlib.Path, config: dict) -> set[str]:
    names: set[str] = set()
    for relative in config["entryPoints"]["sources"]:
        path = src / relative
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        names.update(
            name
            for name in ENTRY_POINT_COMMAND.findall(text)
            if AI_ENTRY_POINT_MARKER.search(name)
        )
    return names


def check_checkout(root: pathlib.Path, src: pathlib.Path, config: dict) -> list[str]:
    errors = []
    policy = (root / config["startupPolicy"]).read_text(encoding="utf-8")
    known = defined_features(src)
    for name in disabled_features(policy):
        if name not in known:
            errors.append(
                f"deny-listed feature {name} no longer exists in the checkout; "
                "find its successor and update the startup policy"
            )
    defaults = config["profileDefaults"]
    pref_names = (src / defaults["prefNames"]).read_text(encoding="utf-8")
    for name in defaults["requiredFalse"]:
        if not re.search(rf"\b{name}\[\]", pref_names):
            errors.append(
                f"defaulted pref {name} no longer exists in {defaults['prefNames']}; "
                "find its successor and update the profile defaults"
            )
    for rule in defaults.get("requiredEnumValues", []):
        header = src / rule["header"]
        text = header.read_text(encoding="utf-8") if header.is_file() else ""
        for symbol in (rule["pref"], rule["value"]):
            name = symbol.rsplit("::", 1)[-1]
            if not re.search(rf"\b{name}\b", text):
                errors.append(
                    f"defaulted value {symbol} no longer exists in {rule['header']}; "
                    "find its successor and update the profile defaults"
                )
    for relative, rules in config["patch"]["postimages"].items():
        text = (src / relative).read_text(encoding="utf-8")
        for snippet in rules["required"]:
            if snippet not in text:
                errors.append(f"{relative}: 0102 guard missing: {snippet!r}")
        for snippet in rules["forbidden"]:
            if snippet in text:
                errors.append(f"{relative}: forbidden upstream line returned: {snippet!r}")
    for relative in config["entryPoints"]["sources"]:
        if not (src / relative).is_file():
            errors.append(
                f"{relative}: AI entry point source is gone; find its successor "
                "and update config/ai-debloat.json"
            )

    errors += compare_reviewed(
        "AI settings value", ai_settings_values(src), config["reviewedAiSettingsValues"]
    )
    errors += compare_reviewed(
        "AI entry point command",
        ai_entry_point_commands(src, config),
        config["entryPoints"]["reviewedCommands"],
    )
    errors += compare_reviewed(
        "updater component installer policy",
        installer_policies(src),
        config["reviewedComponentInstallerPolicies"],
    )
    return errors


def compare_reviewed(kind: str, actual: set[str], reviewed: list[str]) -> list[str]:
    errors = [
        f"new {kind} {name}: review it, disable it if it is an AI entry point, "
        "then add it to config/ai-debloat.json"
        for name in sorted(actual - set(reviewed))
    ]
    errors += [
        f"reviewed {kind} {name} disappeared: confirm and drop it from config/ai-debloat.json"
        for name in sorted(set(reviewed) - actual)
    ]
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--chromium-src", type=pathlib.Path)
    parser.add_argument("--root", type=pathlib.Path, default=ROOT)
    parser.add_argument("--print-inventory", action="store_true")
    args = parser.parse_args(argv)
    config = load_config(args.root / "config/ai-debloat.json")
    if args.print_inventory:
        if not args.chromium_src:
            parser.error("--print-inventory needs --chromium-src")
        print(json.dumps({
            "reviewedAiSettingsValues": sorted(ai_settings_values(args.chromium_src)),
            "reviewedAiEntryPointCommands": sorted(
                ai_entry_point_commands(args.chromium_src, config)),
            "reviewedComponentInstallerPolicies": sorted(
                installer_policies(args.chromium_src)),
        }, indent=2))
        return 0
    errors = check_repository(args.root, config)
    if args.chromium_src:
        errors += check_checkout(args.root, args.chromium_src, config)
    for error in errors:
        print(f"check_ai_debloat: {error}", file=sys.stderr)
    if errors:
        return 1
    scope = "repository and checkout" if args.chromium_src else "repository"
    print(f"check_ai_debloat: {scope} clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())
