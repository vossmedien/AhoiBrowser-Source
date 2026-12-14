// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme_resolver.h"

#include <cmath>
#include <numbers>
#include <vector>

#include "ahoi/browser/themes/oklab.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/color_utils.h"

namespace ahoi::themes {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kViolet = SkColorSetRGB(0x7A, 0x6A, 0xE6);
constexpr SkColor kTeal = SkColorSetRGB(0x1F, 0xA7, 0xAE);

// Ahoi's opaque sidebar palette (ui/appearance/opaque_palette.cc).
constexpr SpaceThemeSurface kLightSurface = {
    .background = SkColorSetRGB(0xE8, 0xEF, 0xF0),
    .primary_text = SkColorSetRGB(0x14, 0x2D, 0x35),
    .secondary_text = SkColorSetRGB(0x4E, 0x62, 0x6A),
};
constexpr SpaceThemeSurface kDarkSurface = {
    .background = SkColorSetRGB(0x17, 0x26, 0x2C),
    .primary_text = SkColorSetRGB(0xED, 0xF4, 0xF5),
    .secondary_text = SkColorSetRGB(0xAD, 0xBF, 0xC5),
};

float Hue(SkColor color) {
  const OkLab lab = SkColorToOkLab(color);
  return std::atan2(lab.b, lab.a);
}

float HueDistance(float a, float b) {
  const float d = std::fabs(a - b);
  return std::fmin(d, 2.0f * std::numbers::pi_v<float> - d);
}

TEST(SpaceThemeResolverTest, SingleColourAndHighContrastPaintPlainSurface) {
  EXPECT_FALSE(ResolveSpaceTheme(SpaceTheme({kCoral}, 50), kLightSurface,
                                 /*high_contrast=*/false)
                   .has_value());
  EXPECT_FALSE(
      ResolveSpaceTheme(SpaceTheme(), kLightSurface, false).has_value());
  EXPECT_FALSE(ResolveSpaceTheme(SpaceTheme({kCoral, kTeal}, 0), kLightSurface,
                                 /*high_contrast=*/true)
                   .has_value());
}

TEST(SpaceThemeResolverTest, SamplesThreeStopsDenselyTopToBottom) {
  const std::optional<ResolvedSpaceTheme> resolved = ResolveSpaceTheme(
      SpaceTheme({kCoral, kViolet, kTeal}, 0), kLightSurface, false);
  ASSERT_TRUE(resolved.has_value());
  const size_t expected = 2 * kSpaceThemeSamplesPerSegment + 1;
  ASSERT_EQ(expected, resolved->colors.size());
  ASSERT_EQ(expected, resolved->positions.size());
  EXPECT_FLOAT_EQ(0.0f, resolved->positions.front());
  EXPECT_FLOAT_EQ(1.0f, resolved->positions.back());
  EXPECT_FLOAT_EQ(0.5f, resolved->positions[kSpaceThemeSamplesPerSegment]);
  for (size_t i = 1; i < resolved->positions.size(); ++i) {
    EXPECT_LT(resolved->positions[i - 1], resolved->positions[i]);
  }
  for (SkColor color : resolved->colors) {
    EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(color));
  }

  // Each stop keeps its hue at the top, middle and bottom.
  EXPECT_LT(HueDistance(Hue(kCoral), Hue(resolved->colors.front())), 0.1f);
  EXPECT_LT(HueDistance(Hue(kViolet),
                        Hue(resolved->colors[kSpaceThemeSamplesPerSegment])),
            0.1f);
  EXPECT_LT(HueDistance(Hue(kTeal), Hue(resolved->colors.back())), 0.1f);
  EXPECT_FLOAT_EQ(0.0f, resolved->grain_opacity);
}

TEST(SpaceThemeResolverTest, StaysInTheSurfaceToneForEachAppearance) {
  const SpaceTheme theme({kCoral, kTeal}, 0);
  const std::optional<ResolvedSpaceTheme> light =
      ResolveSpaceTheme(theme, kLightSurface, false);
  const std::optional<ResolvedSpaceTheme> dark =
      ResolveSpaceTheme(theme, kDarkSurface, false);
  ASSERT_TRUE(light.has_value());
  ASSERT_TRUE(dark.has_value());
  for (SkColor color : light->colors) {
    EXPECT_GT(SkColorToOkLab(color).l, 0.78f);
  }
  for (SkColor color : dark->colors) {
    EXPECT_LT(SkColorToOkLab(color).l, 0.42f);
  }
}

