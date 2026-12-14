// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"

#include "base/command_line.h"
#include "base/test/scoped_command_line.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::appearance {
namespace {

AmbientMotionSignals VisibleActiveWindow() {
  return {.drawn = true, .window_active = true};
}

TEST(AmbientMotionPolicyTest, MovesOnlyInAVisibleActiveWindow) {
  EXPECT_TRUE(AllowsAmbientMotion(VisibleActiveWindow()));
  EXPECT_FALSE(AllowsAmbientMotion(AmbientMotionSignals()));
}

TEST(AmbientMotionPolicyTest, EverySignalAloneStopsTheMotion) {
  AmbientMotionSignals hidden = VisibleActiveWindow();
  hidden.drawn = false;
  EXPECT_FALSE(AllowsAmbientMotion(hidden));

  AmbientMotionSignals background = VisibleActiveWindow();
  background.window_active = false;
  EXPECT_FALSE(AllowsAmbientMotion(background));

  AmbientMotionSignals minimized = VisibleActiveWindow();
  minimized.window_minimized = true;
  EXPECT_FALSE(AllowsAmbientMotion(minimized));

  AmbientMotionSignals reduced_motion = VisibleActiveWindow();
  reduced_motion.reduced_motion = true;
  EXPECT_FALSE(AllowsAmbientMotion(reduced_motion));

  AmbientMotionSignals low_power = VisibleActiveWindow();
  low_power.low_power_mode = true;
  EXPECT_FALSE(AllowsAmbientMotion(low_power));

  AmbientMotionSignals off = VisibleActiveWindow();
  off.motion_off = true;
  EXPECT_FALSE(AllowsAmbientMotion(off));
}

TEST(AmbientMotionPolicyTest, CoveredWindowStaysStill) {
  AmbientMotionSignals occluded = VisibleActiveWindow();
  occluded.window_occluded = true;
  EXPECT_FALSE(AllowsAmbientMotion(occluded));
}

TEST(AmbientMotionPolicyTest, StoredLevelsReadBackAndUnknownIsTheDefault) {
  EXPECT_EQ(BackgroundMotion::kBalanced, kDefaultBackgroundMotion);
  for (BackgroundMotion motion :
       {BackgroundMotion::kOff, BackgroundMotion::kCalm,
        BackgroundMotion::kBalanced, BackgroundMotion::kFull}) {
    EXPECT_EQ(motion, BackgroundMotionFromPref(static_cast<int>(motion)));
  }
  for (int value : {-1, 4, 99}) {
    EXPECT_EQ(kDefaultBackgroundMotion, BackgroundMotionFromPref(value))
        << value;
  }
}

// The levels as decided on 22 Nov (#94, #120): Full is the designed motion;
// Balanced (target: within 5 % of one core, set by measurement) keeps the
// camera at 20 frames per second; Calm moves without the camera at a low rate. Every rate stays fluid
// for slow waves (no visible steps as with #89's 5 Hz) and well below the
// display.
TEST(AmbientMotionPolicyTest, LevelsMatchTheDecisionOf22November) {
  base::test::ScopedCommandLine command_line;
  const MotionStyle full = MotionStyleFor(BackgroundMotion::kFull);
  EXPECT_EQ(30.0f, full.frame_rate);
  EXPECT_TRUE(full.camera_drift);
  const MotionStyle balanced = MotionStyleFor(BackgroundMotion::kBalanced);
  EXPECT_EQ(20.0f, balanced.frame_rate);
  EXPECT_TRUE(balanced.camera_drift);
  const MotionStyle calm = MotionStyleFor(BackgroundMotion::kCalm);
  EXPECT_EQ(15.0f, calm.frame_rate);
  EXPECT_FALSE(calm.camera_drift);
  for (const MotionStyle& style : {full, balanced, calm}) {
    EXPECT_GE(style.frame_rate, 12.0f);
    EXPECT_LE(style.frame_rate, 30.0f);
  }
  EXPECT_LE(calm.frame_rate, balanced.frame_rate);
  EXPECT_LE(balanced.frame_rate, full.frame_rate);
}

// The measuring switches (#94, 22 Nov) replace only the reading.
TEST(AmbientMotionPolicyTest, MeasuringSwitchesReplaceOnlyTheReading) {
  base::test::ScopedCommandLine command_line;
  base::CommandLine* const line = command_line.GetProcessCommandLine();
  line->AppendSwitchASCII(kAmbientFrameRateSwitch, "15");
  line->AppendSwitch(kNoCameraDriftSwitch);
  const MotionStyle style = MotionStyleFor(BackgroundMotion::kFull);
  EXPECT_EQ(15.0f, style.frame_rate);
  EXPECT_FALSE(style.camera_drift);
}

TEST(AmbientMotionPolicyTest, InvalidFrameRateKeepsTheLevelsRate) {
  for (const char* value : {"0", "121", "fast", ""}) {
    base::test::ScopedCommandLine command_line;
    command_line.GetProcessCommandLine()->AppendSwitchASCII(
        kAmbientFrameRateSwitch, value);
    EXPECT_EQ(30.0f, MotionStyleFor(BackgroundMotion::kFull).frame_rate)
        << value;
  }
}

}  // namespace
}  // namespace ahoi::appearance
