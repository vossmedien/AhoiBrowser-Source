// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"

#include <array>
#include <ios>
#include <optional>

#include "ahoi/browser/ui/appearance/opaque_palette.h"
#include "ahoi/browser/ui/visual_style.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"

namespace ahoi::appearance {
namespace {

constexpr std::array<SkColor, 7> kAllWorkspaceAccents = {
    visual_style::kDefaultAccent,    visual_style::kUserAccentRed,
    visual_style::kUserAccentOrange, visual_style::kUserAccentYellow,
    visual_style::kUserAccentGreen,  visual_style::kUserAccentBlue,
    visual_style::kUserAccentViolet,
};

TEST(SidebarWorkspaceAccentTest, BadgeForegroundMeetsWcagAaForAllAccents) {
  for (const bool dark : {false, true}) {
    const OpaquePalette& palette = GetOpaquePalette(dark);
    for (const SkColor accent : kAllWorkspaceAccents) {
      const SidebarWorkspaceAccentTokens tokens = ResolveSidebarWorkspaceAccent(
          accent, palette.frame, palette.selection, palette.primary_text,
          palette.secondary_text, /*high_contrast=*/false);
      EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(tokens.badge_fill));
      EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(tokens.badge_foreground));
      EXPECT_GE(color_utils::GetContrastRatio(tokens.badge_foreground,
                                              tokens.badge_fill),
                4.5f)
          << "dark=" << dark << " accent=0x" << std::hex << accent;
    }
  }
}

TEST(SidebarWorkspaceAccentTest,
     BadgeForegroundMeetsWcagAaAcrossMidLuminanceCustomColors) {
  const OpaquePalette& dark = GetOpaquePalette(true);
  constexpr std::array<SkColor, 8> kCustomEdgeAccents = {
      SkColorSetRGB(0x00, 0x00, 0x00), SkColorSetRGB(0xFF, 0xFF, 0xFF),
      SkColorSetRGB(0x75, 0x75, 0x75), SkColorSetRGB(0x77, 0x77, 0x77),
      SkColorSetRGB(0x7A, 0x7A, 0x7A), SkColorSetRGB(0x7D, 0x7D, 0x7D),
      SkColorSetRGB(0xC8, 0x5A, 0x62), SkColorSetRGB(0x52, 0x8A, 0x66),
  };
  for (const SkColor accent : kCustomEdgeAccents) {
    const SidebarWorkspaceAccentTokens tokens = ResolveSidebarWorkspaceAccent(
        accent, dark.frame, dark.selection, dark.primary_text,
        dark.secondary_text, /*high_contrast=*/false);
    EXPECT_GE(color_utils::GetContrastRatio(tokens.badge_foreground,
                                            tokens.badge_fill),
              4.5f)
        << "custom accent=0x" << std::hex << accent;
  }
}

TEST(SidebarWorkspaceAccentTest, ActivePillKeepsTextContrastInDarkAndLight) {
  for (const bool dark : {false, true}) {
    const OpaquePalette& palette = GetOpaquePalette(dark);
    for (const SkColor accent : kAllWorkspaceAccents) {
      const SidebarWorkspaceAccentTokens tokens = ResolveSidebarWorkspaceAccent(
          accent, palette.frame, palette.selection, palette.primary_text,
          palette.secondary_text, /*high_contrast=*/false);
      EXPECT_GE(color_utils::GetContrastRatio(palette.primary_text,
                                              tokens.active_pill_fill),
                4.5f);
      EXPECT_GE(color_utils::GetContrastRatio(palette.secondary_text,
                                              tokens.active_pill_fill),
                4.5f);
      EXPECT_EQ(SK_ColorTRANSPARENT, tokens.active_pill_border);
      EXPECT_GT(SkColorGetA(tokens.selector_border), 0u);
      EXPECT_GE(color_utils::GetContrastRatio(tokens.dot_active, palette.frame),
                3.0f);
    }
  }
}

