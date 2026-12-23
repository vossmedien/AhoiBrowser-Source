// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_dock_morph.h"

#include <utility>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "base/auto_reset.h"
#include "base/numerics/safe_conversions.h"

namespace ahoi::sidebar {

SidebarDockMorph::SidebarDockMorph(base::RepeatingClosure on_progress)
    : on_progress_(std::move(on_progress)),
      animation_(motion::kNormal,
                 gfx::LinearAnimation::kDefaultFrameRate,
                 this) {}

SidebarDockMorph::~SidebarDockMorph() = default;

void SidebarDockMorph::SetFloating(bool floating, bool animate) {
  const double target = floating ? 1.0 : 0.0;
  if (!animate || !gfx::Animation::ShouldRenderRichAnimation()) {
    const base::AutoReset<bool> settling(&settling_, true);
    animation_.Stop();
    from_ = to_ = target;
    return;
  }
  if (to_ == target) {
    return;
  }
  from_ = value();
  to_ = target;
  {
    const base::AutoReset<bool> settling(&settling_, true);
    animation_.Stop();
  }
  animation_.Start();
}

double SidebarDockMorph::value() const {
  if (!animation_.is_animating()) {
    return to_;
  }
  return from_ +
         (to_ - from_) * motion::SpringValue(animation_.GetCurrentValue());
}

void SidebarDockMorph::AnimationProgressed(const gfx::Animation* animation) {
  motion::RecordFrame(to_ > 0.0 ? "sidebar-undock" : "sidebar-dock",
                      motion::Token::kNormal, motion::kNormal,
                      animation->GetCurrentValue());
  on_progress_.Run();
}

void SidebarDockMorph::AnimationEnded(const gfx::Animation* animation) {
  if (!settling_) {
    on_progress_.Run();
  }
}

gfx::Insets MorphSidebarMargins(const gfx::Insets& docked,
                                const gfx::Insets& floating,
                                double value) {
  const auto between = [value](int from, int to) {
    return base::ClampRound(from + (to - from) * value);
  };
  return gfx::Insets::TLBR(between(docked.top(), floating.top()),
                           between(docked.left(), floating.left()),
                           between(docked.bottom(), floating.bottom()),
                           between(docked.right(), floating.right()));
}

}  // namespace ahoi::sidebar
