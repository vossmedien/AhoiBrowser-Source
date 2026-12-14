// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_draft.h"

#include <optional>
#include <vector>

#include "ahoi/browser/themes/space_theme.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::appearance {
namespace {

constexpr SkColor kCoral = SkColorSetRGB(0xE8, 0x73, 0x5A);
constexpr SkColor kViolet = SkColorSetRGB(0x7A, 0x6A, 0xE6);
constexpr SkColor kTeal = SkColorSetRGB(0x1F, 0xA7, 0xAE);

TEST(SpaceThemeDraftTest, StartsFromTheStoredThemeOrTheAccent) {
  const SpaceThemeDraft none(std::nullopt, std::nullopt);
  EXPECT_TRUE(none.colors().empty());
  EXPECT_FALSE(none.CanAddColor());
  EXPECT_FALSE(none.ToTheme().has_value());
  EXPECT_FALSE(none.AccentArgb().has_value());

  const SpaceThemeDraft accent(std::nullopt, kCoral);
  EXPECT_EQ(std::vector<SkColor>{kCoral}, accent.colors());
  EXPECT_TRUE(accent.CanAddColor());

  // The stored theme follows the accent, as every reader does.
  const SpaceThemeDraft themed(themes::SpaceTheme({kTeal, kViolet}, 30),
                               kCoral);
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet}), themed.colors());
  EXPECT_EQ(30, themed.grain_percent());
}

TEST(SpaceThemeDraftTest, SecondColourMakesAGradientUpToThree) {
  SpaceThemeDraft draft(std::nullopt, kCoral);
  draft.AddColor(kViolet);
  EXPECT_EQ(1u, draft.active_slot());
  draft.AddColor(kTeal);
  EXPECT_FALSE(draft.CanAddColor());
  draft.AddColor(kCoral);
  ASSERT_EQ(3u, draft.colors().size());

  // The palette edits the active slot; colour 1 stays the accent.
  draft.SelectSlot(1);
  draft.Pick(kTeal);
  const std::optional<themes::SpaceTheme> theme = draft.ToTheme();
  ASSERT_TRUE(theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{kCoral, kTeal, kTeal}), theme->stops);
  EXPECT_TRUE(theme->IsGradient());
  EXPECT_EQ(static_cast<uint32_t>(kCoral), draft.AccentArgb());
}

TEST(SpaceThemeDraftTest, NoColourRemovesASlotOrEverything) {
  SpaceThemeDraft draft(themes::SpaceTheme({kCoral, kViolet, kTeal}, 20),
                        kCoral);
  draft.SelectSlot(2);
  draft.Pick(std::nullopt);
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet}), draft.colors());
  EXPECT_EQ(1u, draft.active_slot());

  draft.SelectSlot(0);
  draft.Pick(std::nullopt);
  EXPECT_TRUE(draft.colors().empty());
  EXPECT_EQ(0, draft.grain_percent());
  EXPECT_FALSE(draft.AccentArgb().has_value());

  // Picking without a slot starts again with colour 1.
  draft.Pick(SkColorSetA(kTeal, 0x40));
  EXPECT_EQ(std::vector<SkColor>{kTeal}, draft.colors());
}

TEST(SpaceThemeDraftTest, GrainIsClampedAndOutOfRangeSlotsIgnored) {
  SpaceThemeDraft draft(std::nullopt, kCoral);
  draft.SetGrainPercent(150);
  EXPECT_EQ(themes::kMaxSpaceThemeGrainPercent, draft.grain_percent());
  draft.SetGrainPercent(-3);
  EXPECT_EQ(0, draft.grain_percent());
  draft.SelectSlot(4);
  EXPECT_EQ(0u, draft.active_slot());
}

TEST(SpaceThemeDraftTest, GrainIsKeptLikeTheStoredTheme) {
  // One colour with grain is a stored theme; opening and accepting the
  // dialog unchanged keeps it.
  const themes::SpaceTheme stored({kCoral}, 40);
  SpaceThemeDraft draft(stored, kCoral);
  ASSERT_TRUE(draft.ToTheme().has_value());
  EXPECT_EQ(40, draft.ToTheme()->grain_percent);
  EXPECT_EQ(themes::StoredSpaceTheme(stored, kCoral),
            themes::StoredSpaceTheme(draft.ToTheme(), draft.AccentArgb()));

  draft.AddColor(kViolet);
  EXPECT_EQ(40, draft.ToTheme()->grain_percent);

  // Without grain, one colour is the accent alone again.
  draft.SetGrainPercent(0);
  draft.Pick(std::nullopt);
  EXPECT_FALSE(themes::StoredSpaceTheme(draft.ToTheme(), draft.AccentArgb())
                   .has_value());
}

}  // namespace
}  // namespace ahoi::appearance
