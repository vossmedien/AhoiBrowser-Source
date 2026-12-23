// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SPLIT_DROP_SPLIT_PANE_MORPH_H_
#define AHOI_BROWSER_UI_SPLIT_DROP_SPLIT_PANE_MORPH_H_

#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::split_drop {

// Moves the panes when a split opens or closes. A page that stays grows or
// shrinks from where it was; a page that joins has its final size from the
// first frame, so it lays out once, and comes in from the far edge.
class SplitPaneMorph final : public gfx::AnimationDelegate {
 public:
  // Identifies a page across the rebinding of pane hosts. Never dereferenced.
  using PageKey = const void*;
  using Panes = std::vector<std::pair<PageKey, gfx::Rect>>;

  explicit SplitPaneMorph(base::RepeatingClosure on_progress);
  SplitPaneMorph(const SplitPaneMorph&) = delete;
  SplitPaneMorph& operator=(const SplitPaneMorph&) = delete;
  ~SplitPaneMorph() override;

  // `shown` holds the panes on screen, before the change. During a running
  // change these are the intermediate bounds, so a new one continues there.
  void Start(Panes shown);

  // Where the pane belongs in this frame. A divider passes no page.
  gfx::Rect BoundsFor(PageKey page,
                      const gfx::Rect& target,
                      const gfx::Rect& area,
                      bool side_by_side) const;
  float OpacityFor(PageKey page) const;
  bool is_animating() const { return animation_.is_animating(); }

  gfx::LinearAnimation* animation_for_testing() { return &animation_; }

 private:
  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  const gfx::Rect* FindStart(PageKey page) const;
  double Progress() const;

  const base::RepeatingClosure on_progress_;
  Panes starts_;
  bool reduced_ = false;
  // Stop() reports an end; a stop before the next change is none.
  bool restarting_ = false;
  gfx::LinearAnimation animation_;
};

}  // namespace ahoi::split_drop

#endif  // AHOI_BROWSER_UI_SPLIT_DROP_SPLIT_PANE_MORPH_H_