TEST(SidebarWorkspaceAccentTest, DistinctAccentsProduceDistinctPillsAndDots) {
  const OpaquePalette& dark = GetOpaquePalette(true);
  const SidebarWorkspaceAccentTokens violet = ResolveSidebarWorkspaceAccent(
      visual_style::kUserAccentViolet, dark.frame, dark.selection,
      dark.primary_text, dark.secondary_text);
  const SidebarWorkspaceAccentTokens coral = ResolveSidebarWorkspaceAccent(
      visual_style::kUserAccentRed, dark.frame, dark.selection,
      dark.primary_text, dark.secondary_text);
  const SidebarWorkspaceAccentTokens petrol = ResolveSidebarWorkspaceAccent(
      visual_style::kDefaultAccent, dark.frame, dark.selection,
      dark.primary_text, dark.secondary_text);

  EXPECT_NE(violet.active_pill_fill, coral.active_pill_fill);
  EXPECT_NE(coral.active_pill_fill, petrol.active_pill_fill);
  EXPECT_NE(violet.dot_active, coral.dot_active);
  EXPECT_NE(coral.dot_active, petrol.dot_active);
  EXPECT_NE(violet.divider_tint, coral.divider_tint);
}

TEST(SidebarWorkspaceAccentTest, WashMaintainsContrastWithAndWithoutPageTint) {
  const SkColor page_tint = SkColorSetARGB(0x14, 0x22, 0x88, 0xEE);
  for (const bool dark : {false, true}) {
    const OpaquePalette& palette = GetOpaquePalette(dark);
    for (const SkColor accent : kAllWorkspaceAccents) {
      const std::optional<SidebarWorkspaceWash> standalone =
          ResolveSidebarWorkspaceWash(accent, palette.frame,
                                      palette.primary_text,
                                      palette.secondary_text, false, false);
      ASSERT_TRUE(standalone.has_value());
      EXPECT_GT(SkColorGetA(standalone->top), SkColorGetA(standalone->middle));
      EXPECT_GT(SkColorGetA(standalone->middle),
                SkColorGetA(standalone->bottom));

      const SkColor top_composite = color_utils::AlphaBlend(
          SkColorSetA(standalone->top, SK_AlphaOPAQUE), palette.frame,
          static_cast<SkAlpha>(SkColorGetA(standalone->top)));
      EXPECT_GE(
          color_utils::GetContrastRatio(palette.primary_text, top_composite),
          4.5f);
      EXPECT_GE(
          color_utils::GetContrastRatio(palette.secondary_text, top_composite),
          4.5f);

      // With page tint active, Top-Aura tapers to transparent at the bottom
      // while remaining perceptible at the top and safe over the combined tint.
      const std::optional<SidebarWorkspaceWash> with_page =
          ResolveSidebarWorkspaceWash(accent, palette.frame,
                                      palette.primary_text,
                                      palette.secondary_text, false, false,
                                      page_tint);
      ASSERT_TRUE(with_page.has_value());
      EXPECT_GT(SkColorGetA(with_page->top), 0u);
      EXPECT_EQ(SK_AlphaTRANSPARENT, SkColorGetA(with_page->bottom));
      EXPECT_LE(SkColorGetA(with_page->top), SkColorGetA(standalone->top));
    }
  }
}

