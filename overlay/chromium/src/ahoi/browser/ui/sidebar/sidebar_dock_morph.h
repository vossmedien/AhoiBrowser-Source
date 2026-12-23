// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOCK_MORPH_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOCK_MORPH_H_

#include "base/functional/callback.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/geometry/insets.h"

namespace ahoi::sidebar {

// Carries the visible sidebar between docked (0) and floating (1). The host
// derives margins, corner radius and the space taken from the page from one
// value per frame. A spring, so the value may pass its target by two percent.
class SidebarDockMorph final : public gfx::AnimationDelegate {
 public:
  explicit SidebarDockMorph(base::RepeatingClosure on_progress);
  SidebarDockMorph(const SidebarDockMorph&) = delete;
  SidebarDockMorph& operator=(const SidebarDockMorph&) = delete;
  ~SidebarDockMorph() override;

  // Without `animate`, or with reduced motion, the value changes at once and
  // no progress is reported. A reversal starts from the current value.
  void SetFloating(bool floating, bool animate);

  double value() const;
  bool is_animating() const { return animation_.is_animating(); }

  gfx::LinearAnimation* animation_for_testing() { return &animation_; }

 private:
  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  const base::RepeatingClosure on_progress_;
  // Stop() reports an end; a stop on the way to something new is none.
  bool settling_ = false;
  double from_ = 0.0;
  double to_ = 0.0;
  gfx::LinearAnimation animation_;
};

// The margins at `value` of the morph.
gfx::Insets MorphSidebarMargins(const gfx::Insets& docked,
                                const gfx::Insets& floating,
                                double value);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_DOCK_MORPH_H_
