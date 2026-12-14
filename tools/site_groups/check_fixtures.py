#!/usr/bin/env python3
"""Validate the shared SITEGROUPS fixtures and recompute their expectations.

Standard library only. The reference implementation below is the executable
statement of the matching semantics described in
fixtures/site-groups/matching-cases.json; the desktop (C++) and iOS (Swift)
planners must produce the same results for the same fixture.

Ceilings, deliberately accepted for a test oracle:
- The JSON Schema validator supports only the keywords used by
  schemas/site-groups.schema.json and fails loudly on any other keyword.
- Registrable domains use the fixture's public-suffix subset, not the full
  Public Suffix List; production code uses net::registry_controlled_domains.
- IDN conversion uses Python's IDNA 2003 codec; cases avoid characters where
  IDNA 2003 and UTS 46 (Chromium/WebKit) differ, such as "ß".
"""

from __future__ import annotations

import argparse
import ipaddress
import json
import pathlib
import re
import sys
import urllib.parse
from typing import Any

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCHEMA_PATH = pathlib.Path("schemas/site-groups.schema.json")
FIXTURE_DIR = pathlib.Path("fixtures/site-groups")
BASE_SET_NAME = "base-set.json"
CASES_NAME = "matching-cases.json"
MINIMUM_CASES = 30
GROUPABLE_SCHEMES = {"http", "https"}
_LABEL = re.compile(r"^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$")

# D4 shipping state, intentionally duplicated here so that an accidental
# fixture edit fails instead of silently redefining the product decision.
EXPECTED_BASE_SET = {
    "base-youtube": ("site", "YouTube", ["youtube.com"]),
    "base-reddit": ("site", "Reddit", ["reddit.com"]),
    "base-wikipedia": ("site", "Wikipedia", ["wikipedia.org"]),
    "base-x": ("site", "X", ["x.com", "twitter.com"]),
    "base-ki": ("collection", "KI", ["chatgpt.com", "claude.ai",
                                     "gemini.google.com"]),
}


class FixtureError(Exception):
    pass


# --------------------------------------------------------------------------
# Minimal JSON Schema subset validator
# --------------------------------------------------------------------------

_ANNOTATIONS = {"$schema", "$id", "title", "description", "$defs"}
_TYPES = {
    "object": dict,
    "array": list,
    "string": str,
    "boolean": bool,
}


def _is_type(value: Any, name: str) -> bool:
    if name == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if name == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    return isinstance(value, _TYPES[name])


def validate_schema(value: Any, schema: dict, root: dict, path: str = "$"
                    ) -> list[str]:
    errors: list[str] = []
    for keyword in schema:
        if keyword in _ANNOTATIONS:
            continue
        rule = schema[keyword]
        if keyword == "$ref":
            if not rule.startswith("#/$defs/"):
                raise FixtureError(f"unsupported $ref {rule}")
            errors += validate_schema(value, root["$defs"][rule[8:]], root, path)
        elif keyword == "type":
            if not _is_type(value, rule):
                errors.append(f"{path}: expected {rule}")
                return errors
        elif keyword == "const":
            if value != rule or type(value) is not type(rule):
                errors.append(f"{path}: expected constant {rule!r}")
        elif keyword == "enum":
            if value not in rule:
                errors.append(f"{path}: {value!r} not in {rule}")
        elif keyword == "anyOf":
            if all(validate_schema(value, option, root, path) for option in rule):
                errors.append(f"{path}: matches no allowed alternative")
        elif keyword == "required":
            if isinstance(value, dict):
                errors += [f"{path}: missing {key}" for key in rule
                           if key not in value]
        elif keyword == "properties":
            if isinstance(value, dict):
                for key, sub in rule.items():
                    if key in value:
                        errors += validate_schema(value[key], sub, root,
                                                  f"{path}.{key}")
        elif keyword == "additionalProperties":
            if rule is not False:
                raise FixtureError("only additionalProperties: false supported")
            if isinstance(value, dict):
                allowed = set(schema.get("properties", {}))
                errors += [f"{path}: unexpected property {key}"
                           for key in value if key not in allowed]
        elif keyword == "items":
            if isinstance(value, list):
                for index, item in enumerate(value):
                    errors += validate_schema(item, rule, root,
                                              f"{path}[{index}]")
        elif keyword in {"minItems", "maxItems"}:
            if isinstance(value, list) and not (
                    len(value) >= rule if keyword == "minItems"
                    else len(value) <= rule):
                errors.append(f"{path}: {keyword} {rule}")
        elif keyword == "uniqueItems":
            if rule and isinstance(value, list):
                encoded = [json.dumps(item, sort_keys=True) for item in value]
                if len(set(encoded)) != len(encoded):
                    errors.append(f"{path}: items are not unique")
        elif keyword in {"minLength", "maxLength"}:
            if isinstance(value, str) and not (
                    len(value) >= rule if keyword == "minLength"
                    else len(value) <= rule):
                errors.append(f"{path}: {keyword} {rule}")
        elif keyword == "pattern":
            if isinstance(value, str) and not re.search(rule, value):
                errors.append(f"{path}: {value!r} does not match pattern")
        elif keyword in {"minimum", "maximum"}:
            if _is_type(value, "number") and not (
                    value >= rule if keyword == "minimum" else value <= rule):
                errors.append(f"{path}: {keyword} {rule}")
        else:
            raise FixtureError(f"unsupported schema keyword {keyword}")
    return errors


