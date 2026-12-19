// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/tab_switch_animator.h"

#include "ahoi/browser/ui/visual_style.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "cc/layers/layer.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/layer_test_api.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"

namespace ahoi {
namespace {

TEST(TabSwitchAnimatorTest, StartsSubtleOpacityFadeAndNormalizesOnCancel) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  TabSwitchAnimator animator;

  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());
  EXPECT_TRUE(contents_layer->GetAnimator()->IsAnimatingProperty(
      ui::LayerAnimationElement::OPACITY));
  EXPECT_FALSE(
      ui::LayerTestApi(contents_layer.get()).cc_layer()->cache_render_surface());
  EXPECT_GE(visual_style::kTabSwitchTransitionDuration, base::Milliseconds(85));
  EXPECT_LE(visual_style::kTabSwitchTransitionDuration, base::Milliseconds(95));
  EXPECT_TRUE(contents_layer->transform().IsIdentity());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->GetTargetOpacity());

  animator.Cancel();
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
  EXPECT_TRUE(contents_layer->transform().IsIdentity());
}

TEST(TabSwitchAnimatorTest, RespectsReducedMotionAndDisabledRichAnimation) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  TabSwitchAnimator animator;

  {
    const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
    ASSERT_TRUE(render_mode);
    animator.Start(contents_layer.get(), /*reduced_motion=*/true);
    EXPECT_FALSE(animator.is_animating());
    EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
  }

  {
    const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
    ASSERT_TRUE(render_mode);
    animator.Start(contents_layer.get(), /*reduced_motion=*/false);
    EXPECT_FALSE(animator.is_animating());
    EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
  }
}

TEST(TabSwitchAnimatorTest, RapidTabSwitchesSkipFadeWithoutStuckOpacity) {
  base::test::TaskEnvironment task_environment(
      base::test::TaskEnvironment::TimeSource::MOCK_TIME);
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  TabSwitchAnimator animator;

  // Initial switch animates without allocating a cached offscreen surface.
  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());
  EXPECT_FALSE(
      ui::LayerTestApi(contents_layer.get()).cc_layer()->cache_render_surface());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->GetTargetOpacity());

  // Rapid cycling (< 220 ms between switches) skips the animation cleanly and
  // snaps opacity straight to 1.0f so it never trails or gets stuck < 1.0.
  for (int i = 0; i < 5; ++i) {
    task_environment.AdvanceClock(base::Milliseconds(80));
    animator.Start(contents_layer.get(), /*reduced_motion=*/false);
    EXPECT_FALSE(animator.is_animating());
    EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
    EXPECT_FALSE(ui::LayerTestApi(contents_layer.get())
                     .cc_layer()
                     ->cache_render_surface());
  }

  // Once the user pauses past the rapid-cycling threshold, animation resumes.
  task_environment.AdvanceClock(visual_style::kTabSwitchRapidCyclingThreshold);
  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->GetTargetOpacity());

  // Switching to reduced motion mid-flight immediately settles at resting 1.0.
  animator.Start(contents_layer.get(), /*reduced_motion=*/true);
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
}

TEST(TabSwitchAnimatorTest, CancelPreservesUnownedPropertiesAndAnimations) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  contents_layer->SetOpacity(0.95f);
  gfx::Transform existing_transform;
  existing_transform.Translate(4, 6);
  contents_layer->SetTransform(existing_transform);
  contents_layer->SetBounds(gfx::Rect(0, 0, 100, 100));
  {
    ui::ScopedLayerAnimationSettings resize(contents_layer->GetAnimator());
    resize.SetTransitionDuration(base::Seconds(2));
    contents_layer->SetBounds(gfx::Rect(0, 0, 200, 200));
  }

  TabSwitchAnimator animator;
  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());

  animator.Cancel();
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FLOAT_EQ(0.95f, contents_layer->opacity());
  EXPECT_EQ(existing_transform, contents_layer->transform());
  EXPECT_TRUE(contents_layer->GetAnimator()->IsAnimatingProperty(
      ui::LayerAnimationElement::BOUNDS));
}

TEST(TabSwitchAnimatorTest, DestroyedLayerIsHandledSafely) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  TabSwitchAnimator animator;

  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());

  contents_layer.reset();
  EXPECT_FALSE(animator.is_animating());
  animator.Cancel();
  EXPECT_FALSE(animator.is_animating());
}

TEST(TabSwitchAnimatorTest, ZeroDurationScaleIsInstantNoOp) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  TabSwitchAnimator animator;

  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
}

TEST(TabSwitchAnimatorTest,
     StartDuringForeignOpacityAnimationPreservesTargetOpacity) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NON_ZERO_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(render_mode);

  auto contents_layer = ui::Layer::Create(ui::LAYER_NOT_DRAWN);
  contents_layer->SetOpacity(0.86f);
  {
    ui::ScopedLayerAnimationSettings workspace_fade(
        contents_layer->GetAnimator());
    workspace_fade.SetTransitionDuration(base::Seconds(2));
    contents_layer->SetOpacity(1.0f);
  }
  ASSERT_FLOAT_EQ(0.86f, contents_layer->opacity());
  ASSERT_FLOAT_EQ(1.0f, contents_layer->GetTargetOpacity());

  TabSwitchAnimator animator;
  animator.Start(contents_layer.get(), /*reduced_motion=*/false);
  EXPECT_TRUE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->GetTargetOpacity());

  animator.Cancel();
  EXPECT_FALSE(animator.is_animating());
  EXPECT_FLOAT_EQ(1.0f, contents_layer->opacity());
}

}  // namespace
}  // namespace ahoi
