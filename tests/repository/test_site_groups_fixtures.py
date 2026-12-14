import copy
import importlib.util
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
CHECKER = ROOT / "tools/site_groups/check_fixtures.py"
CASES = ROOT / "fixtures/site-groups/matching-cases.json"


def load_checker():
    spec = importlib.util.spec_from_file_location("site_groups_check", CHECKER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


checker = load_checker()


class SiteGroupsFixtureTests(unittest.TestCase):
    def setUp(self):
        self.schema = json.loads(
            (ROOT / "schemas/site-groups.schema.json").read_text("utf-8"))
        self.base = json.loads(
            (ROOT / "fixtures/site-groups/base-set.json").read_text("utf-8"))

    def test_committed_fixtures_pass_reference_checker(self):
        errors, counts = checker.check(ROOT)
        self.assertEqual([], errors)
        self.assertGreaterEqual(counts["match"] + counts["threshold"], 30)

    def test_cli_reports_success(self):
        result = subprocess.run([sys.executable, str(CHECKER)], cwd=ROOT,
                                check=False, capture_output=True, text=True)
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn("site-groups fixtures OK", result.stdout)

    def test_schema_rejects_invalid_settings(self):
        invalid = {
            "threshold one": lambda d: d.update(threshold=1),
            "threshold eleven": lambda d: d.update(threshold=11),
            "unknown color": lambda d: d["rules"][0].update(color="black"),
            "uppercase domain": lambda d: d["rules"][0].update(
                domains=["YouTube.com"]),
            "domain with path": lambda d: d["rules"][0].update(
                domains=["youtube.com/watch"]),
            "single label": lambda d: d["rules"][0].update(domains=["youtube"]),
            "unicode domain": lambda d: d["rules"][0].update(
                domains=["bücher.de"]),
            "missing origin": lambda d: d["rules"][0].pop("origin"),
            "extra field": lambda d: d["rules"][0].update(icon="x"),
            "bad space id": lambda d: d["rules"][0].update(spaces=["A"]),
            "empty domains": lambda d: d["rules"][0].update(domains=[]),
        }
        for name, mutate in invalid.items():
            with self.subTest(name):
                document = copy.deepcopy(self.base)
                mutate(document)
                self.assertNotEqual(
                    [], checker.validate_settings(document, self.schema, name))

    def test_same_origin_duplicate_domain_is_rejected(self):
        document = copy.deepcopy(self.base)
        document["rules"][1]["domains"].append("youtube.com")
        errors = checker.validate_settings(document, self.schema, "dup")
        self.assertTrue(any("SG-M3" in error for error in errors), errors)

    def test_user_rule_may_shadow_base_domain(self):
        document = copy.deepcopy(self.base)
        document["rules"].append({
            "id": "user-videos", "kind": "site", "name": "Videos",
            "domains": ["youtube.com"], "color": "red", "enabled": True,
            "origin": "user"})
        self.assertEqual(
            [], checker.validate_settings(document, self.schema, "shadow"))

    def test_least_specific_matcher_fails_sg_m2(self):
        # Red counter-check: a planner that lets the first/broader rule win
        # must be caught by the shared fixture.
        original = checker.match_rule

        def broadest_first(host, space, rules):
            if host is None:
                return None
            for rule in rules:
                if rule["enabled"] and (not rule.get("spaces")
                                        or space in rule["spaces"]):
                    if any(checker._domain_matches(host, d)
                           for d in rule["domains"]):
                        return rule
            return None

        checker.match_rule = broadest_first
        try:
            errors, _ = checker.check(ROOT)
        finally:
            checker.match_rule = original
        self.assertTrue(any(error.startswith("M30:") for error in errors),
                        errors)

    def test_tampered_expectation_is_reported(self):
        with tempfile.TemporaryDirectory() as temp:
            root = pathlib.Path(temp)
            for relative in ("schemas", "fixtures/site-groups"):
                shutil.copytree(ROOT / relative, root / relative)
            cases_path = root / "fixtures/site-groups/matching-cases.json"
            cases = json.loads(cases_path.read_text("utf-8"))
            cases["matchCases"][3]["expectedRule"] = "base-youtube"
            cases["thresholdCases"][1]["threshold"] = 4
            cases_path.write_text(json.dumps(cases), encoding="utf-8")
            errors, _ = checker.check(root)
        self.assertTrue(any(error.startswith("M04:") for error in errors))
        self.assertTrue(any(error.startswith("T02:") for error in errors))

    def test_base_set_matches_decision_d4(self):
        self.assertEqual(
            checker.EXPECTED_BASE_SET,
            {rule["id"]: (rule["kind"], rule["name"], rule["domains"])
             for rule in self.base["rules"]})
        self.assertEqual(0, self.base["threshold"])


if __name__ == "__main__":
    unittest.main()
