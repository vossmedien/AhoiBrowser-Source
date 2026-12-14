#!/usr/bin/env python3
"""Keep ROUTING.md honest: every named repository path must exist."""

from __future__ import annotations

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ROUTING = ROOT / "ROUTING.md"

# Paths that only appear as a prefix of a family of files (e.g. glob patterns).
_PATH_RE = re.compile(r"`([A-Za-z0-9_./-]+)`")
_FAMILY_SUFFIXES = ("*", "/")


class RoutingPathTests(unittest.TestCase):
    def test_every_routing_path_exists(self) -> None:
        text = ROUTING.read_text(encoding="utf-8")
        missing: list[str] = []
        for candidate in sorted(set(_PATH_RE.findall(text))):
            if not candidate.startswith(("apps/", "config/", "docs/",
                                         "fixtures/", "handoffs/", "outputs/",
                                         "overlay/", "patches/", "tests/",
                                         "tools/")):
                continue
            if candidate.endswith(_FAMILY_SUFFIXES) or "*" in candidate:
                if not (ROOT / candidate).exists():
                    missing.append(candidate)
                continue
            if not (ROOT / candidate).exists():
                missing.append(candidate)
        self.assertEqual([], missing, "ROUTING.md names missing paths")

    def test_routing_names_the_gates(self) -> None:
        text = ROUTING.read_text(encoding="utf-8")
        for gate in (
            "tools/source_line_budget.py",
            "tools/check_ai_debloat.py",
            "tools/requirement_audit.py",
            "scripts/apply-overlay.sh",
            "config/chromium.json",
        ):
            self.assertIn(gate, text)


if __name__ == "__main__":
    unittest.main()
