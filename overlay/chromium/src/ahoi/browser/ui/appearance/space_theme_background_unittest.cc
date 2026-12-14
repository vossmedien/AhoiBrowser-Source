// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_background.h"

#include <cstdlib>

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"

namespace ahoi::appearance {
namespace {

constexpr int kWidth = 24;
constexpr int kHeight = 120;

themes::ResolvedSpaceTheme MakeTheme(float grain_opacity) {
  themes::ResolvedSpaceTheme theme;
  theme.colors = {SkColorSetRGB(0xF0, 0xD8, 0xD0),
                  SkColorSetRGB(0xD8, 0xD8, 0xF4),
                  SkColorSetRGB(0xCC, 0xEC, 0xEE)};
  theme.positions = {0.0f, 0.5f, 1.0f};
  theme.grain_opacity = grain_opacity;
  return theme;
}

SkBitmap Paint(const themes::ResolvedSpaceTheme& theme,
               float corner_radius,
               float alpha) {
  gfx::Canvas canvas(gfx::Size(kWidth, kHeight), /*image_scale=*/1.0f,
                     /*is_opaque=*/true);
  canvas.DrawColor(SK_ColorWHITE);
  PaintSpaceTheme(&canvas, gfx::RectF(0, 0, kWidth, kHeight), corner_radius,
                  theme, alpha);
  return canvas.GetBitmap();
}

void ExpectNear(SkColor expected, SkColor actual, int tolerance) {
  EXPECT_LE(std::abs(static_cast<int>(SkColorGetR(expected)) -
                     static_cast<int>(SkColorGetR(actual))),
            tolerance);
  EXPECT_LE(std::abs(static_cast<int>(SkColorGetG(expected)) -
                     static_cast<int>(SkColorGetG(actual))),
            tolerance);
  EXPECT_LE(std::abs(static_cast<int>(SkColorGetB(expected)) -
                     static_cast<int>(SkColorGetB(actual))),
            tolerance);
}

TEST(SpaceThemeBackgroundTest, PaintsStopsTopToBottom) {
  const themes::ResolvedSpaceTheme theme = MakeTheme(0.0f);
  const SkBitmap bitmap = Paint(theme, /*corner_radius=*/0.0f, 1.0f);
  ExpectNear(theme.colors[0], bitmap.getColor(kWidth / 2, 0), 2);
  ExpectNear(theme.colors[1], bitmap.getColor(kWidth / 2, kHeight / 2), 2);
  ExpectNear(theme.colors[2], bitmap.getColor(kWidth / 2, kHeight - 1), 2);
  // Horizontal rows are uniform: the gradient runs vertically only.
  EXPECT_EQ(bitmap.getColor(0, kHeight / 3),
            bitmap.getColor(kWidth - 1, kHeight / 3));
}

TEST(SpaceThemeBackgroundTest, ClipsToTheCornerRadius) {
  const SkBitmap bitmap = Paint(MakeTheme(0.0f), /*corner_radius=*/10.0f, 1.0f);
  EXPECT_EQ(SK_ColorWHITE, bitmap.getColor(0, 0));
  EXPECT_EQ(SK_ColorWHITE, bitmap.getColor(kWidth - 1, kHeight - 1));
  EXPECT_NE(SK_ColorWHITE, bitmap.getColor(kWidth / 2, kHeight / 2));
}

TEST(SpaceThemeBackgroundTest, AlphaBlendsOverWhatIsBelow) {
  const themes::ResolvedSpaceTheme theme = MakeTheme(0.0f);
  EXPECT_EQ(SK_ColorWHITE, Paint(theme, 0.0f, 0.0f).getColor(kWidth / 2, 0));
  const SkColor half = Paint(theme, 0.0f, 0.5f).getColor(kWidth / 2, 0);
  // Halfway between white and the top stop (0xF0, 0xD8, 0xD0).
  ExpectNear(SkColorSetRGB(0xF8, 0xEC, 0xE8), half, 3);
}

TEST(SpaceThemeBackgroundTest, GrainIsDeterministicAndBounded) {
  const gfx::ImageSkia& tile = GetSpaceThemeGrainTile();
  EXPECT_EQ(&tile, &GetSpaceThemeGrainTile());
  const SkBitmap* bitmap = tile.bitmap();
  ASSERT_TRUE(bitmap);
  ASSERT_EQ(kSpaceThemeGrainTileSize, bitmap->width());
  ASSERT_EQ(kSpaceThemeGrainTileSize, bitmap->height());
  int dark = 0;
  int light = 0;
  for (int y = 0; y < bitmap->height(); ++y) {
    for (int x = 0; x < bitmap->width(); ++x) {
      const SkColor color = bitmap->getColor(x, y);
      if (SkColorGetA(color) == 0) {
        continue;
      }
      (SkColorGetR(color) < 0x80 ? dark : light)++;
    }
  }
  // Roughly balanced black and white specks.
  EXPECT_GT(dark, 1500);
  EXPECT_GT(light, 1500);

  // With full grain no pixel moves further than the grain opacity allows
  // (8 % of 255, plus rounding) from the plain gradient.
  const themes::ResolvedSpaceTheme plain = MakeTheme(0.0f);
  const SkBitmap without = Paint(plain, 0.0f, 1.0f);
  const SkBitmap with =
      Paint(MakeTheme(themes::kSpaceThemeMaxGrainOpacity), 0.0f, 1.0f);
  bool any_difference = false;
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const SkColor a = without.getColor(x, y);
      const SkColor b = with.getColor(x, y);
      any_difference |= a != b;
      ExpectNear(a, b, 22);
    }
  }
  EXPECT_TRUE(any_difference);
}

}  // namespace
}  // namespace ahoi::appearance