// V8-AK1: rows stay legible at 4.5:1 in light and dark for any user colours,
// including extreme ones, at every point of the gradient and with full grain.
TEST(SpaceThemeResolverTest, KeepsRowContrastForAnyColours) {
  std::vector<SkColor> palette = {SK_ColorBLACK,
                                  SK_ColorWHITE,
                                  SkColorSetRGB(0xFF, 0xFF, 0x00),
                                  SkColorSetRGB(0x00, 0x00, 0xFF),
                                  SkColorSetRGB(0xFF, 0x00, 0x00),
                                  SkColorSetRGB(0x00, 0xFF, 0x00),
                                  SkColorSetRGB(0xFF, 0x00, 0xFF),
                                  SkColorSetRGB(0x00, 0xFF, 0xFF),
                                  kCoral,
                                  kViolet,
                                  kTeal};
  for (const SpaceThemeSurface& surface : {kLightSurface, kDarkSurface}) {
    for (int grain : {0, 100}) {
      for (SkColor first : palette) {
        for (SkColor second : palette) {
          const std::optional<ResolvedSpaceTheme> resolved = ResolveSpaceTheme(
              SpaceTheme({first, second, kViolet}, grain), surface, false);
          ASSERT_TRUE(resolved.has_value());
          EXPECT_GE(MinimumTextContrast(*resolved, surface),
                    kSpaceThemeMinTextContrast);
        }
      }
    }
  }
}

// Painters blend neighbouring stops in sRGB, which can be darker than both
// stops; the contrast check covers those in-between colours too.
TEST(SpaceThemeResolverTest, ContrastCoversColoursBetweenStops) {
  const SpaceThemeSurface surface = {
      .background = SK_ColorWHITE,
      .primary_text = SK_ColorBLACK,
      .secondary_text = SK_ColorBLACK,
  };
  ResolvedSpaceTheme resolved;
  resolved.colors = {SkColorSetRGB(0xFF, 0x00, 0x00),
                     SkColorSetRGB(0x00, 0x6E, 0xFF)};
  resolved.positions = {0.0f, 1.0f};
  for (SkColor stop : resolved.colors) {
    ASSERT_GE(color_utils::GetContrastRatio(SK_ColorBLACK, stop),
              kSpaceThemeMinTextContrast);
  }
  // The sRGB midpoint (0x80, 0x37, 0x80) gives black text under 3:1.
  EXPECT_LT(MinimumTextContrast(resolved, surface), 3.0f);
}

TEST(SpaceThemeResolverTest, FallsBackWhenTheSurfaceCannotBeLegible) {
  // No background gives 4.5:1 against both black and mid-grey text, so the
  // theme steps aside instead of painting an illegible sidebar.
  const SpaceThemeSurface broken = {
      .background = SkColorSetRGB(0x80, 0x80, 0x80),
      .primary_text = SK_ColorBLACK,
      .secondary_text = SkColorSetRGB(0x80, 0x80, 0x80),
  };
  EXPECT_FALSE(ResolveSpaceTheme(SpaceTheme({kCoral, kTeal}, 0), broken, false)
                   .has_value());
}

TEST(SpaceThemeResolverTest, MapsGrainPercentToBoundedOpacity) {
  const std::optional<ResolvedSpaceTheme> full =
      ResolveSpaceTheme(SpaceTheme({kCoral, kTeal}, 100), kLightSurface, false);
  const std::optional<ResolvedSpaceTheme> half =
      ResolveSpaceTheme(SpaceTheme({kCoral, kTeal}, 50), kDarkSurface, false);
  const std::optional<ResolvedSpaceTheme> over =
      ResolveSpaceTheme(SpaceTheme({kCoral, kTeal}, 400), kLightSurface, false);
  ASSERT_TRUE(full && half && over);
  EXPECT_FLOAT_EQ(kSpaceThemeMaxGrainOpacity, full->grain_opacity);
  EXPECT_FLOAT_EQ(kSpaceThemeMaxGrainOpacity / 2.0f, half->grain_opacity);
  EXPECT_FLOAT_EQ(kSpaceThemeMaxGrainOpacity, over->grain_opacity);
}

TEST(SpaceThemeResolverTest, GrainCountsTowardsTheContrastFloor) {
  const SpaceTheme theme({kCoral, kTeal}, 0);
  std::optional<ResolvedSpaceTheme> resolved =
      ResolveSpaceTheme(theme, kLightSurface, false);
  ASSERT_TRUE(resolved.has_value());
  const float without_grain = MinimumTextContrast(*resolved, kLightSurface);
  resolved->grain_opacity = kSpaceThemeMaxGrainOpacity;
  EXPECT_LT(MinimumTextContrast(*resolved, kLightSurface), without_grain);
}

TEST(SpaceThemeResolverTest, IsDeterministic) {
  const SpaceTheme theme({kViolet, kCoral}, 30);
  EXPECT_EQ(ResolveSpaceTheme(theme, kDarkSurface, false),
            ResolveSpaceTheme(theme, kDarkSurface, false));
}

}  // namespace
}  // namespace ahoi::themes