# --------------------------------------------------------------------------
# Reference semantics
# --------------------------------------------------------------------------

def _canonical_host(host: str) -> str | None:
    """Lowercase, strip one trailing dot, convert IDN to Punycode."""
    host = host.strip().lower()
    if host.endswith("."):
        host = host[:-1]
    if not host or ".." in host:
        return None
    try:
        host = host.encode("idna").decode("ascii").lower()
    except UnicodeError:
        return None
    return host


def _is_ip_literal(host: str) -> bool:
    try:
        ipaddress.ip_address(host.strip("[]"))
    except ValueError:
        return False
    return True


def host_for_url(url: str) -> str | None:
    """Return the groupable host of a main-frame URL, or None (SG-M4)."""
    try:
        parts = urllib.parse.urlsplit(url)
    except ValueError:
        return None
    if parts.scheme.lower() not in GROUPABLE_SCHEMES:
        return None
    try:
        hostname = parts.hostname
    except ValueError:
        return None
    if not hostname:
        return None
    return _canonical_host(hostname)


def normalize_rule_domain(text: str) -> tuple[str | None, str | None]:
    """Settings input -> (canonical domain, None) or (None, error code)."""
    text = text.strip()
    if not text:
        return None, "empty"
    if "://" in text:
        scheme = text.split("://", 1)[0].lower()
        if scheme not in GROUPABLE_SCHEMES:
            return None, "scheme"
        host = host_for_url(text)
        if host is None:
            return None, "invalid"
    else:
        if "/" in text:
            return None, "path"
        host = _canonical_host(text)
        if host is None:
            return None, "invalid"
    if _is_ip_literal(host):
        return None, "ip_literal"
    labels = host.split(".")
    if not all(_LABEL.match(label) for label in labels):
        return None, "invalid"
    if len(labels) < 2:
        return None, "single_label"
    # A pasted "www." address means the site, not only its www host.
    if labels[0] == "www" and len(labels) > 2:
        labels = labels[1:]
    return ".".join(labels), None


def _domain_matches(host: str, domain: str) -> bool:
    return host == domain or host.endswith("." + domain)


def match_rule(host: str | None, space: str, rules: list[dict]
               ) -> dict | None:
    """Most specific domain wins; then user before base; then rule order."""
    if host is None:
        return None
    best: tuple[tuple[int, int, int], dict] | None = None
    for order, rule in enumerate(rules):
        if not rule["enabled"]:
            continue
        if rule.get("spaces") and space not in rule["spaces"]:
            continue
        for domain in rule["domains"]:
            if not _domain_matches(host, domain):
                continue
            key = (domain.count(".") + 1,
                   1 if rule["origin"] == "user" else 0,
                   -order)
            if best is None or key > best[0]:
                best = (key, rule)
    return best[1] if best else None


