// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_transition.h"

#include <optional>
#include <vector>

#include "ahoi/browser/ui/visual_style.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"

namespace ahoi::appearance {
namespace {

themes::ResolvedSpaceTheme MakeTheme(SkColor top, SkColor bottom) {
  themes::ResolvedSpaceTheme theme;
  theme.colors = {top, bottom};
  theme.positions = {0.0f, 1.0f};
  return theme;
}

class RecordingObserver : public SpaceThemeTransition::Observer {
 public:
  void OnSpaceThemeTransitionUpdated() override { ++updates; }
  int updates = 0;
};

// Red share of the top colour of `layers` painted over a plain surface with
// no red, as Skia composites them back to front.
float PaintedRed(const std::vector<SpaceThemeLayer>& layers) {
  float red = 0.0f;
  for (const SpaceThemeLayer& layer : layers) {
    const float top =
        static_cast<float>(SkColorGetR(layer.theme->colors.front())) / 255.0f;
    red = red * (1.0f - layer.alpha) + top * layer.alpha;
  }
  return red;
}

// How much of the plain surface still shows through `layers`.
float SurfaceShare(const std::vector<SpaceThemeLayer>& layers) {
  float share = 1.0f;
  for (const SpaceThemeLayer& layer : layers) {
    share *= 1.0f - layer.alpha;
  }
  return share;
}

TEST(SpaceThemeLayersTest, GradientToGradientNeverExposesThePlainSurface) {
  const std::vector<SpaceThemeFrozenLayer> a = {
      {MakeTheme(SK_ColorRED, SK_ColorBLUE), 1.0f}};
  const std::optional<themes::ResolvedSpaceTheme> b =
      MakeTheme(SK_ColorGREEN, SK_ColorYELLOW);
  for (double progress : {0.0, 0.25, 0.5, 0.99}) {
    const std::vector<SpaceThemeLayer> layers =
        ComputeSpaceThemeLayers(a, b, progress);
    ASSERT_FALSE(layers.empty());
    // The bottom layer is always fully opaque.
    EXPECT_EQ(&a.front().theme, layers.front().theme.get());
    EXPECT_FLOAT_EQ(1.0f, layers.front().alpha);
  }
  const std::vector<SpaceThemeLayer> mid = ComputeSpaceThemeLayers(a, b, 0.5);
  ASSERT_EQ(2u, mid.size());
  EXPECT_EQ(&*b, mid.back().theme.get());
  EXPECT_FLOAT_EQ(0.5f, mid.back().alpha);

  const std::vector<SpaceThemeLayer> done = ComputeSpaceThemeLayers(a, b, 1.0);
  ASSERT_EQ(1u, done.size());
  EXPECT_EQ(&*b, done.front().theme.get());
  EXPECT_FLOAT_EQ(1.0f, done.front().alpha);
}

TEST(SpaceThemeLayersTest, FadesToAndFromAPlainSpace) {
  const std::vector<SpaceThemeFrozenLayer> a = {
      {MakeTheme(SK_ColorRED, SK_ColorBLUE), 1.0f}};

  const std::vector<SpaceThemeLayer> leaving =
      ComputeSpaceThemeLayers(a, std::nullopt, 0.25);
  ASSERT_EQ(1u, leaving.size());
  EXPECT_FLOAT_EQ(0.75f, leaving.front().alpha);
  EXPECT_TRUE(ComputeSpaceThemeLayers(a, std::nullopt, 1.0).empty());

  const std::optional<themes::ResolvedSpaceTheme> target = a.front().theme;
  const std::vector<SpaceThemeLayer> arriving =
      ComputeSpaceThemeLayers({}, target, 0.25);
  ASSERT_EQ(1u, arriving.size());
  EXPECT_FLOAT_EQ(0.25f, arriving.front().alpha);
  EXPECT_TRUE(ComputeSpaceThemeLayers({}, target, 0.0).empty());
  EXPECT_TRUE(ComputeSpaceThemeLayers({}, std::nullopt, 0.5).empty());
}

// Fading a mixed stack to a plain Space fades it as one group: the colour
// mix stays and only the surface share grows.
TEST(SpaceThemeLayersTest, FadesAStackToPlainAsOneGroup) {
  const std::vector<SpaceThemeFrozenLayer> stack = {
      {MakeTheme(SK_ColorRED, SK_ColorRED), 1.0f},
      {MakeTheme(SK_ColorBLACK, SK_ColorBLACK), 0.6f}};
  const std::vector<SpaceThemeLayer> start =
      ComputeSpaceThemeLayers(stack, std::nullopt, 0.0);
  EXPECT_NEAR(0.4f, PaintedRed(start), 1e-5f);
  EXPECT_NEAR(0.0f, SurfaceShare(start), 1e-5f);

  const std::vector<SpaceThemeLayer> half =
      ComputeSpaceThemeLayers(stack, std::nullopt, 0.5);
  EXPECT_NEAR(0.2f, PaintedRed(half), 1e-5f);
  EXPECT_NEAR(0.5f, SurfaceShare(half), 1e-5f);
}

TEST(SpaceThemeTransitionTest, FirstTargetAndReducedMotionApplyImmediately) {
  base::test::TaskEnvironment task_environment;
  RecordingObserver observer;
  SpaceThemeTransition transition(&observer);

  transition.SetTarget(MakeTheme(SK_ColorRED, SK_ColorBLUE), /*animate=*/true);
  EXPECT_FALSE(transition.is_animating());
  ASSERT_EQ(1u, transition.layers().size());
  EXPECT_FLOAT_EQ(1.0f, transition.layers().front().alpha);
  EXPECT_EQ(1, observer.updates);

  {
    const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
        gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
    transition.SetTarget(MakeTheme(SK_ColorGREEN, SK_ColorYELLOW), true);
  }
  EXPECT_FALSE(transition.is_animating());
  ASSERT_EQ(1u, transition.layers().size());
  EXPECT_EQ(SK_ColorGREEN, transition.layers().front().theme->colors.front());

  transition.SetTarget(std::nullopt, /*animate=*/false);
  EXPECT_TRUE(transition.layers().empty());
  EXPECT_FALSE(transition.target().has_value());
}

// V8-AK2: switching between two themed Spaces crossfades with the outgoing
// gradient held opaque underneath, and ends on the new gradient alone.
TEST(SpaceThemeTransitionTest, CrossfadesBetweenSpacesWithoutFlicker) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  RecordingObserver observer;
  SpaceThemeTransition transition(&observer);
  transition.Reset(MakeTheme(SK_ColorRED, SK_ColorBLUE));

