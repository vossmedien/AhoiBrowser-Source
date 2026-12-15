// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_presentation_animator.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "ui/gfx/animation/animation.h"

namespace ahoi::sidebar {

SidebarPresentationVisualState CalculateSidebarPresentationVisualState(
    double progress,
    int horizontal_travel) {
  const double clamped_progress = std::clamp(progress, 0.0, 1.0);
  const int clamped_travel = std::max(0, horizontal_travel);
  return {
      .opacity = static_cast<float>(clamped_progress),
      .horizontal_offset = static_cast<int>(
          std::lround((1.0 - clamped_progress) * clamped_travel)),
  };
}

SidebarPresentationAnimator::SidebarPresentationAnimator(Observer* observer)
    : observer_(observer) {
  CHECK(observer_);
  animation_.Reset(0.0);
}

SidebarPresentationAnimator::~SidebarPresentationAnimator() = default;

void SidebarPresentationAnimator::Reset(bool visible) {
  target_visible_ = visible;
  animation_.Reset(visible ? 1.0 : 0.0);
}

void SidebarPresentationAnimator::SetVisible(bool visible,
                                             ui::Compositor* compositor) {
  // SlideAnimation does not apply the platform reduced-motion policy itself.
  // Reset also settles an in-flight transition when its target is unchanged.
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    if (target_visible_ != visible || animation_.is_animating()) {
      Reset(visible);
      NotifyObserver();
    }
    return;
  }

  if (target_visible_ == visible) {
    return;
  }

  target_visible_ = visible;
  animation_.SetSlideDuration(visible ? visual_style::kSidebarRevealDuration
                                      : visual_style::kSidebarHideDuration);
  animation_.SetTweenType(visible ? visual_style::kMotionEnterCurve
                                  : visual_style::kMotionExitCurve);
  if (const std::optional<double> hold = motion::HoldValue()) {
    animation_.Reset(*hold);
    RecordFrame(*hold);
    NotifyObserver();
    return;
  }
  if (visible) {
    animation_.Show();
  } else {
    animation_.Hide();
  }
  // A reversal does not end the running animation; Start() closes its trace.
  if (animation_.is_animating()) {
    throughput_trace_.Start(compositor, TransitionName(),
                            motion::Token::kNormal,
                            animation_.GetSlideDuration());
  }
  NotifyObserver();
}

bool SidebarPresentationAnimator::ShouldKeepSurfaceMounted() const {
  return target_visible_ || animation_.is_animating() ||
         animation_.GetCurrentValue() > 0.0;
}

double SidebarPresentationAnimator::visibility_fraction() const {
  return std::clamp(animation_.GetCurrentValue(), 0.0, 1.0);
}

SidebarPresentationVisualState SidebarPresentationAnimator::visual_state(
    int horizontal_travel) const {
  return CalculateSidebarPresentationVisualState(visibility_fraction(),
                                                  horizontal_travel);
}

void SidebarPresentationAnimator::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation == &animation_) {
    RecordFrame(animation_.GetCurrentValue());
    NotifyObserver();
  }
}

void SidebarPresentationAnimator::AnimationEnded(
    const gfx::Animation* animation) {
  if (animation == &animation_) {
    throughput_trace_.Stop();
    RecordFrame(animation_.GetCurrentValue());
    NotifyObserver();
  }
}

void SidebarPresentationAnimator::AnimationCanceled(
    const gfx::Animation* animation) {
  AnimationEnded(animation);
}

const char* SidebarPresentationAnimator::TransitionName() const {
  return target_visible_ ? "sidebar-presentation-open"
                         : "sidebar-presentation-close";
}

void SidebarPresentationAnimator::RecordFrame(double progress) const {
  motion::RecordFrame(TransitionName(), motion::Token::kNormal,
                      animation_.GetSlideDuration(), progress);
}

void SidebarPresentationAnimator::NotifyObserver() {
  observer_->OnSidebarPresentationAnimationUpdated();
}

}  // namespace ahoi::sidebar
