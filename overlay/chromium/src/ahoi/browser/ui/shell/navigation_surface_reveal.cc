// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_controller.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"
#include "ahoi/browser/ui/shell/navigation_surface_diagnostics.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/view.h"

namespace ahoi {

bool NavigationSurfaceController::IsPointerAtTopEdge(
    const gfx::Point& point) const {
  // Do not open the toolbar over page controls at the top of the card.
  // With no frame (fullscreen) only the physical top pixel reveals it.
  const int band = std::clamp(content_card_bounds_.y(), 1, 3);
  return !content_card_bounds_.IsEmpty() && point.y() >= 0 &&
         point.y() < band && point.x() >= content_card_bounds_.x() &&
         point.x() < content_card_bounds_.right();
}

bool NavigationSurfaceController::TakesClickAt(const gfx::Point& point) const {
  if (content_card_bounds_.Contains(point)) {
    return true;
  }
  if (!host_ || !domain_pill_ || !domain_pill_->GetVisible() ||
      !domain_pill_->GetCanProcessEventsWithinSubtree()) {
    return false;
  }
  gfx::Point in_pill = point;
  views::View::ConvertPointToTarget(host_, domain_pill_, &in_pill);
  return domain_pill_->HitTestPoint(in_pill);
}

void NavigationSurfaceController::OnEvent(const ui::Event& event) {
  OnPointerMoved(display::Screen::Get()->GetCursorScreenPoint());
}

void NavigationSurfaceController::OnPointerMoved(
    const gfx::Point& screen_point) {
  last_pointer_screen_point_ = screen_point;
  if (!host_ || !host_->GetWidget() || !domain_pill_ ||
      !CommandKeyRevealAllowed() ||
      state_.state() != NavigationSurfaceState::State::kHidden) {
    return;
  }
  gfx::Point point = screen_point;
  views::View::ConvertPointFromScreen(host_, &point);
  if (IsPointerAtTopEdge(point)) {
    OnRevealNotchEntered();
    return;
  }
  domain_pill_->UpdatePagePointer(point);
}

void NavigationSurfaceController::SetCopyActivePageLinkCallback(
    CopyActivePageLinkCallback callback) {
  if (domain_pill_) {
    domain_pill_->SetCopyLinkCallback(std::move(callback));
  }
}

bool NavigationSurfaceController::CommandKeyRevealAllowed() const {
  return navigation_preferences_.reveal_notch_enabled &&
         navigation_preferences_.auto_hide_enabled;
}

void NavigationSurfaceController::OnCommandKeyHeldChanged(bool held) {
  // Local AppKit events arrive on the browser's main thread, which also owns
  // this state machine. The Command lease mirrors the reveal notch's
  // preferences, but releasing it always applies so a preference change
  // during the key press cannot pin the surface.
  if (TracesCommandKey()) {
    LOG(WARNING) << "ahoi-command-key held=" << held
                 << " allowed=" << CommandKeyRevealAllowed();
  }
  if (held && !CommandKeyRevealAllowed()) {
    return;
  }
  using Reason = NavigationSurfaceState::Reason;
  const bool was_held = state_.IsReasonActive(Reason::kCommandHeld);
  if (held && !was_held) {
    visible_before_command_press_ =
        state_.state() != NavigationSurfaceState::State::kHidden;
  }
  if (held) {
    command_peek_auto_hiding_ = false;
  }
  state_.SetReasonActive(Reason::kCommandHeld, held);
  if (!held) {
    command_peek_auto_hiding_ = was_held && !visible_before_command_press_ &&
                                state_.IsAutoHideScheduled();
  }
}

void NavigationSurfaceController::UpdateAutoHide() {
  if (!navigation_preferences_.auto_hide_enabled) {
    ReleaseFullscreenShortcut();
  }
  state_.SetAutoHideEnabled(navigation_preferences_.auto_hide_enabled);
}

bool NavigationSurfaceController::ToggleAddressBarFromShortcut() {
  if (!CanToggleAddressBar()) {
    return false;
  }
  using Reason = NavigationSurfaceState::Reason;
  // Holding Command+Shift can reveal the row before dispatch, and adding
  // Option or pressing the shortcut key may release kCommandHeld into
  // auto-hide right before the accelerator runs. Use the pre-peek visibility
  // in both cases so the shortcut opens a previously hidden bar.
  const bool from_command_peek =
      state_.IsReasonActive(Reason::kCommandHeld) ||
      (command_peek_auto_hiding_ && state_.IsAutoHideScheduled() &&
       !state_.HasActiveReason());
  const bool visible =
      from_command_peek
          ? visible_before_command_press_
          : state_.state() != NavigationSurfaceState::State::kHidden;
  ToggleCommandReveal(visible, Reason::kFullscreenShortcut);
  return true;
}

void NavigationSurfaceController::ReleaseFullscreenShortcut() {
  state_.SetReasonActive(NavigationSurfaceState::Reason::kFullscreenShortcut,
                         false);
}

void NavigationSurfaceController::OnCommandKeyTapped() {
  if (TracesCommandKey()) {
    LOG(WARNING) << "ahoi-command-key tap allowed=" << CommandKeyRevealAllowed()
                 << " toggled="
                 << state_.IsReasonActive(
                        NavigationSurfaceState::Reason::kCommandToggled)
                 << " visible_before=" << visible_before_command_press_;
  }
  if (!CommandKeyRevealAllowed()) {
    return;
  }
  ToggleCommandReveal(visible_before_command_press_,
                      NavigationSurfaceState::Reason::kCommandToggled);
}

void NavigationSurfaceController::ToggleCommandReveal(
    bool already_visible,
    NavigationSurfaceState::Reason reason) {
  command_peek_auto_hiding_ = false;
  using Reason = NavigationSurfaceState::Reason;
  if (already_visible || state_.IsReasonActive(Reason::kCommandToggled) ||
      state_.IsReasonActive(Reason::kFullscreenShortcut)) {
    ReleaseFullscreenShortcut();
    state_.SetReasonActive(Reason::kCommandToggled, false);
    state_.SetReasonActive(Reason::kCommandHeld, false);
    // Keep focus and prompt leases intact.
    state_.RequestHide();
    return;
  }
  state_.SetReasonActive(reason, true);
}

void NavigationSurfaceController::ApplyVisibilityFraction(double value) {
  if (!top_container_ || !domain_pill_) {
    return;
  }
  const double traced_value = std::clamp(value, 0.0, 1.0);
  motion::RecordFrame(visibility_animation_.IsShowing()
                          ? "navigation-surface-open"
                          : "navigation-surface-close",
                      motion::Token::kNormal,
                      visibility_animation_.GetSlideDuration(), traced_value);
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
    visibility_animation_.SetSlideDuration(
        (state == NavigationSurfaceState::State::kHidden
             ? visual_style::kNavigationSurfaceHideDuration
             : visual_style::kNavigationSurfaceRevealDuration) *
        NavigationMotionSlowdown());
    visibility_animation_.Reset(*hold);
    ApplyVisibilityFraction(*hold);
    return;
  }
  motion_hold_active_ = false;
  if (state == NavigationSurfaceState::State::kHidden) {
    command_peek_auto_hiding_ = false;
    lingering_diagnostic_timer_.Stop();
    visibility_animation_.SetSlideDuration(
        visual_style::kNavigationSurfaceHideDuration *
        NavigationMotionSlowdown());
    if (visibility_animation_.GetCurrentValue() > 0.0) {
      visibility_throughput_trace_.Start(
          top_container_->layer()->GetCompositor(), "navigation-surface-close",
          motion::Token::kNormal, visibility_animation_.GetSlideDuration());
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
        motion::Token::kNormal, visibility_animation_.GetSlideDuration());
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
      // The pointer may have left the page's first line while the row showed.
      if (last_pointer_screen_point_ && host_ && host_->GetWidget()) {
        gfx::Point point = *last_pointer_screen_point_;
        views::View::ConvertPointFromScreen(host_, &point);
        domain_pill_->UpdatePagePointer(point);
      }
      domain_pill_->WakeUp();
    }
  }
}

void NavigationSurfaceController::AnimationCanceled(
    const gfx::Animation* animation) {
  AnimationEnded(animation);
}

}  // namespace ahoi