def registrable_domain(host: str | None, suffixes: set[str]) -> str | None:
    if host is None or _is_ip_literal(host):
        return None
    labels = host.split(".")
    for start in range(1, len(labels)):
        if ".".join(labels[start:]) in suffixes:
            return ".".join(labels[start - 1:])
    return None


def plan_groups(tabs: list[dict], rules: list[dict], threshold: int,
                existing_auto: dict[str, list[str]], suffixes: set[str],
                space_ids: dict[str, str]) -> dict[str, dict]:
    """Per space: ordered groups (rule order, then auto by first tab) and
    ungrouped tab indices. Tabs keep their input order inside a group."""
    result: dict[str, dict] = {}
    by_space: dict[str, list[int]] = {}
    for index, tab in enumerate(tabs):
        by_space.setdefault(tab["space"], []).append(index)
    rule_order = {rule["id"]: order for order, rule in enumerate(rules)}
    for space, indices in by_space.items():
        rule_members: dict[str, list[int]] = {}
        auto_candidates: dict[str, list[int]] = {}
        leftovers: list[int] = []
        for index in indices:
            host = host_for_url(tabs[index]["url"])
            rule = match_rule(host, space_ids[space], rules)
            if rule:
                rule_members.setdefault(rule["id"], []).append(index)
                continue
            domain = registrable_domain(host, suffixes)
            if threshold and domain:
                auto_candidates.setdefault(domain, []).append(index)
            else:
                leftovers.append(index)
        groups = [{"key": rule_id, "tabs": members} for rule_id, members in
                  sorted(rule_members.items(), key=lambda e: rule_order[e[0]])]
        previous = set(existing_auto.get(space, []))
        auto_groups = []
        for domain, members in auto_candidates.items():
            keeps = domain in previous and len(members) >= 2
            if len(members) >= threshold or keeps:
                auto_groups.append({"key": f"auto:{domain}", "tabs": members})
            else:
                leftovers.extend(members)
        auto_groups.sort(key=lambda group: group["tabs"][0])
        result[space] = {"groups": groups + auto_groups,
                         "ungrouped": sorted(leftovers)}
    return result


def find_conflict(domain: str, origin: str, rules: list[dict]) -> str | None:
    """SG-M3: a domain belongs to one rule per origin; user may shadow base."""
    for rule in rules:
        if rule["origin"] == origin and domain in rule["domains"]:
            return rule["id"]
    return None


# --------------------------------------------------------------------------
# Fixture checks
# --------------------------------------------------------------------------

def load_json(path: pathlib.Path) -> Any:
    with path.open(encoding="utf-8") as handle:
        return json.load(handle)


def validate_settings(document: dict, schema: dict, label: str) -> list[str]:
    errors = [f"{label}: {e}" for e in validate_schema(document, schema, schema)]
    if errors:
        return errors
    seen_ids: set[str] = set()
    owners: dict[tuple[str, str], str] = {}
    for rule in document["rules"]:
        rule_id = rule["id"]
        if rule_id in seen_ids:
            errors.append(f"{label}: duplicate rule id {rule_id}")
        seen_ids.add(rule_id)
        if (rule["origin"] == "base") != rule_id.startswith("base-"):
            errors.append(f"{label}: {rule_id} origin/prefix mismatch")
        for domain in rule["domains"]:
            canonical, error = normalize_rule_domain(domain)
            if error or canonical != domain:
                errors.append(f"{label}: {rule_id} domain {domain} not canonical")
            owner = owners.setdefault((rule["origin"], domain), rule_id)
            if owner != rule_id:
                errors.append(
                    f"{label}: {domain} in {owner} and {rule_id} (SG-M3)")
    return errors


def build_rule_set(spec: dict, base: dict) -> dict:
    if spec.get("extends") != BASE_SET_NAME:
        raise FixtureError(f"unsupported ruleSet base {spec.get('extends')}")
    disabled = set(spec.get("disable", []))
    rules = [dict(rule, enabled=rule["enabled"] and rule["id"] not in disabled)
             for rule in base["rules"]]
    unknown = disabled - {rule["id"] for rule in rules}
    if unknown:
        raise FixtureError(f"disable names unknown rules {sorted(unknown)}")
    rules += spec.get("add", [])
    return {"version": 1, "threshold": base["threshold"], "rules": rules}


