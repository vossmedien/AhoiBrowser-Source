// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <algorithm>
#include <optional>

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/shell/navigation_surface_diagnostics.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/view.h"

namespace ahoi {

void NavigationSurfaceController::ApplyVisibilityFraction(double value) {
  if (!top_container_ || !domain_pill_) {
    return;
  }
  const double traced_value = std::clamp(value, 0.0, 1.0);
  motion::RecordFrame("navigation-surface", motion::Token::kNormal,
                      traced_value);
  const double clamped_value = motion::HoldProgress(traced_value);
  const float opacity = static_cast<float>(clamped_value);
  top_container_->layer()->SetOpacity(opacity);
  // The omnibox can take focus and its first typed character from the first
  // rendered animation frame. Opacity is cosmetic here and must not delay
  // input (#121 M5, #125).
  top_container_->SetCanProcessEventsWithinSubtree(clamped_value > 0.0);
  gfx::Transform transform;
  if (!reduced_motion_) {
    transform.Translate(0, -visual_style::kNavigationSurfaceRevealOffset *
                               (1.0 - clamped_value));
  }
  top_container_->layer()->SetTransform(transform);

  domain_pill_->SetMorphTarget(RowBoundsInPill());
  domain_pill_->SetMorphProgress(clamped_value, reduced_motion_,
                                 visibility_animation_.IsShowing());
  if (TracesNavigationMotion()) {
    LOG(WARNING) << "ahoi-nav-motion t_ms="
                 << (base::TimeTicks::Now() - base::TimeTicks())
                        .InMillisecondsF()
                 << " v=" << clamped_value
                 << " seam_opacity=" << domain_pill_->seam_layer()->opacity()
                 << " seam_stretch="
                 << domain_pill_->seam_layer()->transform().To2dScale().x()
                 << " badge_opacity=" << domain_pill_->badge_opacity()
                 << " reduced_motion=" << reduced_motion_;
  }
  const bool pill_enabled = navigation_preferences_.auto_hide_enabled &&
                            navigation_preferences_.reveal_notch_enabled;
  const bool pill_engaged = domain_pill_->is_engaged();
  const bool show_pill =
      pill_enabled &&
      (clamped_value < kDomainPillBadgeRevealFadeEnd || pill_engaged);
  domain_pill_->SetVisible(show_pill);
  domain_pill_->SetCanProcessEventsWithinSubtree(
      show_pill && (clamped_value < 0.35 || pill_engaged));
}

void NavigationSurfaceController::OnStateChanged(
    NavigationSurfaceState::State state) {
  if (TracesCommandKey()) {
    LOG(WARNING) << "ahoi-command-key surface="
                 << (state == NavigationSurfaceState::State::kHidden ? "hidden"
                     : state == NavigationSurfaceState::State::kVisible
                         ? "visible"
                         : "revealing");
  }
  if (!top_container_ || !domain_pill_) {
    return;
  }
  if (const std::optional<double> hold = motion::HoldValue()) {
    motion_hold_active_ = true;
    top_container_->SetVisible(true);
    domain_pill_->SetVisible(true);
    visibility_animation_.Reset(*hold);
    ApplyVisibilityFraction(*hold);
    return;
  }
  motion_hold_active_ = false;
  if (state == NavigationSurfaceState::State::kHidden) {
    lingering_diagnostic_timer_.Stop();
    visibility_animation_.SetSlideDuration(
        visual_style::kNavigationSurfaceHideDuration *
        NavigationMotionSlowdown());
    if (visibility_animation_.GetCurrentValue() > 0.0) {
      visibility_throughput_trace_.Start(
          top_container_->layer()->GetCompositor(), "navigation-surface-close",
          motion::Token::kNormal);
    }
    visibility_animation_.Hide();
    return;
  }

  top_container_->SetVisible(true);
  domain_pill_->SetVisible(true);
  if (!lingering_diagnostic_timer_.IsRunning()) {
    lingering_diagnostic_timer_.Start(
        FROM_HERE, base::Seconds(8),
        base::BindOnce(
            &NavigationSurfaceController::RecordLingeringSurfaceDiagnostic,
            weak_factory_.GetWeakPtr()));
  }
  visibility_animation_.SetSlideDuration(
      visual_style::kNavigationSurfaceRevealDuration *
      NavigationMotionSlowdown());
  if (visibility_animation_.GetCurrentValue() < 1.0) {
    visibility_throughput_trace_.Start(
        top_container_->layer()->GetCompositor(), "navigation-surface-open",
        motion::Token::kNormal);
  }
  visibility_animation_.Show();
}

void NavigationSurfaceController::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation == &visibility_animation_) {
    ApplyVisibilityFraction(visibility_animation_.GetCurrentValue());
  }
}

void NavigationSurfaceController::AnimationEnded(
    const gfx::Animation* animation) {
  if (animation != &visibility_animation_) {
    return;
  }
  visibility_throughput_trace_.Stop();
  if (motion_hold_active_) {
    return;
  }
  const double value = visibility_animation_.GetCurrentValue();
  ApplyVisibilityFraction(value);
  if (value >= 1.0) {
    state_.FinishReveal();
    StartMouseWatcher();
  } else if (top_container_) {
    top_container_->SetVisible(false);
    // Back from the row, the badge shows the domain at full strength first.
    if (domain_pill_) {
      domain_pill_->WakeUp();
    }
  }
}

void NavigationSurfaceController::AnimationCanceled(
    const gfx::Animation* animation) {
  AnimationEnded(animation);
}

}  // namespace ahoi
