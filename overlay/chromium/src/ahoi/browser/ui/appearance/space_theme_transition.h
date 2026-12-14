// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_TRANSITION_H_
#define AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_TRANSITION_H_

#include <optional>
#include <vector>

#include "ahoi/browser/themes/space_theme_resolver.h"
#include "base/memory/raw_ptr.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"

namespace ahoi::appearance {

// One painted gradient of a crossfade, back to front.
struct SpaceThemeLayer {
  raw_ptr<const themes::ResolvedSpaceTheme> theme;
  float alpha = 1.0f;
};

// A gradient that was on screen when a newer switch began, kept at the
// opacity it had then.
struct SpaceThemeFrozenLayer {
  SpaceThemeFrozenLayer(themes::ResolvedSpaceTheme frozen_theme,
                        float frozen_alpha);
  SpaceThemeFrozenLayer(const SpaceThemeFrozenLayer&);
  SpaceThemeFrozenLayer& operator=(const SpaceThemeFrozenLayer&);
  SpaceThemeFrozenLayer(SpaceThemeFrozenLayer&&);
  SpaceThemeFrozenLayer& operator=(SpaceThemeFrozenLayer&&);
  ~SpaceThemeFrozenLayer();

  themes::ResolvedSpaceTheme theme;
  float alpha = 1.0f;
};

// The layers to paint over the plain sidebar surface at `progress` (0 to 1)
// of a change from what was on screen (`below`, back to front) to `target`.
//
// Towards a gradient, everything below stays exactly as it was and the
// target fades in on top, so the plain surface never shows through between
// two themed Spaces (V8-AK2: no flicker). Towards a plain Space, the layers
// below fade out together.
std::vector<SpaceThemeLayer> ComputeSpaceThemeLayers(
    const std::vector<SpaceThemeFrozenLayer>& below,
    const std::optional<themes::ResolvedSpaceTheme>& target,
    double progress);

// Owns the interruptible crossfade between the resolved themes of two Spaces.
// The sidebar host resolves the active Space's theme for the current
// appearance and calls SetTarget(); SpaceThemeBackground paints layers().
class SpaceThemeTransition final : public gfx::AnimationDelegate {
 public:
  class Observer {
   public:
    virtual void OnSpaceThemeTransitionUpdated() = 0;

   protected:
    virtual ~Observer() = default;
  };

  explicit SpaceThemeTransition(Observer* observer);
  SpaceThemeTransition(const SpaceThemeTransition&) = delete;
  SpaceThemeTransition& operator=(const SpaceThemeTransition&) = delete;
  ~SpaceThemeTransition() override;

  // Switches to `target`, crossfading from what is on screen when `animate`
  // is true and rich animation is allowed (not under Reduce Motion). The
  // first call, an appearance change and teardown should pass false.
  // Retargeting mid-fade freezes the current mix as the new starting point,
  // so quick switches through several Spaces never jump.
  void SetTarget(std::optional<themes::ResolvedSpaceTheme> target,
                 bool animate);

  // Installs `target` immediately.
  void Reset(std::optional<themes::ResolvedSpaceTheme> target);

  std::vector<SpaceThemeLayer> layers() const;
  const std::optional<themes::ResolvedSpaceTheme>& target() const {
    return target_;
  }
  bool is_animating() const { return animation_.is_animating(); }

  gfx::SlideAnimation* animation_for_testing() { return &animation_; }

 private:
  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;
  void AnimationCanceled(const gfx::Animation* animation) override;

  void NotifyObserver();

  const raw_ptr<Observer> observer_;
  gfx::SlideAnimation animation_{this};
  std::vector<SpaceThemeFrozenLayer> below_;
  std::optional<themes::ResolvedSpaceTheme> target_;
  bool initialized_ = false;
  bool resetting_animation_ = false;
};

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_TRANSITION_H_
