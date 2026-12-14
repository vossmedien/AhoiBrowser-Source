// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"

#include <algorithm>
#include <utility>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::empty_state::sail {
namespace {

constexpr double kStep = 1.0 / 30;

// The largest and smallest of `f` over one gust loop.
template <typename F>
std::pair<double, double> Range(F f) {
  double low = f(0), high = f(0);
  for (double t = 0; t < kGustLoop; t += kStep) {
    low = std::min(low, f(t));
    high = std::max(high, f(t));
  }
  return {low, high};
}

// #94 (user 22 Nov, review 23 Nov): the sails move by themselves, apart from
// the hull. The belly of the mainsail swings by many pixels over a gust loop
// while the mast, the head and the foot stay where the drawing has them, so
// the cloth bends instead of only tilting with the boat.
TEST(SailSceneGeometryTest, MainsailBelliesWhileMastHeadAndFootStay) {
  const float belly_x = kSailMastX + (kSailLeechX - kSailMastX) * 0.55f;
  const float belly_y = (kSailHeadY + kSailFootY) / 2;
  const auto [low, high] =
      Range([&](double t) { return SailDx(belly_x, belly_y, t); });
  EXPECT_GE(high - low, 30.0);
  for (double t = 0; t < kGustLoop; t += kStep) {
    EXPECT_NEAR(0.0, SailDx(kSailMastX, belly_y, t), 1e-9) << t;
    EXPECT_NEAR(0.0, SailDx(belly_x, kSailHeadY, t), 1e-9) << t;
    EXPECT_NEAR(0.0, SailDx(belly_x, kSailFootY, t), 1e-9) << t;
  }
  // The jib fills the other way.
  const float jib_x = (kSailMastX + kJibLuffX) / 2;
  const auto [jib_low, jib_high] =
      Range([&](double t) { return SailDx(jib_x, belly_y, t); });
  EXPECT_GE(jib_high - jib_low, 15.0);
}

// Between gusts the leech flutters: it moves fast against the belly, which
// changes slowly. Within one flutter period the leech swings by pixels while
// the middle of the sail barely does.
TEST(SailSceneGeometryTest, LeechFluttersInALull) {
  // The deepest lull of the loop.
  double lull = 0;
  for (double t = 0; t < kGustLoop; t += kStep) {
    if (Gust(t) < Gust(lull)) {
      lull = t;
    }
  }
  ASSERT_LT(Gust(lull), -0.5);
  const float leech_x = kSailLeechX - 4;
  const float y = (kSailHeadY + kSailFootY) / 2;
  const float middle_x = kSailMastX + (kSailLeechX - kSailMastX) * 0.4f;
  double leech_low = 1e9, leech_high = -1e9;
  double middle_low = 1e9, middle_high = -1e9;
  for (double t = lull - kFlutterPeriod / 2; t < lull + kFlutterPeriod / 2;
       t += kStep / 4) {
    leech_low = std::min(leech_low, SailDx(leech_x, y, t));
    leech_high = std::max(leech_high, SailDx(leech_x, y, t));
    middle_low = std::min(middle_low, SailDx(middle_x, y, t));
    middle_high = std::max(middle_high, SailDx(middle_x, y, t));
  }
  EXPECT_GE(leech_high - leech_low, 8.0);
  EXPECT_LT(middle_high - middle_low, (leech_high - leech_low) / 2);
}

// The loop starts without wind, so the boat starts upright.
TEST(SailSceneGeometryTest, LoopStartsUpright) {
  EXPECT_DOUBLE_EQ(0.0, Gust(0));
  EXPECT_DOUBLE_EQ(0.0, HeelRoll(0));
}

// The boat heels with the gusts by degrees, not a hint.
TEST(SailSceneGeometryTest, BoatHeelsWithTheGusts) {
  const auto [low, high] = Range([](double t) { return HeelRoll(t); });
  EXPECT_GE(high - low, 0.1);  // radians, about 6 degrees
}

// The moon is sharp: no halo, and only a faint glow tight around the disc
// (user 22 Nov: "scharf, ohne Halo"). No stars in the light scene.
TEST(SailSceneGeometryTest, MoonHasNoHaloAndDayHasNoStars) {
  EXPECT_EQ(0.0f, kDarkPalette.halo_alpha);
  EXPECT_LE(kDarkPalette.glow_radius, 2 * kDarkPalette.body_radius);
  EXPECT_LE(kDarkPalette.glow_alpha, 0.12f);
  EXPECT_EQ(0.0f, kLightPalette.star_alpha);
  EXPECT_EQ(0.0f, kLightPalette.shooting_star_alpha);
}

}  // namespace
}  // namespace ahoi::empty_state::sail
