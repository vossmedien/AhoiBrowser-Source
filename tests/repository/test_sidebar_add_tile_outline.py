"""The quick-access add tile keeps the design's dashed outline (issue #50).

Commits 64fa9621 and d22605de removed the outline twice. The unit test in
sidebar_favorites_view_unittest.cc only runs with a Chromium build, so this
repository check keeps the resting outline and the quiet hover in place.
"""

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SIDEBAR = ROOT / "overlay/chromium/src/ahoi/browser/ui/sidebar"


def text(name: str) -> str:
    return (SIDEBAR / name).read_text(encoding="utf-8")


class SidebarAddTileOutlineTest(unittest.TestCase):
    def test_add_tile_rests_with_a_dashed_outline(self):
        source = text("sidebar_favorites_view.cc")
        self.assertIn("class DashedTileBorder final : public views::Border", source)
        self.assertIn("cc::PathEffect::MakeDash(", source)
        self.assertIn("SetBorder(std::make_unique<DashedTileBorder>())", source)
        self.assertIn("add->SetQuiet(true);", source)
        # Derived from a semantic role, never hard-wired white.
        self.assertIn("colors->GetColor(visual_style::kMutedText)", source)
        self.assertNotIn("SK_ColorWHITE", source)

    def test_add_tile_hover_is_a_translucent_tint(self):
        source = text("sidebar_favorites_view.cc")
        start = source.index("void UpdateQuietPresentation()")
        quiet = source[start : source.index("\n  }\n", start)]
        self.assertIn("visual_style::kRestingControlSurface", quiet)
        self.assertIn("visual_style::kRestingControlHoverSurface", quiet)
        self.assertNotIn("kRaisedSurface", quiet)
        self.assertNotIn("SetBorder(", quiet)
        self.assertIn("InkDropHost::InkDropMode::OFF", source)

    def test_unit_test_covers_every_state(self):
        unittest_source = text("sidebar_favorites_view_unittest.cc")
        self.assertIn("AddTileKeepsDashedOutlineInEveryState", unittest_source)
        for state in ("resting with favorites", "hovered", "pressed",
                      "focused", "resting without favorites", "disabled"):
            self.assertIn(f'expect_dashed("{state}")', unittest_source)


if __name__ == "__main__":
    unittest.main()