def check(root: pathlib.Path = ROOT) -> tuple[list[str], dict[str, int]]:
    schema = load_json(root / SCHEMA_PATH)
    base = load_json(root / FIXTURE_DIR / BASE_SET_NAME)
    cases = load_json(root / FIXTURE_DIR / CASES_NAME)
    errors = validate_settings(base, schema, BASE_SET_NAME)

    actual_base = {rule["id"]: (rule["kind"], rule["name"], rule["domains"])
                   for rule in base.get("rules", [])}
    if actual_base != EXPECTED_BASE_SET:
        errors.append("base-set.json differs from decision D4")
    if base.get("threshold") != 0 or not all(
            rule.get("enabled") and rule.get("origin") == "base"
            for rule in base.get("rules", [])):
        errors.append("base-set.json must ship enabled base rules, threshold 0")
    if errors:
        return errors, {}

    space_ids = cases["spaces"]
    suffix_spec = cases["publicSuffixSubset"]
    suffixes = set(suffix_spec["icann"]) | set(suffix_spec["private"])
    rule_sets = {}
    for name, spec in cases["ruleSets"].items():
        document = build_rule_set(spec, base)
        errors += validate_settings(document, schema, f"ruleSet {name}")
        rule_sets[name] = document["rules"]

    seen_case_ids: set[str] = set()

    def register(case: dict) -> None:
        if case["id"] in seen_case_ids:
            errors.append(f"duplicate case id {case['id']}")
        seen_case_ids.add(case["id"])
        if not case.get("criteria"):
            errors.append(f"{case['id']}: missing criteria")

    for case in cases["normalizationCases"]:
        register(case)
        value, error = normalize_rule_domain(case["input"])
        if (value, error) != (case.get("expected"), case.get("error")):
            errors.append(f"{case['id']}: got {value!r}/{error!r}")

    for case in cases["conflictCases"]:
        register(case)
        got = find_conflict(case["domain"], case["origin"],
                            rule_sets[case["ruleSet"]])
        if got != case["expectedConflict"]:
            errors.append(f"{case['id']}: conflict {got!r}")

    for case in cases["matchCases"]:
        register(case)
        rule = match_rule(host_for_url(case["url"]), space_ids[case["space"]],
                          rule_sets[case["ruleSet"]])
        got = rule["id"] if rule else None
        if got != case["expectedRule"]:
            errors.append(f"{case['id']}: {case['url']} -> {got!r}, "
                          f"expected {case['expectedRule']!r}")

    for case in cases["thresholdCases"]:
        register(case)
        validate = {"type": "integer", "anyOf": [
            {"const": 0}, {"minimum": 2, "maximum": 10}]}
        if validate_schema(case["threshold"], validate, schema):
            errors.append(f"{case['id']}: invalid threshold")
        got = plan_groups(case["tabs"], rule_sets[case["ruleSet"]],
                          case["threshold"], case.get("existingAutoGroups", {}),
                          suffixes, space_ids)
        if got != case["expected"]:
            errors.append(f"{case['id']}: planned {json.dumps(got)}")

    counts = {
        "normalization": len(cases["normalizationCases"]),
        "conflict": len(cases["conflictCases"]),
        "match": len(cases["matchCases"]),
        "threshold": len(cases["thresholdCases"]),
    }
    if counts["match"] + counts["threshold"] < MINIMUM_CASES:
        errors.append(f"fewer than {MINIMUM_CASES} match/threshold cases")
    return errors, counts


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=pathlib.Path, default=ROOT,
                        help="repository root (default: this checkout)")
    args = parser.parse_args(argv)
    try:
        errors, counts = check(args.root)
    except (FixtureError, KeyError, OSError, json.JSONDecodeError) as error:
        print(f"site-groups fixture error: {error!r}", file=sys.stderr)
        return 2
    for error in errors:
        print(f"FAIL {error}", file=sys.stderr)
    if errors:
        return 1
    print("site-groups fixtures OK: " +
          ", ".join(f"{count} {kind}" for kind, count in counts.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
