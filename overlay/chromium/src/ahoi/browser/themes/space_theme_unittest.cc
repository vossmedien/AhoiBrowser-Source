// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/themes/space_theme.h"

#include <cstdint>
#include <optional>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::themes {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kViolet = SkColorSetRGB(0x7A, 0x6A, 0xE6);
constexpr SkColor kTeal = SkColorSetRGB(0x1F, 0xA7, 0xAE);

TEST(SpaceThemeTest, NormalizeRejectsEmptyAndBoundsTheRest) {
  EXPECT_FALSE(NormalizeSpaceTheme(SpaceTheme()).has_value());

  const std::optional<SpaceTheme> normalized = NormalizeSpaceTheme(SpaceTheme(
      {SkColorSetA(kCoral, 0x20), kViolet, kTeal, SK_ColorBLACK}, 140));
  ASSERT_TRUE(normalized.has_value());
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet, kTeal}), normalized->stops);
  EXPECT_EQ(kMaxSpaceThemeGrainPercent, normalized->grain_percent);
  EXPECT_TRUE(normalized->IsGradient());
  EXPECT_EQ(kCoral, normalized->accent());

  EXPECT_EQ(0, NormalizeSpaceTheme(SpaceTheme({kCoral}, -5))->grain_percent);
}

TEST(SpaceThemeTest, SingleAccentIsNotAGradient) {
  const SpaceTheme theme = SpaceThemeFromAccent(SkColorSetA(kTeal, 0x80));
  EXPECT_EQ(std::vector<SkColor>{kTeal}, theme.stops);
  EXPECT_EQ(0, theme.grain_percent);
  EXPECT_FALSE(theme.IsGradient());
}

TEST(SpaceThemeTest, EffectiveAccentPrefersFirstStopForOlderClients) {
  const uint32_t legacy = SkColorSetRGB(0x00, 0x6B, 0x73);
  EXPECT_EQ(legacy, EffectiveAccentArgb(std::nullopt, legacy));
  EXPECT_FALSE(EffectiveAccentArgb(std::nullopt, std::nullopt).has_value());
  EXPECT_EQ(static_cast<uint32_t>(kViolet),
            EffectiveAccentArgb(SpaceTheme({kViolet, kTeal}, 0), legacy));
  // A theme without stops never hides the legacy accent.
  EXPECT_EQ(legacy, EffectiveAccentArgb(SpaceTheme(), legacy));
  // The accent older clients see is always opaque.
  EXPECT_EQ(
      static_cast<uint32_t>(kViolet),
      EffectiveAccentArgb(SpaceTheme({SkColorSetA(kViolet, 0x40)}, 0), legacy));
}

TEST(SpaceThemeTest, ReconcileLetsAnOlderClientsAccentWin) {
  const SpaceTheme theme({kCoral, kViolet, kTeal}, 30);
  const uint32_t coral = static_cast<uint32_t>(kCoral);

  // Agreeing fields stay as they are.
  EXPECT_EQ(theme, ReconcileSpaceTheme(theme, coral));

  // An older client changed only `accent_argb`: its colour is the newer
  // choice and replaces the first stop, the rest of the theme stays.
  const std::optional<SpaceTheme> changed =
      ReconcileSpaceTheme(theme, static_cast<uint32_t>(kTeal));
  ASSERT_TRUE(changed.has_value());
  EXPECT_EQ((std::vector<SkColor>{kTeal, kViolet, kTeal}), changed->stops);
  EXPECT_EQ(30, changed->grain_percent);
  EXPECT_EQ(static_cast<uint32_t>(kTeal),
            EffectiveAccentArgb(changed, static_cast<uint32_t>(kTeal)));

  // A cleared accent clears the theme; no theme stays none.
  EXPECT_FALSE(ReconcileSpaceTheme(theme, std::nullopt).has_value());
  EXPECT_FALSE(ReconcileSpaceTheme(std::nullopt, coral).has_value());
  EXPECT_FALSE(ReconcileSpaceTheme(SpaceTheme(), coral).has_value());
}

TEST(SpaceThemeTest, StoredThemeKeepsOnlyWhatTheAccentCannotCarry) {
  const uint32_t coral = static_cast<uint32_t>(kCoral);
  // A single colour is the accent alone; nothing extra is stored.
  EXPECT_FALSE(StoredSpaceTheme(SpaceThemeFromAccent(kCoral), coral).has_value());
  EXPECT_FALSE(StoredSpaceTheme(std::nullopt, coral).has_value());
  // Without an accent there is no theme either.
  EXPECT_FALSE(
      StoredSpaceTheme(SpaceTheme({kCoral, kViolet}, 0), std::nullopt)
          .has_value());

  const std::optional<SpaceTheme> gradient =
      StoredSpaceTheme(SpaceTheme({kTeal, kViolet}, 0), coral);
  ASSERT_TRUE(gradient.has_value());
  // The accent wins the first stop, so both fields always agree.
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet}), gradient->stops);

  const std::optional<SpaceTheme> grain =
      StoredSpaceTheme(SpaceTheme({kCoral}, 30), coral);
  ASSERT_TRUE(grain.has_value());
  EXPECT_EQ(30, grain->grain_percent);
}

}  // namespace
}  // namespace ahoi::themes