TEST(SidebarWorkspaceAccentTest, WashInterpolatesSmoothlyDuringPageTintFade) {
  const OpaquePalette& dark = GetOpaquePalette(true);
  const std::optional<SidebarWorkspaceWash> none = ResolveSidebarWorkspaceWash(
      visual_style::kUserAccentViolet, dark.frame, dark.primary_text,
      dark.secondary_text, false, false, std::nullopt);
  const std::optional<SidebarWorkspaceWash> zero_alpha =
      ResolveSidebarWorkspaceWash(visual_style::kUserAccentViolet, dark.frame,
                                  dark.primary_text, dark.secondary_text, false,
                                  false, SkColorSetARGB(0x00, 0x22, 0x88, 0xEE));
  const std::optional<SidebarWorkspaceWash> half_fade =
      ResolveSidebarWorkspaceWash(visual_style::kUserAccentViolet, dark.frame,
                                  dark.primary_text, dark.secondary_text, false,
                                  false, SkColorSetARGB(0x0A, 0x22, 0x88, 0xEE));
  const std::optional<SidebarWorkspaceWash> full_fade =
      ResolveSidebarWorkspaceWash(visual_style::kUserAccentViolet, dark.frame,
                                  dark.primary_text, dark.secondary_text, false,
                                  false, SkColorSetARGB(0x14, 0x22, 0x88, 0xEE));
  ASSERT_TRUE(none.has_value() && zero_alpha.has_value() &&
              half_fade.has_value() && full_fade.has_value());
  EXPECT_EQ(none->top, zero_alpha->top);
  EXPECT_EQ(none->middle, zero_alpha->middle);
  EXPECT_EQ(none->bottom, zero_alpha->bottom);
  EXPECT_GE(SkColorGetA(zero_alpha->top), SkColorGetA(half_fade->top));
  EXPECT_GE(SkColorGetA(half_fade->top), SkColorGetA(full_fade->top));
  EXPECT_GT(SkColorGetA(half_fade->bottom), SkColorGetA(full_fade->bottom));
}

TEST(SidebarWorkspaceAccentTest, HighContrastAndReduceTransparencyAreHonored) {
  const OpaquePalette& dark = GetOpaquePalette(true);
  EXPECT_FALSE(ResolveSidebarWorkspaceWash(
                   visual_style::kUserAccentViolet, dark.frame,
                   dark.primary_text, dark.secondary_text,
                   /*high_contrast=*/true, /*reduce_transparency=*/false)
                   .has_value());

  const SidebarWorkspaceAccentTokens hc_tokens = ResolveSidebarWorkspaceAccent(
      visual_style::kUserAccentViolet, dark.frame, dark.selection,
      dark.primary_text, dark.secondary_text, /*high_contrast=*/true);
  EXPECT_EQ(dark.selection, hc_tokens.active_pill_fill);
  EXPECT_EQ(SK_ColorTRANSPARENT, hc_tokens.active_pill_border);
  EXPECT_EQ(SK_ColorTRANSPARENT, hc_tokens.selector_fill);
  EXPECT_GE(color_utils::GetContrastRatio(hc_tokens.badge_foreground,
                                          hc_tokens.badge_fill),
            4.5f);

  const std::optional<SidebarWorkspaceWash> opaque =
      ResolveSidebarWorkspaceWash(visual_style::kUserAccentViolet, dark.frame,
                                  dark.primary_text, dark.secondary_text,
                                  /*high_contrast=*/false,
                                  /*reduce_transparency=*/true);
  ASSERT_TRUE(opaque.has_value());
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(opaque->top));
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(opaque->middle));
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(opaque->bottom));
}

TEST(SidebarWorkspaceAccentTest, PaintsTopAuraStrongestAtTopOfSidebar) {
  const OpaquePalette& dark = GetOpaquePalette(true);
  const std::optional<SidebarWorkspaceWash> wash = ResolveSidebarWorkspaceWash(
      visual_style::kUserAccentViolet, dark.frame, dark.primary_text,
      dark.secondary_text, /*high_contrast=*/false,
      /*reduce_transparency=*/false);
  ASSERT_TRUE(wash.has_value());

  gfx::Canvas canvas(gfx::Size(40, 200), 1.0f, /*is_opaque=*/false);
  PaintSidebarWorkspaceWash(&canvas, gfx::RectF(0, 0, 40, 200), 0.0f, *wash);
  const SkBitmap bitmap = canvas.GetBitmap();
  EXPECT_GT(SkColorGetA(bitmap.getColor(20, 4)),
            SkColorGetA(bitmap.getColor(20, 195)));
}

}  // namespace
}  // namespace ahoi::appearance
