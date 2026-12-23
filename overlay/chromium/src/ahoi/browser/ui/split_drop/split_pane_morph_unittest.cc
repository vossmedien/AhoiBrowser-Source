// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/split_pane_morph.h"

#include "base/functional/callback_helpers.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"

namespace ahoi::split_drop {
namespace {

constexpr gfx::Rect kArea(0, 0, 1000, 600);
constexpr gfx::Rect kLeft(0, 0, 495, 600);
constexpr gfx::Rect kRight(505, 0, 495, 600);

class SplitPaneMorphTest : public testing::Test {
 protected:
  base::test::TaskEnvironment environment_{
      base::test::TaskEnvironment::MainThreadType::UI,
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  SplitPaneMorph morph_{base::DoNothing()};
  const int first_ = 0;
  const int second_ = 0;
};

TEST_F(SplitPaneMorphTest, StayingPageShrinksAndJoiningPageComesFromTheEdge) {
  const auto rich = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  EXPECT_EQ(kLeft, morph_.BoundsFor(&first_, kLeft, kArea, true));

  morph_.Start({{&first_, kArea}});
  EXPECT_EQ(kArea, morph_.BoundsFor(&first_, kLeft, kArea, true));
  EXPECT_EQ(gfx::Rect(1000, 0, 495, 600),
            morph_.BoundsFor(&second_, kRight, kArea, true));
  EXPECT_FLOAT_EQ(1.0f, morph_.OpacityFor(&first_));
  EXPECT_FLOAT_EQ(0.0f, morph_.OpacityFor(&second_));

  // The joining page keeps its final size on the way, so it lays out once.
  morph_.animation_for_testing()->SetCurrentValue(0.3);
  const gfx::Rect underway = morph_.BoundsFor(&second_, kRight, kArea, true);
  EXPECT_EQ(kRight.size(), underway.size());
  EXPECT_GT(underway.x(), kRight.x());

  environment_.FastForwardBy(base::Seconds(1));
  EXPECT_FALSE(morph_.is_animating());
  EXPECT_EQ(kLeft, morph_.BoundsFor(&first_, kLeft, kArea, true));
  EXPECT_EQ(kRight, morph_.BoundsFor(&second_, kRight, kArea, true));
  EXPECT_FLOAT_EQ(1.0f, morph_.OpacityFor(&second_));
}

TEST_F(SplitPaneMorphTest, ReducedMotionKeepsOnlyTheCrossfade) {
  const auto reduced = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  morph_.Start({{&first_, kArea}});
  EXPECT_EQ(kLeft, morph_.BoundsFor(&first_, kLeft, kArea, true));
  EXPECT_EQ(kRight, morph_.BoundsFor(&second_, kRight, kArea, true));
  EXPECT_FLOAT_EQ(0.0f, morph_.OpacityFor(&second_));
}

}  // namespace
}  // namespace ahoi::split_drop
