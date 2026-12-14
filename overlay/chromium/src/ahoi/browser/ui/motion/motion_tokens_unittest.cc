// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::motion {

TEST(MotionTokensTest, ResolvesAllTokenDurations) {
  EXPECT_EQ(base::Milliseconds(120), Duration(Token::kQuick));
  EXPECT_EQ(base::Milliseconds(180), Duration(Token::kNormal));
  EXPECT_EQ(base::Milliseconds(240), Duration(Token::kEmphasized));
}

TEST(MotionTokensTest, ExitUsesThreeQuarterDuration) {
  EXPECT_EQ(base::Milliseconds(90),
            Resolve(Token::kQuick, Direction::kExit, false));
  EXPECT_EQ(base::Milliseconds(135),
            Resolve(Token::kNormal, Direction::kExit, false));
  EXPECT_EQ(base::Milliseconds(180),
            Resolve(Token::kEmphasized, Direction::kExit, false));
}

TEST(MotionTokensTest, ReducedMotionUsesOnlyTheCrossFadeDuration) {
  for (Token token : {Token::kQuick, Token::kNormal, Token::kEmphasized}) {
    EXPECT_EQ(kReducedCrossFade, Resolve(token, Direction::kEnter, true));
    EXPECT_EQ(kReducedCrossFade, Resolve(token, Direction::kExit, true));
  }
}

TEST(MotionTokensTest, NavigationRoleStaysWithinTheAcceptedDurationRange) {
  EXPECT_GE(Resolve(Token::kNormal, Direction::kEnter, false),
            base::Milliseconds(180));
  EXPECT_LE(Resolve(Token::kNormal, Direction::kEnter, false),
            base::Milliseconds(220));
}

TEST(MotionTokensTest, UsesThePinnedChromiumCurveMappings) {
  EXPECT_EQ(gfx::Tween::ACCEL_20_DECEL_100, kEaseOut);
  EXPECT_EQ(gfx::Tween::FAST_OUT_LINEAR_IN, kEaseIn);
}

TEST(MotionTokensTest, SpringSamplesAreBoundedAndSettle) {
  EXPECT_DOUBLE_EQ(0.0, SpringValue(0.0));
  EXPECT_DOUBLE_EQ(1.0, SpringValue(1.0));
  EXPECT_LE(SpringValue(0.5), 1.02);
  EXPECT_LE(SpringValue(0.6), 1.02);
  EXPECT_DOUBLE_EQ(1.0, SpringValue(0.9));
}

TEST(MotionTokensTest, HoldLeavesEndpointsReachable) {
  EXPECT_EQ(0.0, ApplyHold(0.0, 0.5));
  EXPECT_EQ(0.5, ApplyHold(0.25, 0.5));
  EXPECT_EQ(1.0, ApplyHold(1.0, 0.5));
  EXPECT_EQ(0.25, ApplyHold(0.25, std::nullopt));
}

}  // namespace ahoi::motion
