// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_space_theme.h"

#include <optional>

#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/themes/space_theme_resolver.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kTeal = SkColorSetRGB(0x1F, 0xA7, 0xAE);

constexpr themes::SpaceThemeSurface kLightSurface{
    .background = SkColorSetRGB(0xE8, 0xEF, 0xF0),
    .primary_text = SkColorSetRGB(0x14, 0x1C, 0x20),
    .secondary_text = SkColorSetRGB(0x4A, 0x56, 0x5C)};

class SidebarSpaceThemeTest : public views::ViewsTestBase {};

TEST_F(SidebarSpaceThemeTest, OnlyALegibleGradientIsShown) {
  views::View host;
  SidebarSpaceTheme space_theme(&host);
  const themes::SpaceTheme gradient({kCoral, kTeal}, 0);

  space_theme.Show(gradient, kLightSurface, /*high_contrast=*/false,
                   /*animate=*/false);
  ASSERT_TRUE(space_theme.HasGradient());
  EXPECT_EQ(themes::ResolveSpaceTheme(gradient, kLightSurface, false),
            space_theme.transition_for_testing().target());

  // High contrast, one colour and no theme paint the plain surface.
  space_theme.Show(gradient, kLightSurface, /*high_contrast=*/true,
                   /*animate=*/false);
  EXPECT_FALSE(space_theme.HasGradient());
  space_theme.Show(themes::SpaceThemeFromAccent(kCoral), kLightSurface, false,
                   /*animate=*/false);
  EXPECT_FALSE(space_theme.HasGradient());
  space_theme.Show(std::nullopt, kLightSurface, false, /*animate=*/true);
  EXPECT_FALSE(space_theme.HasGradient());
  EXPECT_TRUE(space_theme.transition_for_testing().layers().empty());
}

TEST_F(SidebarSpaceThemeTest, PaintsTheGradientFromTopToBottom) {
  views::View host;
  SidebarSpaceTheme space_theme(&host);
  space_theme.Show(themes::SpaceTheme({kCoral, kTeal}, 0), kLightSurface,
                   false, /*animate=*/false);
  ASSERT_TRUE(space_theme.HasGradient());

  gfx::Canvas canvas(gfx::Size(40, 200), 1.0f, /*is_opaque=*/false);
  space_theme.Paint(&canvas, gfx::RectF(0, 0, 40, 200), 0.0f);
  const SkBitmap bitmap = canvas.GetBitmap();
  const SkColor top = bitmap.getColor(20, 2);
  const SkColor bottom = bitmap.getColor(20, 197);
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(top));
  EXPECT_NE(top, bottom);
  // Warm on top, cool below, as the stops are ordered.
  EXPECT_GT(SkColorGetR(top), SkColorGetR(bottom));
}

}  // namespace
}  // namespace ahoi::sidebar