  transition.SetTarget(MakeTheme(SK_ColorGREEN, SK_ColorYELLOW), true);
  ASSERT_TRUE(transition.is_animating());
  gfx::AnimationTestApi api(transition.animation_for_testing());
  const base::TimeTicks start = base::TimeTicks::Now();
  api.SetStartTime(start);
  api.Step(start + visual_style::kWorkspaceTransitionDuration / 2);

  const std::vector<SpaceThemeLayer> mid = transition.layers();
  ASSERT_EQ(2u, mid.size());
  EXPECT_EQ(SK_ColorRED, mid.front().theme->colors.front());
  EXPECT_FLOAT_EQ(1.0f, mid.front().alpha);
  EXPECT_EQ(SK_ColorGREEN, mid.back().theme->colors.front());
  EXPECT_GT(mid.back().alpha, 0.0f);
  EXPECT_LT(mid.back().alpha, 1.0f);

  api.Step(start + visual_style::kWorkspaceTransitionDuration);
  EXPECT_FALSE(transition.is_animating());
  const std::vector<SpaceThemeLayer> end = transition.layers();
  ASSERT_EQ(1u, end.size());
  EXPECT_EQ(SK_ColorGREEN, end.front().theme->colors.front());
  EXPECT_FLOAT_EQ(1.0f, end.front().alpha);
}

// Quick switches through several Spaces never jump, whether the next switch
// comes early or late in the running crossfade.
TEST(SpaceThemeTransitionTest, RetargetingMidFadeFreezesWhatIsOnScreen) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  for (int tenths : {1, 7}) {
    SCOPED_TRACE(tenths);
    RecordingObserver observer;
    SpaceThemeTransition transition(&observer);
    transition.Reset(MakeTheme(SK_ColorRED, SK_ColorBLUE));
    transition.SetTarget(MakeTheme(SK_ColorBLACK, SK_ColorYELLOW), true);
    gfx::AnimationTestApi api(transition.animation_for_testing());
    const base::TimeTicks start = base::TimeTicks::Now();
    api.SetStartTime(start);
    api.Step(start + visual_style::kWorkspaceTransitionDuration * tenths / 10);
    const float before = PaintedRed(transition.layers());
    ASSERT_GT(before, 0.0f);
    ASSERT_LT(before, 1.0f);

    transition.SetTarget(MakeTheme(SK_ColorGREEN, SK_ColorMAGENTA), true);
    ASSERT_TRUE(transition.is_animating());
    const std::vector<SpaceThemeLayer> after = transition.layers();
    EXPECT_NEAR(before, PaintedRed(after), 1e-5f);
    EXPECT_NEAR(0.0f, SurfaceShare(after), 1e-5f);

    // Switching back to the first Space fades it in over the frozen mix.
    transition.SetTarget(MakeTheme(SK_ColorRED, SK_ColorBLUE), true);
    EXPECT_NEAR(before, PaintedRed(transition.layers()), 1e-5f);
    gfx::AnimationTestApi api2(transition.animation_for_testing());
    const base::TimeTicks restart = base::TimeTicks::Now();
    api2.SetStartTime(restart);
    api2.Step(restart + visual_style::kWorkspaceTransitionDuration);
    EXPECT_FALSE(transition.is_animating());
    ASSERT_EQ(1u, transition.layers().size());
    EXPECT_EQ(SK_ColorRED, transition.layers().front().theme->colors.front());
  }
}

// Switching at key-repeat speed stacks more crossfades than the frozen
// layer limit; the lowest ones are merged into one, so nothing jumps.
TEST(SpaceThemeTransitionTest, KeyRepeatSwitchingNeverJumps) {
  base::test::TaskEnvironment task_environment;
  gfx::ScopedAnimationDurationScaleMode duration_mode(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const auto render_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  RecordingObserver observer;
  SpaceThemeTransition transition(&observer);
  transition.Reset(MakeTheme(SK_ColorRED, SK_ColorBLUE));
  for (int i = 0; i < 20; ++i) {
    SCOPED_TRACE(i);
    const float before = PaintedRed(transition.layers());
    transition.SetTarget(i % 2 ? MakeTheme(SK_ColorRED, SK_ColorBLUE)
                               : MakeTheme(SK_ColorBLACK, SK_ColorYELLOW),
                         true);
    const std::vector<SpaceThemeLayer> after = transition.layers();
    EXPECT_NEAR(before, PaintedRed(after), 1.0f / 255.0f);
    EXPECT_NEAR(0.0f, SurfaceShare(after), 1e-5f);
    EXPECT_LE(after.size(), 9u);
    gfx::AnimationTestApi api(transition.animation_for_testing());
    const base::TimeTicks start = base::TimeTicks::Now();
    api.SetStartTime(start);
    api.Step(start + visual_style::kWorkspaceTransitionDuration / 6);
    ASSERT_TRUE(transition.is_animating());
  }
}

}  // namespace
}  // namespace ahoi::appearance
