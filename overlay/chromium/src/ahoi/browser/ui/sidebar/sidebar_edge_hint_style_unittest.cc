// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_edge_hint_style.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/color_utils.h"

namespace ahoi::sidebar {
namespace {

SkColor Composite(SkColor color, float opacity, SkColor page) {
  return color_utils::AlphaBlend(color, page,
                                 static_cast<float>(opacity));
}

// #106: the user saw no hint at the left edge. At rest the line must hold
// 3:1 (WCAG 1.4.11) on white and on black pages for any Space colour,
// including very light, very dark and saturated ones.
TEST(SidebarEdgeHintStyleTest, RestingLineHoldsThreeToOneOnWhiteAndBlack) {
  const SkColor accents[] = {
      SkColorSetRGB(0x1f, 0x8f, 0xa0), SkColorSetRGB(0x0a, 0x84, 0xff),
      SkColorSetRGB(0xff, 0xd6, 0x0a), SkColorSetRGB(0x1c, 0x2a, 0x6b),
      SkColorSetRGB(0xff, 0x3b, 0x30), SkColorSetRGB(0x34, 0xc7, 0x59),
      SkColorSetRGB(0xaf, 0x52, 0xde), SK_ColorWHITE,
      SK_ColorBLACK,                   SkColorSetRGB(0x8e, 0x8e, 0x93),
  };
  for (SkColor accent : accents) {
    SCOPED_TRACE(testing::Message() << std::hex << accent);
    const SkColor line = EdgeHintColor(accent);
    EXPECT_GE(color_utils::GetContrastRatio(line, SK_ColorWHITE),
              kEdgeHintMinimumOpaqueContrast - 0.05f);
    EXPECT_GE(color_utils::GetContrastRatio(line, SK_ColorBLACK),
              kEdgeHintMinimumOpaqueContrast - 0.05f);
    for (SkColor page : {SK_ColorWHITE, SK_ColorBLACK}) {
      EXPECT_GE(color_utils::GetContrastRatio(
                    Composite(line, kEdgeHintRestOpacity, page), page),
                3.0f);
    }
  }
}

TEST(SidebarEdgeHintStyleTest, KeepsAMidToneAccentUnchanged) {
  // Already 4:1 against both: the Space colour stays as chosen.
  const SkColor accent = SkColorSetRGB(0xaf, 0x52, 0xde);
  EXPECT_EQ(EdgeHintColor(accent), accent);
}

TEST(SidebarEdgeHintStyleTest, RestsCentredAndStretchesOnApproach) {
  const gfx::Size zone(5, 1000);
  const EdgeHintLine rest = ComputeEdgeHintLine(
      zone, /*trailing_edge=*/false, /*fullscreen=*/false, /*approach=*/0.0f,
      /*presence=*/1.0f, /*reduced_motion=*/false);
  EXPECT_EQ(rest.line, gfx::RectF(0, 290, kEdgeHintLineWidth, 420));
  EXPECT_FLOAT_EQ(rest.opacity, kEdgeHintRestOpacity);

  const EdgeHintLine near = ComputeEdgeHintLine(zone, false, false, 1.0f,
                                                1.0f, false);
  EXPECT_EQ(near.line, gfx::RectF(0, 0, kEdgeHintLineWidth, 1000));
  EXPECT_FLOAT_EQ(near.opacity, kEdgeHintApproachOpacity);
  EXPECT_EQ(near.glow, gfx::RectF(0, 0, 5, 1000));
}

TEST(SidebarEdgeHintStyleTest, ReducedMotionChangesOnlyOpacity) {
  const gfx::Size zone(5, 1000);
  const EdgeHintLine near = ComputeEdgeHintLine(zone, false, false, 1.0f,
                                                1.0f, /*reduced_motion=*/true);
  EXPECT_EQ(near.line.height(), 420);
  EXPECT_FLOAT_EQ(near.opacity, kEdgeHintApproachOpacity);
}

TEST(SidebarEdgeHintStyleTest, FullscreenInsetAndTrailingEdge) {
  const gfx::Size zone(5, 100);
  EXPECT_EQ(ComputeEdgeHintLine(zone, false, /*fullscreen=*/true, 0, 1, false)
                .line.x(),
            kEdgeHintFullscreenInset);
  EXPECT_EQ(ComputeEdgeHintLine(zone, /*trailing_edge=*/true, false, 0, 1,
                                false)
                .line.right(),
            5);
  EXPECT_EQ(ComputeEdgeHintLine(zone, true, true, 0, 1, false).line.right(),
            5 - kEdgeHintFullscreenInset);
}

TEST(SidebarEdgeHintStyleTest, FadesOutWhileTheCardIsShown) {
  EXPECT_FLOAT_EQ(ComputeEdgeHintLine(gfx::Size(5, 100), false, false, 1.0f,
                                      /*presence=*/0.0f, false)
                      .opacity,
                  0.0f);
}

TEST(SidebarEdgeHintStyleTest, ApproachStartsTwentyFourPointsFromTheEdge) {
  const gfx::Size zone(5, 400);
  EXPECT_TRUE(IsPointerApproachingEdgeHint({0, 10}, zone, false));
  EXPECT_TRUE(IsPointerApproachingEdgeHint({24, 10}, zone, false));
  EXPECT_FALSE(IsPointerApproachingEdgeHint({25, 10}, zone, false));
  EXPECT_FALSE(IsPointerApproachingEdgeHint({-1, 10}, zone, false));
  EXPECT_FALSE(IsPointerApproachingEdgeHint({3, 400}, zone, false));
  // Trailing: distances count from the zone's right edge.
  EXPECT_TRUE(IsPointerApproachingEdgeHint({-19, 10}, zone, true));
  EXPECT_FALSE(IsPointerApproachingEdgeHint({-20, 10}, zone, true));
}

}  // namespace
}  // namespace ahoi::sidebar
