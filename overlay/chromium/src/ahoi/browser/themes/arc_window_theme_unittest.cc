// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/arc_window_theme.h"

#include <vector>

#include "base/test/values_test_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::themes {
namespace {

// Shape of a current Arc `customInfo.windowTheme` with a single colour and
// grain, taken from a real StorableSidebar.json (keys and nesting only; the
// colour values are invented).
constexpr char kArcSingleColourTheme[] = R"json({
  "background": {"single": {"_0": {
    "contentOverBackgroundAppearance": "dark",
    "isVibrant": false,
    "style": {"color": {"_0": {"blendedSingleColor": {"_0": {
      "color": {"red": 0.2, "green": 0.4, "blue": 0.6, "alpha": 1,
                "colorSpace": "extendedSRGB"},
      "modifiers": {"intensityFactor": 1, "noiseFactor": 0.05,
                    "overlay": "grain"},
      "translucencyStyle": "light"
    }}}}}
  }}},
  "primaryColorPalette": {
    "midTone": {"red": 0.9, "green": 0.1, "blue": 0.1, "alpha": 1,
                "colorSpace": "extendedSRGB"}
  },
  "semanticColorPalette": {"appearanceBased": {"light": {}, "dark": {}}}
})json";

// Arc's gradient case. Its key names follow the single-colour case
// (`blendedGradient` beside `blendedSingleColor`); no real gradient file was
// available, so the reader also accepts {"color": ...} wrapped entries.
constexpr char kArcGradientTheme[] = R"json({
  "background": {"single": {"_0": {
    "style": {"color": {"_0": {"blendedGradient": {"_0": {
      "baseColors": [
        {"red": 1, "green": 0, "blue": 0, "alpha": 1,
         "colorSpace": "extendedSRGB"},
        {"color": {"red": 0, "green": 0, "blue": 1, "alpha": 0.5,
                   "colorSpace": "extendedSRGB"}},
        {"red": 0, "green": 1, "blue": 0, "alpha": 1, "colorSpace": "sRGB"},
        {"red": 1, "green": 1, "blue": 1, "alpha": 1, "colorSpace": "sRGB"}
      ],
      "modifiers": {"intensityFactor": 0.5, "noiseFactor": 0.42,
                    "overlay": "grain"}
    }}}}}
  }}}
})json";

TEST(ArcWindowThemeTest, ReadsSingleColourWithGrain) {
  const std::optional<SpaceTheme> theme = SpaceThemeFromArcWindowTheme(
      base::test::ParseJsonDict(kArcSingleColourTheme));
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ(std::vector<SkColor>{SkColorSetRGB(0x33, 0x66, 0x99)},
            theme->stops);
  EXPECT_EQ(5, theme->grain_percent);
  EXPECT_FALSE(theme->IsGradient());
}

TEST(ArcWindowThemeTest, ReadsUpToThreeGradientColours) {
  const std::optional<SpaceTheme> theme = SpaceThemeFromArcWindowTheme(
      base::test::ParseJsonDict(kArcGradientTheme));
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{SkColorSetRGB(0xFF, 0x00, 0x00),
                                  SkColorSetRGB(0x00, 0x00, 0xFF),
                                  SkColorSetRGB(0x00, 0xFF, 0x00)}),
            theme->stops);
  EXPECT_EQ(42, theme->grain_percent);
}

TEST(ArcWindowThemeTest, MapsExtendedAndDisplayP3ColoursIntoSrgb) {
  const std::optional<SpaceTheme> extended =
      SpaceThemeFromArcWindowTheme(base::test::ParseJsonDict(R"json({
        "background": {"single": {"_0": {"style": {"color": {"_0": {
          "blendedSingleColor": {"_0": {"color": {
            "red": 1.2, "green": -0.1, "blue": 0.0,
            "colorSpace": "extendedSRGB"}}}}}}}}}
      })json"));
  ASSERT_TRUE(extended.has_value());
  // Brighter than sRGB red: the mapping keeps its lightness and hue and gives
  // up chroma, so the result is a light, still clearly red, opaque colour.
  const SkColor red = extended->accent();
  EXPECT_EQ(SK_AlphaOPAQUE, SkColorGetA(red));
  EXPECT_EQ(0xFFu, SkColorGetR(red));
  EXPECT_GT(SkColorGetR(red), SkColorGetG(red) + 0x60u);
  EXPECT_GT(SkColorGetR(red), SkColorGetB(red) + 0x60u);

  const std::optional<SpaceTheme> p3 =
      SpaceThemeFromArcWindowTheme(base::test::ParseJsonDict(R"json({
        "background": {"single": {"_0": {"style": {"color": {"_0": {
          "blendedSingleColor": {"_0": {"color": {
            "red": 1, "green": 1, "blue": 1,
            "colorSpace": "displayP3"}}}}}}}}}
      })json"));
  ASSERT_TRUE(p3.has_value());
  EXPECT_EQ(SK_ColorWHITE, p3->accent());
}

TEST(ArcWindowThemeTest, FallsBackToMidToneAndIgnoresOtherOverlays) {
  // The real-format test data of the Arc importer carries an empty
  // `blendedSingleColor`; the palette's mid tone is the only colour then.
  const std::optional<SpaceTheme> theme =
      SpaceThemeFromArcWindowTheme(base::test::ParseJsonDict(R"json({
        "background": {"single": {"_0": {
          "style": {"color": {"_0": {"blendedSingleColor": {}}}},
          "contentOverBackgroundAppearance": "dark", "isVibrant": false}}},
        "primaryColorPalette": {"midTone": {
          "red": 0.2, "green": 0.6, "blue": 0.4, "alpha": 1,
          "colorSpace": "extendedSRGB"}}
      })json"));
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ(std::vector<SkColor>{SkColorSetRGB(0x33, 0x99, 0x66)},
            theme->stops);
  EXPECT_EQ(0, theme->grain_percent);

  const std::optional<SpaceTheme> no_grain =
      SpaceThemeFromArcWindowTheme(base::test::ParseJsonDict(R"json({
        "background": {"single": {"_0": {"style": {"color": {"_0": {
          "blendedSingleColor": {"_0": {
            "color": {"red": 0, "green": 0, "blue": 0},
            "modifiers": {"overlay": "none", "noiseFactor": 0.9}}}}}}}}}
      })json"));
  ASSERT_TRUE(no_grain.has_value());
  EXPECT_EQ(0, no_grain->grain_percent);
}

TEST(ArcWindowThemeTest, ReturnsNothingWithoutAUsableColour) {
  const char* const kUnusable[] = {
      R"json({})json",
      R"json({"background": {"single": {"_0": {}}}})json",
      R"json({"primaryColorPalette": {"midTone": {"red": 1}}})json",
      R"json({"primaryColorPalette": {"midTone": {
        "red": "1", "green": 0, "blue": 0}}})json",
      R"json({"background": {"single": {"_0": {"style": {"color": {"_0": {
        "blendedGradient": {"_0": {"baseColors": [1, "x", {}]}}}}}}}}})json",
  };
  for (const char* json : kUnusable) {
    EXPECT_FALSE(SpaceThemeFromArcWindowTheme(base::test::ParseJsonDict(json))
                     .has_value())
        << json;
  }
}

}  // namespace
}  // namespace ahoi::themes
