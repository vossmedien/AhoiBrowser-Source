// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/oklab.h"

#include <cmath>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::themes {
namespace {

constexpr float kTolerance = 1e-3f;

TEST(OkLabTest, MatchesReferenceValues) {
  // Reference values from Ottosson's published conversion.
  const OkLab white = SkColorToOkLab(SK_ColorWHITE);
  EXPECT_NEAR(1.0f, white.l, kTolerance);
  EXPECT_NEAR(0.0f, white.a, kTolerance);
  EXPECT_NEAR(0.0f, white.b, kTolerance);

  const OkLab black = SkColorToOkLab(SK_ColorBLACK);
  EXPECT_NEAR(0.0f, black.l, kTolerance);

  const OkLab red = SkColorToOkLab(SkColorSetRGB(0xFF, 0x00, 0x00));
  EXPECT_NEAR(0.62796f, red.l, kTolerance);
  EXPECT_NEAR(0.22486f, red.a, kTolerance);
  EXPECT_NEAR(0.12585f, red.b, kTolerance);

  const OkLab blue = SkColorToOkLab(SkColorSetRGB(0x00, 0x00, 0xFF));
  EXPECT_NEAR(0.45201f, blue.l, kTolerance);
  EXPECT_NEAR(-0.03246f, blue.a, kTolerance);
  EXPECT_NEAR(-0.31153f, blue.b, kTolerance);
}

TEST(OkLabTest, RoundTripsSrgbExactly) {
  const SkColor samples[] = {
      SK_ColorWHITE,
      SK_ColorBLACK,
      SkColorSetRGB(0xE8, 0xEF, 0xF0),
      SkColorSetRGB(0x17, 0x26, 0x2C),
      SkColorSetRGB(0x00, 0x6B, 0x73),
      SkColorSetRGB(0xE8, 0x73, 0x5A),
      SkColorSetRGB(0x7A, 0x6A, 0xE6),
      SkColorSetRGB(0xFF, 0xFF, 0x00),
      SkColorSetRGB(0x01, 0x02, 0x03),
  };
  for (SkColor color : samples) {
    EXPECT_EQ(color, OkLabToSkColor(SkColorToOkLab(color)));
  }
}

TEST(OkLabTest, IgnoresAlphaAndReturnsOpaque) {
  const SkColor translucent = SkColorSetARGB(0x40, 0x12, 0x34, 0x56);
  EXPECT_EQ(SkColorSetRGB(0x12, 0x34, 0x56),
            OkLabToSkColor(SkColorToOkLab(translucent)));
}

TEST(OkLabTest, MapsOutOfGamutByReducingChromaOnly) {
  // Very saturated green at mid lightness lies outside sRGB.
  const OkLab wild{0.6f, -0.4f, 0.2f};
  const SkColor mapped = OkLabToSkColor(wild);
  const OkLab back = SkColorToOkLab(mapped);
  EXPECT_NEAR(wild.l, back.l, 0.01f);
  EXPECT_LT(OkLabChroma(back), OkLabChroma(wild));
  // Hue is kept: the direction of (a, b) does not change.
  EXPECT_NEAR(std::atan2(wild.b, wild.a), std::atan2(back.b, back.a), 0.03f);

  // Lightness outside [0, 1] clamps to white and black.
  EXPECT_EQ(SK_ColorWHITE, OkLabToSkColor({1.5f, 0.0f, 0.0f}));
  EXPECT_EQ(SK_ColorBLACK, OkLabToSkColor({-0.5f, 0.0f, 0.0f}));
}

TEST(OkLabTest, MixKeepsComplementaryMidpointColourful) {
  const SkColor blue = SkColorSetRGB(0x00, 0x00, 0xFF);
  const SkColor yellow = SkColorSetRGB(0xFF, 0xFF, 0x00);
  EXPECT_EQ(blue, MixInOkLab(blue, yellow, 0.0f));
  EXPECT_EQ(yellow, MixInOkLab(blue, yellow, 1.0f));
  EXPECT_EQ(blue, MixInOkLab(blue, yellow, -1.0f));
  EXPECT_EQ(yellow, MixInOkLab(blue, yellow, 2.0f));

  // The OKLab midpoint is perceptually halfway in lightness, unlike the
  // sRGB midpoint (0x80, 0x80, 0x80), which is too dark.
  const OkLab mid = SkColorToOkLab(MixInOkLab(blue, yellow, 0.5f));
  const OkLab from = SkColorToOkLab(blue);
  const OkLab to = SkColorToOkLab(yellow);
  EXPECT_NEAR((from.l + to.l) / 2.0f, mid.l, 0.01f);
  EXPECT_GT(mid.l, SkColorToOkLab(SkColorSetRGB(0x80, 0x80, 0x80)).l);
}

TEST(OkLabTest, LimitsChromaAndKeepsHue) {
  const OkLab color{0.7f, 0.12f, -0.09f};
  const OkLab limited = LimitOkLabChroma(color, 0.05f);
  EXPECT_NEAR(0.05f, OkLabChroma(limited), 1e-5f);
  EXPECT_FLOAT_EQ(color.l, limited.l);
  EXPECT_NEAR(std::atan2(color.b, color.a), std::atan2(limited.b, limited.a),
              1e-5f);
  EXPECT_EQ(color, LimitOkLabChroma(color, 0.5f));
  EXPECT_EQ((OkLab{0.4f, 0.0f, 0.0f}),
            LimitOkLabChroma({0.4f, 0.0f, 0.0f}, 0.0f));
}

}  // namespace
}  // namespace ahoi::themes
