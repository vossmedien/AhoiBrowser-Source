// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_magic_mouse.h"

#include <algorithm>
#include <cmath>

namespace ahoi {

namespace {

constexpr double kVerticalCancelThreshold = 30.0;
constexpr double kVerticalCancelRatio = 1.5;
constexpr double kOverscrollMatchEpsilon = 0.5;

bool IsFinitePair(double dx, double dy) {
  return std::isfinite(dx) && std::isfinite(dy);
}

}  // namespace

// static
MagicMouseSwipeDirection
MagicMouseHistorySwipeTracker::ResolveDiscreteSwipeDirection(double delta_x,
                                                             double delta_y) {
  if (!IsFinitePair(delta_x, delta_y) || delta_x == 0.0) {
    return MagicMouseSwipeDirection::kNone;
  }
  if (std::abs(delta_x) <= std::abs(delta_y)) {
    return MagicMouseSwipeDirection::kNone;
  }
  return delta_x > 0.0 ? MagicMouseSwipeDirection::kBack
                       : MagicMouseSwipeDirection::kForward;
}

// static
MagicMouseSwipeDirection
MagicMouseHistorySwipeTracker::DirectionForScrollDelta(double delta_x) {
  if (!std::isfinite(delta_x) || delta_x == 0.0) {
    return MagicMouseSwipeDirection::kNone;
  }
  return delta_x < 0.0 ? MagicMouseSwipeDirection::kForward
                       : MagicMouseSwipeDirection::kBack;
}

MagicMouseHistorySwipeTracker::MagicMouseHistorySwipeTracker() = default;
MagicMouseHistorySwipeTracker::~MagicMouseHistorySwipeTracker() = default;

void MagicMouseHistorySwipeTracker::Reset() {
  BeginNewGesture();
}

void MagicMouseHistorySwipeTracker::Cancel() {
  state_ = State::kCancelled;
  active_direction_ = MagicMouseSwipeDirection::kNone;
  awaiting_late_ack_ = false;
  momentum_ended_during_late_ack_ = false;
  late_ack_start_.reset();
}

void MagicMouseHistorySwipeTracker::BeginNewGesture() {
  state_ = State::kPending;
  active_direction_ = MagicMouseSwipeDirection::kNone;
  delta_x_ = 0.0;
  delta_y_ = 0.0;
  accumulated_abs_y_ = 0.0;
  seen_gesture_scroll_begin_ = false;
  waiting_for_first_scroll_ = false;
  horizontal_unconsumed_ = false;
  horizontal_consumed_ = false;
  overscroll_propagates_x_ = false;
  overscroll_direction_ = MagicMouseSwipeDirection::kNone;
  has_unmatched_overscroll_ = false;
  last_overscroll_propagates_x_ = false;
  last_overscroll_delta_x_ = 0.0;
  last_overscroll_delta_y_ = 0.0;
  awaiting_late_ack_ = false;
  momentum_ended_during_late_ack_ = false;
  late_ack_start_.reset();
}

void MagicMouseHistorySwipeTracker::AccumulateDelta(double dx, double dy) {
  if (!IsFinitePair(dx, dy)) {
    return;
  }
  delta_x_ += dx;
  delta_y_ += dy;
  accumulated_abs_y_ += std::abs(dy);
}

bool MagicMouseHistorySwipeTracker::IsVerticallyDominated() const {
  const double abs_x = std::abs(delta_x_);
  const double vertical = std::max(std::abs(delta_y_), accumulated_abs_y_);
  return vertical > kVerticalCancelThreshold &&
         vertical > abs_x * kVerticalCancelRatio;
}

bool MagicMouseHistorySwipeTracker::IsHorizontallyDominant() const {
  const double abs_x = std::abs(delta_x_);
  const double abs_y = std::abs(delta_y_);
  return abs_x > 0.0 && abs_x > abs_y && !IsVerticallyDominated();
}

bool MagicMouseHistorySwipeTracker::CanNavigate(
    MagicMouseSwipeDirection direction,
    bool can_navigate_back,
    bool can_navigate_forward) const {
  if (direction == MagicMouseSwipeDirection::kBack) {
    return can_navigate_back;
  }
  if (direction == MagicMouseSwipeDirection::kForward) {
    return can_navigate_forward;
  }
  return false;
}

bool MagicMouseHistorySwipeTracker::HasRendererConfirmation() const {
  return horizontal_unconsumed_ && overscroll_propagates_x_ &&
         !horizontal_consumed_;
}

bool MagicMouseHistorySwipeTracker::HasRendererConfirmationForDirection(
    MagicMouseSwipeDirection direction) const {
  if (!HasRendererConfirmation() ||
      direction == MagicMouseSwipeDirection::kNone) {
    return false;
  }
  return overscroll_direction_ == MagicMouseSwipeDirection::kNone ||
         overscroll_direction_ == direction;
}

double MagicMouseHistorySwipeTracker::DirectionalTravel(
    MagicMouseSwipeDirection direction) const {
  if (direction == MagicMouseSwipeDirection::kForward) {
    return -delta_x_;
  }
  if (direction == MagicMouseSwipeDirection::kBack) {
    return delta_x_;
  }
  return 0.0;
}

MagicMouseSwipeResult MagicMouseHistorySwipeTracker::MakeProgressResult(
    MagicMouseSwipeAction action,
    MagicMouseSwipeDirection direction,
    bool consume_event,
    bool started_from_tracking) const {
  MagicMouseSwipeResult result;
  result.action = action;
  result.direction = direction;
  const double raw = DirectionalTravel(direction) / kSwipeThreshold;
  result.finished = raw >= 1.0;
  result.progress = std::clamp(raw, 0.0, 1.0);
  result.consume_event = consume_event;
  result.started_from_tracking = started_from_tracking;
  return result;
}

void MagicMouseHistorySwipeTracker::OnGestureScrollBegin(bool synthetic,
                                                         bool is_momentum) {
  if (synthetic || is_momentum) {
    return;
  }
  seen_gesture_scroll_begin_ = true;
  waiting_for_first_scroll_ = true;
}

void MagicMouseHistorySwipeTracker::OnOverscrolled(
    bool propagates_x_scroll,
    double latest_overscroll_delta_x,
    double latest_overscroll_delta_y) {
  if (!propagates_x_scroll) {
    overscroll_propagates_x_ = false;
    overscroll_direction_ = MagicMouseSwipeDirection::kNone;
    has_unmatched_overscroll_ = true;
    last_overscroll_propagates_x_ = false;
    last_overscroll_delta_x_ = latest_overscroll_delta_x;
    last_overscroll_delta_y_ = latest_overscroll_delta_y;
    awaiting_late_ack_ = false;
    late_ack_start_.reset();
    return;
  }
  // Ignore purely vertical root overscroll (e.g. top/bottom bounce while
  // scrolling vertically) so it cannot confirm a horizontal swipe. Keep
  // zero-delta overscroll notifications valid for synthetic unit tests that
  // populate only `overscroll_behavior.x`.
  if (latest_overscroll_delta_x == 0.0 && latest_overscroll_delta_y != 0.0) {
    return;
  }
  overscroll_propagates_x_ = true;
  // Blink negates WebGestureEvent::delta_x, so negative overscroll confirms
  // Back (+delta_x) and positive confirms Forward (-delta_x). Zero stays
  // direction-agnostic for synthetic unit tests.
  if (std::isfinite(latest_overscroll_delta_x) &&
      latest_overscroll_delta_x != 0.0) {
    overscroll_direction_ = latest_overscroll_delta_x < 0.0
                                ? MagicMouseSwipeDirection::kBack
                                : MagicMouseSwipeDirection::kForward;
  } else {
    overscroll_direction_ = MagicMouseSwipeDirection::kNone;
  }
  has_unmatched_overscroll_ = true;
  last_overscroll_propagates_x_ = true;
  last_overscroll_delta_x_ = latest_overscroll_delta_x;
  last_overscroll_delta_y_ = latest_overscroll_delta_y;
}

MagicMouseSwipeResult MagicMouseHistorySwipeTracker::OnGestureScrollUpdateAck(
    bool consumed,
    bool is_momentum,
    double delta_x,
    double delta_y,
    double device_scale_factor,
    bool system_swipe_enabled,
    bool delegate_allows_swiping,
    bool can_navigate_back,
    bool can_navigate_forward,
    base::TimeTicks now) {
  MagicMouseSwipeResult result;
  if (is_momentum) {
    return result;
  }
  if (!seen_gesture_scroll_begin_) {
    // Discard stale ACKs (and any immediately preceding DidOverscroll) from a
    // previous gesture arriving between NSEventPhaseBegan and this gesture's
    // GestureScrollBegin.
    has_unmatched_overscroll_ = false;
    overscroll_propagates_x_ = false;
    overscroll_direction_ = MagicMouseSwipeDirection::kNone;
    return result;
  }

  const double scale =
      (std::isfinite(device_scale_factor) && device_scale_factor > 0.0)
          ? device_scale_factor
          : 1.0;
  const bool delta_sign_matches =
      std::isfinite(delta_x) &&
      (delta_x == 0.0 || delta_x_ == 0.0 || (delta_x * delta_x_ > 0.0));
  const bool overscroll_sign_matches =
      std::isfinite(last_overscroll_delta_x_) &&
      (last_overscroll_delta_x_ == 0.0 || delta_x_ == 0.0 ||
       (last_overscroll_delta_x_ * delta_x_ < 0.0));

  // Blink scales WebGestureEvent deltas by device_scale_factor and negates them
  // in ScrollStateData, so `latest_overscroll_delta_x` has opposite sign and
  // `scale * |delta_x|` magnitude when 100% of horizontal travel overscrolled.
  // Require `delta_y != 0.0` so a purely horizontal consumed scroll on a wide
  // container can never be rescued as vertical finger-arc wobble.
  const bool full_horizontal_root_overscroll =
      has_unmatched_overscroll_ && last_overscroll_propagates_x_ &&
      IsFinitePair(delta_x, delta_y) && std::abs(delta_x) > 0.0 &&
      delta_y != 0.0 && std::abs(delta_x) > std::abs(delta_y) &&
      delta_sign_matches && overscroll_sign_matches &&
      (last_overscroll_delta_x_ * delta_x < 0.0) &&
      std::abs(last_overscroll_delta_x_) + kOverscrollMatchEpsilon >=
          std::abs(delta_x) * scale;
  has_unmatched_overscroll_ = false;

  if (!consumed) {
    const bool is_horizontal_or_synthetic =
        IsFinitePair(delta_x, delta_y) &&
        (delta_y == 0.0 || std::abs(delta_x) >= std::abs(delta_y));
    if (delta_sign_matches && overscroll_sign_matches &&
        is_horizontal_or_synthetic) {
      if (waiting_for_first_scroll_) {
        horizontal_unconsumed_ = true;
      } else if (!horizontal_consumed_ &&
                 std::abs(delta_x) > std::abs(delta_y)) {
        horizontal_unconsumed_ = true;
      }
    }
  } else if (full_horizontal_root_overscroll && !horizontal_consumed_) {
    horizontal_unconsumed_ = true;
  } else if (delta_x != 0.0 || delta_y == 0.0) {
    horizontal_consumed_ = true;
    horizontal_unconsumed_ = false;
    awaiting_late_ack_ = false;
    late_ack_start_.reset();
  }
  waiting_for_first_scroll_ = false;

  if (!awaiting_late_ack_ || state_ != State::kPending) {
    return result;
  }
  if (!late_ack_start_.has_value() || now < *late_ack_start_ ||
      (now - *late_ack_start_) > kLateAckTimeout) {
    awaiting_late_ack_ = false;
    late_ack_start_.reset();
    return result;
  }
  const MagicMouseSwipeDirection direction = DirectionForScrollDelta(delta_x_);
  if (!HasRendererConfirmationForDirection(direction) ||
      !system_swipe_enabled || !delegate_allows_swiping ||
      !IsHorizontallyDominant()) {
    return result;
  }
  if (!CanNavigate(direction, can_navigate_back, can_navigate_forward)) {
    awaiting_late_ack_ = false;
    late_ack_start_.reset();
    return result;
  }

  awaiting_late_ack_ = false;
  late_ack_start_.reset();
  active_direction_ = direction;

  if (DirectionalTravel(direction) >= kSwipeThreshold) {
    state_ = State::kCompleted;
    return MakeProgressResult(MagicMouseSwipeAction::kNavigateAndComplete,
                              direction, /*consume_event=*/false,
                              /*started_from_tracking=*/false);
  }
  if (!momentum_ended_during_late_ack_ &&
      DirectionalTravel(direction) >= kMinimumFlickDistance) {
    state_ = State::kAwaitingMomentum;
    return MakeProgressResult(MagicMouseSwipeAction::kStartTracking, direction,
                              /*consume_event=*/false,
                              /*started_from_tracking=*/false);
  }
  state_ = State::kCancelled;
  active_direction_ = MagicMouseSwipeDirection::kNone;
  return result;
}

MagicMouseSwipeDirection
MagicMouseHistorySwipeTracker::PendingCandidateDirection(
    double extra_delta_x,
    double extra_delta_y) const {
  const double total_x =
      delta_x_ + (std::isfinite(extra_delta_x) ? extra_delta_x : 0.0);
  const double total_y =
      delta_y_ + (std::isfinite(extra_delta_y) ? extra_delta_y : 0.0);
  const double abs_x = std::abs(total_x);
  const double abs_y = std::abs(total_y);
  if (abs_x == 0.0 || abs_x <= abs_y) {
    return MagicMouseSwipeDirection::kNone;
  }
  return DirectionForScrollDelta(total_x);
}

MagicMouseSwipeResult MagicMouseHistorySwipeTracker::OnInactivityTimeout() {
  MagicMouseSwipeResult result;
  if (state_ != State::kTracking && state_ != State::kAwaitingMomentum) {
    return result;
  }
  Cancel();
  result.action = MagicMouseSwipeAction::kCancel;
  return result;
}

MagicMouseSwipeResult MagicMouseHistorySwipeTracker::OnScrollEvent(
    const MagicMouseScrollInput& input,
    bool can_navigate_back,
    bool can_navigate_forward,
    base::TimeTicks now) {
  MagicMouseSwipeResult result;

  if (input.phase == MagicMouseSwipePhase::kMayBegin) {
    BeginNewGesture();
    return result;
  }

  if (input.phase == MagicMouseSwipePhase::kBegan) {
    BeginNewGesture();
    if (input.has_disallowed_modifiers) {
      Cancel();
      return result;
    }
    AccumulateDelta(input.delta_x, input.delta_y);
    return result;
  }

  // Swallow remaining momentum / tail events after navigation already fired.
  if (state_ == State::kCompleted) {
    if (input.phase == MagicMouseSwipePhase::kChanged ||
        input.momentum_phase == MagicMouseSwipePhase::kBegan ||
        input.momentum_phase == MagicMouseSwipePhase::kChanged) {
      result.action = MagicMouseSwipeAction::kConsumeOnly;
      result.consume_event = true;
    }
    return result;
  }

  if (state_ == State::kCancelled) {
    return result;
  }

  const bool is_momentum = input.phase == MagicMouseSwipePhase::kNone &&
                           input.momentum_phase != MagicMouseSwipePhase::kNone;
  const MagicMouseSwipePhase active_phase =
      input.phase != MagicMouseSwipePhase::kNone ? input.phase
                                                 : input.momentum_phase;

  if (active_phase == MagicMouseSwipePhase::kCancelled) {
    const bool was_tracking = is_tracking();
    Cancel();
    if (was_tracking) {
      result.action = MagicMouseSwipeAction::kCancel;
      result.consume_event = true;
    }
    return result;
  }

  if (input.has_disallowed_modifiers) {
    if (is_tracking()) {
      Cancel();
      result.action = MagicMouseSwipeAction::kCancel;
      return result;
    }
    awaiting_late_ack_ = false;
    late_ack_start_.reset();
    return result;
  }

  // Active tracking or post-lift momentum continuation.
  if (state_ == State::kTracking || state_ == State::kAwaitingMomentum) {
    if (active_phase == MagicMouseSwipePhase::kBegan ||
        active_phase == MagicMouseSwipePhase::kChanged) {
      AccumulateDelta(input.delta_x, input.delta_y);
      if (IsVerticallyDominated()) {
        Cancel();
        result.action = MagicMouseSwipeAction::kCancel;
        return result;
      }
      // Once finger has lifted into momentum, navigate immediately when flick
      // momentum carries progress across the threshold so navigation feels
      // snappy without waiting for inertial coast to hit zero.
      if (state_ == State::kAwaitingMomentum &&
          DirectionalTravel(active_direction_) >= kSwipeThreshold) {
        const MagicMouseSwipeDirection dir = active_direction_;
        state_ = State::kCompleted;
        return MakeProgressResult(MagicMouseSwipeAction::kNavigateAndComplete,
                                  dir, /*consume_event=*/true,
                                  /*started_from_tracking=*/true);
      }
      return MakeProgressResult(MagicMouseSwipeAction::kUpdateTracking,
                                active_direction_, /*consume_event=*/true,
                                /*started_from_tracking=*/true);
    }

    if (active_phase == MagicMouseSwipePhase::kEnded) {
      AccumulateDelta(input.delta_x, input.delta_y);
      const MagicMouseSwipeDirection dir = active_direction_;
      const double travel = DirectionalTravel(dir);
      if (travel >= kSwipeThreshold) {
        state_ = State::kCompleted;
        return MakeProgressResult(MagicMouseSwipeAction::kNavigateAndComplete,
                                  dir, /*consume_event=*/true,
                                  /*started_from_tracking=*/true);
      }
      // Direct finger lift mid-flick: keep overlay alive briefly so macOS
      // momentum events arriving right after Ended can finish the gesture.
      if (!is_momentum && state_ == State::kTracking &&
          travel >= kMinimumFlickDistance && !IsVerticallyDominated()) {
        state_ = State::kAwaitingMomentum;
        return MakeProgressResult(MagicMouseSwipeAction::kWaitForMomentum, dir,
                                  /*consume_event=*/true,
                                  /*started_from_tracking=*/true);
      }
      Cancel();
      result.action = MagicMouseSwipeAction::kCancel;
      result.consume_event = true;
      return result;
    }
    return result;
  }

  // State::kPending.
  if (is_momentum) {
    // Momentum must never initiate a swipe on its own. However, if a brisk
    // direct-phase flick already ended while Blink's ACK was still in flight,
    // accumulate same-axis momentum while keeping events unconsumed until ACK.
    if (!awaiting_late_ack_) {
      return result;
    }
    if (!late_ack_start_.has_value() || now < *late_ack_start_ ||
        (now - *late_ack_start_) > kLateAckTimeout) {
      awaiting_late_ack_ = false;
      late_ack_start_.reset();
      return result;
    }
    if (input.momentum_phase == MagicMouseSwipePhase::kBegan ||
        input.momentum_phase == MagicMouseSwipePhase::kChanged) {
      AccumulateDelta(input.delta_x, input.delta_y);
      if (IsVerticallyDominated()) {
        awaiting_late_ack_ = false;
        late_ack_start_.reset();
      }
    } else if (input.momentum_phase == MagicMouseSwipePhase::kEnded) {
      momentum_ended_during_late_ack_ = true;
    }
    return result;
  }

  if (input.phase == MagicMouseSwipePhase::kChanged) {
    AccumulateDelta(input.delta_x, input.delta_y);
    const MagicMouseSwipeDirection direction =
        DirectionForScrollDelta(delta_x_);
    if (!input.system_swipe_enabled || !input.delegate_allows_swiping ||
        !HasRendererConfirmationForDirection(direction) ||
        !IsHorizontallyDominant()) {
      return result;
    }
    if (!CanNavigate(direction, can_navigate_back, can_navigate_forward)) {
      return result;
    }
    active_direction_ = direction;
    state_ = State::kTracking;
    return MakeProgressResult(MagicMouseSwipeAction::kStartTracking, direction,
                              /*consume_event=*/true,
                              /*started_from_tracking=*/false);
  }

  if (input.phase == MagicMouseSwipePhase::kEnded) {
    AccumulateDelta(input.delta_x, input.delta_y);
    if (!input.system_swipe_enabled || !input.delegate_allows_swiping ||
        horizontal_consumed_ || !IsHorizontallyDominant()) {
      return result;
    }
    const MagicMouseSwipeDirection direction =
        DirectionForScrollDelta(delta_x_);
    const double travel = DirectionalTravel(direction);
    if (HasRendererConfirmationForDirection(direction)) {
      if (!CanNavigate(direction, can_navigate_back, can_navigate_forward)) {
        return result;
      }
      active_direction_ = direction;
      if (travel >= kSwipeThreshold) {
        state_ = State::kCompleted;
        return MakeProgressResult(MagicMouseSwipeAction::kNavigateAndComplete,
                                  direction, /*consume_event=*/true,
                                  /*started_from_tracking=*/false);
      }
      if (travel >= kMinimumFlickDistance) {
        state_ = State::kAwaitingMomentum;
        return MakeProgressResult(MagicMouseSwipeAction::kWaitForMomentum,
                                  direction, /*consume_event=*/true,
                                  /*started_from_tracking=*/false);
      }
      return result;
    }

    // Renderer ACK has not arrived yet for a brisk direct-phase horizontal
    // flick: remember it briefly so OnGestureScrollUpdateAck can resolve it
    // once Blink confirms unconsumed horizontal root overscroll.
    if (travel >= kMinimumFlickDistance) {
      awaiting_late_ack_ = true;
      momentum_ended_during_late_ack_ = false;
      late_ack_start_ = now;
    }
    return result;
  }

  return result;
}

}  // namespace ahoi
