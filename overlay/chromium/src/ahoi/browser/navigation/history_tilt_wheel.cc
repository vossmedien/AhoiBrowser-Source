// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_tilt_wheel.h"

#include <cmath>

namespace ahoi {

namespace {

bool IsStrictlyHorizontalDelta(double dx, double dy) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) {
    return false;
  }
  const double abs_x = std::abs(dx);
  const double abs_y = std::abs(dy);
  return abs_x > 0.0 && abs_y < abs_x;
}

int SignOf(double value) {
  return value > 0.0 ? 1 : -1;
}

}  // namespace

TiltWheelNavigationDirection ResolveTiltWheelDirection(
    const TiltWheelEventInput& input) {
  if (input.is_precise || input.has_phase || input.has_disallowed_modifiers) {
    return TiltWheelNavigationDirection::kNone;
  }
  if (!IsStrictlyHorizontalDelta(input.delta_x, input.delta_y)) {
    return TiltWheelNavigationDirection::kNone;
  }

  // On macOS with Natural Scrolling OFF (direction_inverted_from_device ==
  // false), tilting the wheel left produces positive scrollingDeltaX/deltaX
  // and tilting right produces negative deltas. Natural Scrolling ON negates
  // the delta, so un-inverting preserves physical left = Back, right = Forward.
  const double physical_delta_x =
      input.direction_inverted_from_device ? -input.delta_x : input.delta_x;
  return physical_delta_x > 0.0 ? TiltWheelNavigationDirection::kBack
                                : TiltWheelNavigationDirection::kForward;
}

HistoryTiltWheelTracker::HistoryTiltWheelTracker(
    base::TimeDelta cooldown,
    base::TimeDelta pending_timeout)
    : cooldown_(cooldown.is_negative() ? base::TimeDelta() : cooldown),
      pending_timeout_(pending_timeout.is_negative() ? base::TimeDelta()
                                                     : pending_timeout) {}

HistoryTiltWheelTracker::~HistoryTiltWheelTracker() = default;

TiltWheelNavigationDirection HistoryTiltWheelTracker::OnWheelEvent(
    const TiltWheelEventInput& input,
    base::TimeTicks now) {
  ExpirePendingIfStale(now);
  const TiltWheelNavigationDirection direction =
      ResolveTiltWheelDirection(input);
  if (direction == TiltWheelNavigationDirection::kNone ||
      IsInCooldown(direction, now)) {
    ResetPending();
    return TiltWheelNavigationDirection::kNone;
  }

  const int raw_sign = SignOf(input.delta_x);
  // Keep an in-flight same-direction tilt intact if a rapid hardware repeat
  // arrives before Blink ACKs the first tick so overscroll confirmation is not
  // lost and only one navigation can fire.
  if (pending_.has_value() && pending_->direction == direction &&
      pending_->raw_delta_x_sign == raw_sign && now >= pending_->timestamp &&
      (now - pending_->timestamp) < cooldown_) {
    return pending_->direction;
  }

  pending_ = PendingTilt{direction, raw_sign, now,
                         /*overscroll_confirmed=*/false};
  last_pending_timestamp_ = now;
  return direction;
}

void HistoryTiltWheelTracker::OnOverscrolled(bool propagates_x_scroll,
                                             double latest_overscroll_delta_x,
                                             double latest_overscroll_delta_y,
                                             base::TimeTicks now) {
  if (ExpirePendingIfStale(now) || !pending_.has_value()) {
    return;
  }
  // Ignore vertical or diagonal overscroll (e.g. an in-flight vertical scroll
  // at top/bottom of the page) so it can never confirm a horizontal tilt.
  if (!IsStrictlyHorizontalDelta(latest_overscroll_delta_x,
                                 latest_overscroll_delta_y)) {
    return;
  }
  // Blink's ScrollStateData negates WebGestureEvent::delta_x, so
  // DidOverscrollParams::latest_overscroll_delta.x has the opposite sign of
  // NSEvent.scrollingDeltaX / WebGestureEvent::delta_x.
  if (SignOf(latest_overscroll_delta_x) != -pending_->raw_delta_x_sign) {
    return;
  }
  pending_->overscroll_confirmed = propagates_x_scroll;
}

TiltWheelNavigationDirection HistoryTiltWheelTracker::OnGestureScrollUpdateAck(
    bool consumed,
    double delta_x,
    double delta_y,
    base::TimeTicks now) {
  if (ExpirePendingIfStale(now) || !pending_.has_value()) {
    return TiltWheelNavigationDirection::kNone;
  }
  if (!IsStrictlyHorizontalDelta(delta_x, delta_y)) {
    return TiltWheelNavigationDirection::kNone;
  }
  // Ignore stale ACKs from an earlier opposite-direction gesture so rapid
  // left->right tilts cannot cross-confirm the wrong direction.
  if (SignOf(delta_x) != pending_->raw_delta_x_sign) {
    return TiltWheelNavigationDirection::kNone;
  }

  const PendingTilt pending = *pending_;
  pending_.reset();
  last_pending_timestamp_ = pending.timestamp;
  if (consumed || !pending.overscroll_confirmed) {
    return TiltWheelNavigationDirection::kNone;
  }
  return pending.direction;
}

void HistoryTiltWheelTracker::RecordNavigation(
    TiltWheelNavigationDirection direction,
    base::TimeTicks timestamp) {
  if (direction == TiltWheelNavigationDirection::kBack) {
    last_back_navigation_ = timestamp;
  } else if (direction == TiltWheelNavigationDirection::kForward) {
    last_forward_navigation_ = timestamp;
  }
}

void HistoryTiltWheelTracker::ResetPending() {
  pending_.reset();
}

bool HistoryTiltWheelTracker::IsInCooldown(
    TiltWheelNavigationDirection direction,
    base::TimeTicks now) const {
  const std::optional<base::TimeTicks>& last =
      direction == TiltWheelNavigationDirection::kBack
          ? last_back_navigation_
          : last_forward_navigation_;
  if (!last.has_value()) {
    return false;
  }
  return now >= *last && (now - *last) < cooldown_;
}

bool HistoryTiltWheelTracker::ExpirePendingIfStale(base::TimeTicks now) {
  if (!pending_.has_value()) {
    return false;
  }
  if (now < pending_->timestamp ||
      (now - pending_->timestamp) > pending_timeout_) {
    pending_.reset();
    return true;
  }
  return false;
}

}  // namespace ahoi
