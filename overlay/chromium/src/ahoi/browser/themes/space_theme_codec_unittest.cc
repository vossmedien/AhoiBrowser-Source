// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme_codec.h"

#include <cstdint>
#include <optional>
#include <vector>

#include "base/test/values_test_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::themes {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kViolet = SkColorSetRGB(0x7A, 0x6A, 0xE6);
constexpr SkColor kTeal = SkColorSetRGB(0x1F, 0xA7, 0xAE);

int AsWireInt(SkColor color) {
  return static_cast<int>(static_cast<uint32_t>(color));
}

TEST(SpaceThemeCodecTest, WritesTheDocumentedShape) {
  const std::optional<base::DictValue> written =
      SpaceThemeToValue(SpaceTheme({kCoral, kViolet, kTeal}, 35));
  ASSERT_TRUE(written.has_value());
  const base::DictValue& value = *written;
  EXPECT_EQ(kSpaceThemeSchemaVersion, value.FindInt(kSpaceThemeVersionKey));
  EXPECT_EQ(35, value.FindInt(kSpaceThemeGrainKey));
  const base::ListValue* stops = value.FindList(kSpaceThemeStopsKey);
  ASSERT_TRUE(stops);
  ASSERT_EQ(3u, stops->size());
  // Same signed 32-bit encoding as `accent_argb`; opaque colours are
  // negative integers on the wire.
  EXPECT_EQ(AsWireInt(kCoral), (*stops)[0].GetInt());
  EXPECT_LT((*stops)[0].GetInt(), 0);
  EXPECT_EQ(AsWireInt(kTeal), (*stops)[2].GetInt());
}

TEST(SpaceThemeCodecTest, RoundTrips) {
  for (const SpaceTheme& theme :
       {SpaceTheme({kCoral}, 0), SpaceTheme({kCoral, kTeal}, 100),
        SpaceTheme({kViolet, kCoral, kTeal}, 7)}) {
    const std::optional<base::DictValue> value = SpaceThemeToValue(theme);
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(theme, SpaceThemeFromValue(*value));
  }
}

TEST(SpaceThemeCodecTest, WritesOnlyNormalizedThemes) {
  // A theme without stops writes nothing; the caller omits the field.
  EXPECT_FALSE(SpaceThemeToValue(SpaceTheme()).has_value());

  const std::optional<base::DictValue> value = SpaceThemeToValue(SpaceTheme(
      {SkColorSetA(kCoral, 0x20), kViolet, kTeal, SK_ColorBLACK}, 140));
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(kMaxSpaceThemeGrainPercent, value->FindInt(kSpaceThemeGrainKey));
  const base::ListValue* stops = value->FindList(kSpaceThemeStopsKey);
  ASSERT_TRUE(stops);
  ASSERT_EQ(kMaxSpaceThemeStops, stops->size());
  EXPECT_EQ(AsWireInt(kCoral), (*stops)[0].GetInt());
}

// Some writers carry JSON numbers as doubles; integral ones read like ints,
// the same rule the sync reader applies to `accent_argb`.
TEST(SpaceThemeCodecTest, ReadsIntegralDoubles) {
  const std::optional<SpaceTheme> theme = SpaceThemeFromValue(
      base::DictValue()
          .Set("v", 1.0)
          .Set("stops", base::ListValue()
                            .Append(static_cast<double>(AsWireInt(kCoral)))
                            .Append(AsWireInt(kTeal)))
          .Set("grain", 40.0));
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ(SpaceTheme({kCoral, kTeal}, 40), *theme);

  // A fractional or non-finite grain counts as none, not as a broken theme.
  const std::optional<SpaceTheme> odd_grain = SpaceThemeFromValue(
      base::DictValue()
          .Set("v", 1)
          .Set("stops", base::ListValue().Append(AsWireInt(kCoral)))
          .Set("grain", 12.5));
  ASSERT_TRUE(odd_grain.has_value());
  EXPECT_EQ(0, odd_grain->grain_percent);
}

TEST(SpaceThemeCodecTest, ReadsNewerWritersTolerantly) {
  base::DictValue value = base::test::ParseJsonDict(R"json({
    "v": 2,
    "grain": 250,
    "angle": 45
  })json");
  value.Set(kSpaceThemeStopsKey, base::ListValue()
                                     .Append(AsWireInt(kCoral))
                                     .Append(AsWireInt(kViolet))
                                     .Append(AsWireInt(kTeal))
                                     .Append(AsWireInt(SK_ColorBLACK)));
  const std::optional<SpaceTheme> theme = SpaceThemeFromValue(value);
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet, kTeal}), theme->stops);
  EXPECT_EQ(kMaxSpaceThemeGrainPercent, theme->grain_percent);

  // Missing grain means none; translucent stops are made opaque.
  const std::optional<SpaceTheme> no_grain =
      SpaceThemeFromValue(base::DictValue().Set("v", 1).Set(
          "stops",
          base::ListValue().Append(AsWireInt(SkColorSetA(kTeal, 0x10)))));
  ASSERT_TRUE(no_grain.has_value());
  EXPECT_EQ(SpaceThemeFromAccent(kTeal), *no_grain);
}

TEST(SpaceThemeCodecTest, RejectsMalformedThemes) {
  const char* const kMalformed[] = {
      R"json({})json",
      R"json({"stops": [-1]})json",
      R"json({"v": 0, "stops": [-1]})json",
      R"json({"v": "1", "stops": [-1]})json",
      R"json({"v": 1})json",
      R"json({"v": 1, "stops": []})json",
      R"json({"v": 1, "stops": -1})json",
      R"json({"v": 1, "stops": [-1, "#ff0000"]})json",
      R"json({"v": 1, "stops": [-1, 1.5]})json",
      R"json({"v": 1.5, "stops": [-1]})json",
      R"json({"v": 1, "stops": [-1, 1e12]})json",
  };
  for (const char* json : kMalformed) {
    EXPECT_FALSE(
        SpaceThemeFromValue(base::test::ParseJsonDict(json)).has_value())
        << json;
  }
}

}  // namespace
}  // namespace ahoi::themes
