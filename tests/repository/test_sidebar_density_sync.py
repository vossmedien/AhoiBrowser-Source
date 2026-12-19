"""Standard sidebar row height stays in sync across token, density and tests.

Issue #54 (13 November 2026): the user found 32dp tab rows too low; standard
density now has a 40dp surface and a 2dp gap. Compact stays lower, comfortable higher.
"""

import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
UI = ROOT / "overlay/chromium/src/ahoi/browser/ui"


def text(relative: str) -> str:
    return (UI / relative).read_text(encoding="utf-8")


class SidebarDensitySyncTest(unittest.TestCase):
    STANDARD_ROW_HEIGHT = 42

    def standard_row_height(self) -> int:
        match = re.search(
            r"inline constexpr int kSidebarTabRowHeight = (\d+);",
            text("visual_style.h"),
        )
        self.assertIsNotNone(match)
        return int(match.group(1))

    def test_standard_rows_are_42_high(self):
        self.assertEqual(self.STANDARD_ROW_HEIGHT, self.standard_row_height())

    def test_density_variants_bracket_the_standard_row(self):
        density = text("appearance/sidebar_density.h")
        compact = re.search(r"case SidebarDensity::kCompact:\s*return \{(\d+),", density)
        comfortable = re.search(
            r"case SidebarDensity::kComfortable:\s*return \{(\d+),", density
        )
        self.assertIsNotNone(compact)
        self.assertIsNotNone(comfortable)
        self.assertIn("return {visual_style::kSidebarTabRowHeight,", density)
        standard = self.standard_row_height()
        self.assertLess(int(compact.group(1)), standard)
        self.assertGreater(int(comfortable.group(1)), standard)

    def test_unit_tests_expect_the_same_standard_row(self):
        unittest_source = text("sidebar/sidebar_tab_density_unittest.cc")
        self.assertIn(
            f"EXPECT_EQ({self.standard_row_height()}, "
            "visual_style::kSidebarTabRowHeight);",
            unittest_source,
        )
        self.assertIn(
            "kRowHeight = visual_style::kSidebarTabRowHeight",
            text("sidebar/sidebar_tree_row_view.h"),
        )


if __name__ == "__main__":
    unittest.main()
