// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/command_tap_detector.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

const base::TimeTicks kStart = base::TimeTicks() + base::Seconds(10);

TEST(CommandTapDetectorTest, QuickLonePressAndReleaseIsATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  EXPECT_TRUE(
      detector.OnReleased(kStart + CommandTapDetector::kMaxTapDuration));
}

TEST(CommandTapDetectorTest, HoldingLongerIsNotATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  EXPECT_FALSE(detector.OnReleased(kStart + CommandTapDetector::kMaxTapDuration +
                                   base::Milliseconds(1)));
}

TEST(CommandTapDetectorTest, InterruptedPressIsNotATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  detector.Interrupt();
  EXPECT_FALSE(detector.OnReleased(kStart + base::Milliseconds(50)));
}

TEST(CommandTapDetectorTest, ReleaseWithoutPressIsNotATap) {
  CommandTapDetector detector;
  EXPECT_FALSE(detector.OnReleased(kStart));
}

TEST(CommandTapDetectorTest, EachPressIsJudgedOnItsOwn) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  detector.Interrupt();
  EXPECT_FALSE(detector.OnReleased(kStart + base::Milliseconds(50)));

  detector.OnPressed(kStart + base::Seconds(1));
  EXPECT_TRUE(detector.OnReleased(kStart + base::Seconds(1) +
                                  base::Milliseconds(50)));
  EXPECT_FALSE(detector.OnReleased(kStart + base::Seconds(1) +
                                   base::Milliseconds(60)));
}

}  // namespace
}  // namespace ahoi
