// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_dock_morph.h"

#include "base/functional/bind.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"

namespace ahoi::sidebar {
namespace {

class SidebarDockMorphTest : public testing::Test {
 protected:
  base::test::TaskEnvironment environment_{
      base::test::TaskEnvironment::MainThreadType::UI,
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  int updates_ = 0;
  SidebarDockMorph morph_{base::BindRepeating([](int* count) { ++*count; },
                                              base::Unretained(&updates_))};
};

TEST_F(SidebarDockMorphTest, MovesBetweenBothStatesAndReversesInPlace) {
  const auto rich = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  morph_.SetFloating(true, /*animate=*/true);
  EXPECT_TRUE(morph_.is_animating());
  EXPECT_DOUBLE_EQ(0.0, morph_.value());

  morph_.animation_for_testing()->SetCurrentValue(0.2);
  const double underway = morph_.value();
  EXPECT_GT(underway, 0.0);
  EXPECT_LT(underway, 1.0);

  // Pinning again before the end goes back from here.
  morph_.SetFloating(false, /*animate=*/true);
  EXPECT_DOUBLE_EQ(underway, morph_.value());

  environment_.FastForwardBy(base::Seconds(1));
  EXPECT_FALSE(morph_.is_animating());
  EXPECT_DOUBLE_EQ(0.0, morph_.value());
  EXPECT_GT(updates_, 0);
}

TEST_F(SidebarDockMorphTest, ChangesAtOnceWithoutMotion) {
  const auto reduced = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  morph_.SetFloating(true, /*animate=*/true);
  EXPECT_FALSE(morph_.is_animating());
  EXPECT_DOUBLE_EQ(1.0, morph_.value());
  EXPECT_EQ(0, updates_);
}

TEST(SidebarDockMorphMarginsTest, EndsAreExact) {
  const gfx::Insets docked = gfx::Insets::TLBR(40, 0, 6, 0);
  const gfx::Insets floating = gfx::Insets::TLBR(48, 8, 8, 10);
  EXPECT_EQ(docked, MorphSidebarMargins(docked, floating, 0.0));
  EXPECT_EQ(floating, MorphSidebarMargins(docked, floating, 1.0));
  EXPECT_EQ(gfx::Insets::TLBR(44, 4, 7, 5),
            MorphSidebarMargins(docked, floating, 0.5));
}

}  // namespace
}  // namespace ahoi::sidebar
