// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_TAB_SWITCH_ANIMATOR_H_
#define AHOI_BROWSER_UI_SHELL_TAB_SWITCH_ANIMATOR_H_

#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "ui/gfx/animation/animation.h"

namespace ui {
class Layer;
}  // namespace ui

namespace ahoi {

// Applies a subtle, compositor-only opacity settle to the active content
// surface when switching between two live tabs. Domain and WebContents state
// are already committed synchronously before this starts; the animator never
// delays input, never allocates a cached offscreen render surface, skips the
// fade cleanly during rapid tab cycling (< 220 ms) without leaving opacity
// below 1.0, and becomes an instant no-op when macOS Reduce Motion or disabled
// rich animations are active.
class TabSwitchAnimator final {
 public:
  TabSwitchAnimator();
  TabSwitchAnimator(const TabSwitchAnimator&) = delete;
  TabSwitchAnimator& operator=(const TabSwitchAnimator&) = delete;
  ~TabSwitchAnimator();

  void Start(ui::Layer* contents_layer,
             bool reduced_motion = gfx::Animation::PrefersReducedMotion());

  // Immediately stops any in-flight opacity transition and restores the
  // resting opacity without affecting unowned properties or animations.
  void Cancel();

  bool is_animating() const;

 private:
  base::WeakPtr<ui::Layer> contents_layer_;
  float resting_opacity_ = 1.0f;
  base::TimeTicks last_start_time_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_TAB_SWITCH_ANIMATOR_H_
