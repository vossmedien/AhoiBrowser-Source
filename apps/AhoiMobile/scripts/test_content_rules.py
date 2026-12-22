"""Small regressions for the offline #3 filter boundary. No network or device."""
import importlib.util
import json
from pathlib import Path
import re
import tempfile
import unittest
from unittest.mock import Mock

spec = importlib.util.spec_from_file_location(
    "content_rules", Path(__file__).with_name("build-content-rules.py"))
rules = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rules)


class ContentRulesTests(unittest.TestCase):
    def test_cloudkit_development_build_includes_rules_but_distribution_does_not(self):
        preparation = Path(__file__).with_name("prepare-content-blocker.sh").read_text()
        self.assertIn(
            "CloudKitDevelopment:CloudKitDevelopment", preparation
        )
        self.assertNotIn("TestFlightBootstrap:TestFlightBootstrap", preparation)
        self.assertNotIn("ReleasePostGrant:ReleasePostGrant", preparation)

    def test_only_unconditional_hosts_and_no_exempt_domains(self):
        lines = ["||ads.example^", "||ads.example^", "||keep.example^",
                 "@@||img.keep.example^$image", "||x.whitelist.example^",
                 "@@||whitelist.example^", "||disabled.example^",
                 "||disabled.example^$badfilter", "!#if env_chromium",
                 "||chrome.example^", "!#endif", "||example.org/path$all",
                 "||example.org^$script", "site.test##.banner", "||*.test^"]
        self.assertEqual(["ads.example", "other.example"], rules.hosts({
            "easylist": lines, "urlhaus-1": ["other.example", "host/path"]}))
        with self.assertRaises(ValueError):
            rules.hosts({"easylist": ["!#if env_chromium"]})

    def test_block_is_limited_to_third_party_resource_hosts(self):
        rule = rules.rule("ads.example")
        trigger = rule["trigger"]
        self.assertEqual({"type": "block"}, rule["action"])
        self.assertEqual(["third-party"], trigger["load-type"])
        self.assertNotIn("document", trigger["resource-type"])
        for url in ["https://ads.example/", "http://cdn.ads.example:80/"]:
            self.assertRegex(url, trigger["url-filter"])
        for url in ["https://notads.example/", "https://ads.example.safe.org/",
                    "https://safe.org/ads.example/", "https://ads.example@safe.org/"]:
            self.assertNotRegex(url, trigger["url-filter"])
        self.assertFalse(re.match(rules.rule("192.0.2.1")["trigger"]["url-filter"],
                                  "https://x.192.0.2.1/"))

    def test_rejects_bad_pin_before_opening_archive(self):
        with tempfile.TemporaryDirectory() as work:
            package = Path(work) / "filter.crx"
            package.write_bytes(b"test")
            with self.assertRaisesRegex(ValueError, "digest"):
                rules.verified_archive(package, {"size": 4, "sha256": "0" * 64})

    def test_deterministic_generation_and_no_replacement_on_invalid_sources(self):
        entries = {name: {"content": "filters", "contentURL": [path]}
                   for name, path in rules.SOURCES.items()}
        archive = Mock()
        archive.read.side_effect = lambda name: (json.dumps(entries).encode()
            if name == "assets/assets.json" else b"||b.example^\n||a.example^")
        with tempfile.TemporaryDirectory() as work:
            output = Path(work) / "rules.json"
            rules.generate(archive, output)
            first = output.read_bytes()
            self.assertEqual([rules.rule("a.example"), rules.rule("b.example")],
                             json.loads(first))
            entries["easylist"]["off"] = True
            with self.assertRaisesRegex(ValueError, "unapproved"):
                rules.generate(archive, output)
            self.assertEqual(first, output.read_bytes())


if __name__ == "__main__":
    unittest.main()
