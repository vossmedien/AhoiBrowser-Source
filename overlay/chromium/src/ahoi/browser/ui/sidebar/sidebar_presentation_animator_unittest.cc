// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_presentation_animator.h"

#include <memory>

#include "ahoi/browser/ui/motion/motion_trace.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/gtest_util.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

class TestObserver final : public SidebarPresentationAnimator::Observer {
 public:
  void OnSidebarPresentationAnimationUpdated() override { ++update_count; }

  int update_count = 0;
};

TEST(SidebarPresentationAnimatorTest,
     VisualStateClampsAndUsesCompleteHorizontalTravel) {
  constexpr int kHorizontalTravel = 300;
  const SidebarPresentationVisualState hidden =
      CalculateSidebarPresentationVisualState(-0.5, kHorizontalTravel);
  EXPECT_FLOAT_EQ(0.0f, hidden.opacity);
  EXPECT_EQ(kHorizontalTravel, hidden.horizontal_offset);

  const SidebarPresentationVisualState midpoint =
      CalculateSidebarPresentationVisualState(0.5, kHorizontalTravel);
  EXPECT_FLOAT_EQ(0.5f, midpoint.opacity);
  EXPECT_EQ(kHorizontalTravel / 2, midpoint.horizontal_offset);

  const SidebarPresentationVisualState visible =
      CalculateSidebarPresentationVisualState(1.5, kHorizontalTravel);
  EXPECT_FLOAT_EQ(1.0f, visible.opacity);
  EXPECT_EQ(0, visible.horizontal_offset);

  EXPECT_EQ(0,
            CalculateSidebarPresentationVisualState(0.0, -kHorizontalTravel)
                .horizontal_offset);
}

TEST(SidebarPresentationAnimatorTest, ResetProvidesStableMountedState) {
  TestObserver observer;
  SidebarPresentationAnimator animator(&observer);

  animator.Reset(false);
  EXPECT_FALSE(animator.target_visible());
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FALSE(animator.ShouldKeepSurfaceMounted());
  EXPECT_DOUBLE_EQ(0.0, animator.visibility_fraction());
  EXPECT_FLOAT_EQ(0.0f, animator.visual_state(300).opacity);

  animator.Reset(true);
  EXPECT_TRUE(animator.target_visible());
  EXPECT_FALSE(animator.is_animating());
  EXPECT_TRUE(animator.ShouldKeepSurfaceMounted());
  EXPECT_DOUBLE_EQ(1.0, animator.visibility_fraction());
  EXPECT_FLOAT_EQ(1.0f, animator.visual_state(300).opacity);
  EXPECT_EQ(0, observer.update_count);
}

TEST(SidebarPresentationAnimatorTest,
     ReversalKeepsSurfaceMountedAndUpdatesTarget) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);
  TestObserver observer;
  SidebarPresentationAnimator animator(&observer);
  animator.Reset(true);

  animator.SetVisible(false);
  EXPECT_FALSE(animator.target_visible());
  EXPECT_TRUE(animator.is_animating());
  EXPECT_TRUE(animator.ShouldKeepSurfaceMounted());
  EXPECT_GT(observer.update_count, 0);

  animator.SetVisible(true);
  EXPECT_TRUE(animator.target_visible());
  EXPECT_TRUE(animator.is_animating());
  EXPECT_TRUE(animator.ShouldKeepSurfaceMounted());
}

TEST(SidebarPresentationAnimatorTest,
     ReducedMotionSettlesCurrentTargetAndRepeatedToggles) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  auto enabled_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(enabled_mode);
  TestObserver observer;
  SidebarPresentationAnimator animator(&observer);
  animator.SetVisible(true);
  ASSERT_TRUE(animator.is_animating());

  enabled_mode.reset();
  const auto reduced_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  ASSERT_TRUE(reduced_mode);
  const int updates_before = observer.update_count;
  animator.SetVisible(true);
  EXPECT_FALSE(animator.is_animating());
  EXPECT_TRUE(animator.ShouldKeepSurfaceMounted());
  EXPECT_FLOAT_EQ(1.0f, animator.visual_state(300).opacity);
  EXPECT_EQ(0, animator.visual_state(300).horizontal_offset);
  EXPECT_GT(observer.update_count, updates_before);

  animator.SetVisible(false);
  EXPECT_FALSE(animator.target_visible());
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FALSE(animator.ShouldKeepSurfaceMounted());
  EXPECT_FLOAT_EQ(0.0f, animator.visual_state(300).opacity);
  EXPECT_EQ(300, animator.visual_state(300).horizontal_offset);

  animator.SetVisible(true);
  animator.SetVisible(false);
  EXPECT_FALSE(animator.target_visible());
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FALSE(animator.ShouldKeepSurfaceMounted());
  EXPECT_DOUBLE_EQ(0.0, animator.visibility_fraction());
}

using SidebarPresentationThroughputTest = views::ViewsTestBase;

// #121: a running transition counts the host compositor's frames, and only
// while tracing is on. A settled or reduced-motion change counts nothing.
TEST_F(SidebarPresentationThroughputTest, TracksOnlyRunningTracedTransitions) {
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);
  std::unique_ptr<views::Widget> widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  ui::Compositor* const compositor = widget->GetCompositor();
  ASSERT_TRUE(compositor);
  TestObserver observer;

  motion::SetTracePathForTesting(base::FilePath());
  {
    SidebarPresentationAnimator animator(&observer);
    animator.SetVisible(true, compositor);
    EXPECT_TRUE(animator.is_animating());
    EXPECT_FALSE(compositor->has_compositor_metrics_trackers_for_testing());
  }

  base::ScopedTempDir directory;
  ASSERT_TRUE(directory.CreateUniqueTempDir());
  motion::SetTracePathForTesting(
      directory.GetPath().AppendASCII("motion.trace"));
  {
    SidebarPresentationAnimator animator(&observer);
    animator.Reset(true);
    animator.SetVisible(true, compositor);
    EXPECT_FALSE(compositor->has_compositor_metrics_trackers_for_testing());

    render_mode.reset();
    render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
    animator.SetVisible(false, compositor);
    EXPECT_FALSE(compositor->has_compositor_metrics_trackers_for_testing());

    render_mode.reset();
    render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
    animator.SetVisible(true, compositor);
    EXPECT_TRUE(animator.is_animating());
    EXPECT_TRUE(compositor->has_compositor_metrics_trackers_for_testing());
  }
  motion::SetTracePathForTesting(base::FilePath());
}

TEST(SidebarPresentationAnimatorTest, RejectsMissingObserver) {
  EXPECT_CHECK_DEATH(SidebarPresentationAnimator(nullptr));
}

}  // namespace

}  // namespace ahoi::sidebar
