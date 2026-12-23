// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/split_pane_morph.h"

#include <algorithm>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "base/auto_reset.h"
#include "ui/gfx/animation/tween.h"

namespace ahoi::split_drop {

SplitPaneMorph::SplitPaneMorph(base::RepeatingClosure on_progress)
    : on_progress_(std::move(on_progress)),
      animation_(motion::kNormal,
                 gfx::LinearAnimation::kDefaultFrameRate,
                 this) {}

SplitPaneMorph::~SplitPaneMorph() = default;

void SplitPaneMorph::Start(Panes shown) {
  {
    const base::AutoReset<bool> restarting(&restarting_, true);
    animation_.Stop();
  }
  starts_ = std::move(shown);
  // Reduced motion keeps the crossfade of a joining pane.
  reduced_ = !gfx::Animation::ShouldRenderRichAnimation();
  animation_.SetDuration(motion::Resolve(motion::Token::kNormal,
                                         motion::Direction::kEnter, reduced_));
  animation_.Start();
}

gfx::Rect SplitPaneMorph::BoundsFor(PageKey page,
                                    const gfx::Rect& target,
                                    const gfx::Rect& area,
                                    bool side_by_side) const {
  if (!is_animating() || reduced_ || target.IsEmpty()) {
    return target;
  }
  gfx::Rect start = target;
  if (const gfx::Rect* const shown = FindStart(page)) {
    start = *shown;
  } else if (side_by_side) {
    start.set_x(std::max(target.x(), area.right()));
  } else {
    start.set_y(std::max(target.y(), area.bottom()));
  }
  return gfx::Tween::RectValueBetween(Progress(), start, target);
}

float SplitPaneMorph::OpacityFor(PageKey page) const {
  return !is_animating() || FindStart(page) ? 1.0f
                                            : static_cast<float>(Progress());
}

void SplitPaneMorph::AnimationProgressed(const gfx::Animation* animation) {
  motion::RecordFrame("split-panes", motion::Token::kNormal, motion::kNormal,
                      Progress());
  on_progress_.Run();
}

void SplitPaneMorph::AnimationEnded(const gfx::Animation* animation) {
  if (restarting_) {
    return;
  }
  starts_.clear();
  on_progress_.Run();
}

const gfx::Rect* SplitPaneMorph::FindStart(PageKey page) const {
  if (!page) {
    return nullptr;
  }
  const auto found =
      std::ranges::find(starts_, page, &std::pair<PageKey, gfx::Rect>::first);
  return found == starts_.end() ? nullptr : &found->second;
}

double SplitPaneMorph::Progress() const {
  return gfx::Tween::CalculateValue(motion::kEaseOut,
                                    animation_.GetCurrentValue());
}

}  // namespace ahoi::split_drop
