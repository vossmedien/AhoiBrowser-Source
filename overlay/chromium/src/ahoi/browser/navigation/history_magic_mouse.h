// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_HISTORY_MAGIC_MOUSE_H_
#define AHOI_BROWSER_NAVIGATION_HISTORY_MAGIC_MOUSE_H_

#include <optional>

#include "base/time/time.h"

namespace ahoi {

enum class MagicMouseSwipeDirection {
  kNone = 0,
  kBack = 1,
  kForward = 2,
};

enum class MagicMouseSwipePhase {
  kNone = 0,
  kMayBegin = 1,
  kBegan = 2,
  kChanged = 3,
  kEnded = 4,
  kCancelled = 5,
};

enum class MagicMouseSwipeAction {
  kPassThrough = 0,
  kStartTracking = 1,
  kUpdateTracking = 2,
  kWaitForMomentum = 3,
  kNavigateAndComplete = 4,
  kCancel = 5,
  kConsumeOnly = 6,
};

struct MagicMouseScrollInput {
  MagicMouseSwipePhase phase = MagicMouseSwipePhase::kNone;
  MagicMouseSwipePhase momentum_phase = MagicMouseSwipePhase::kNone;
  bool has_disallowed_modifiers = false;
  bool system_swipe_enabled = true;
  bool delegate_allows_swiping = true;
  double delta_x = 0.0;
  double delta_y = 0.0;
};

struct MagicMouseSwipeResult {
  MagicMouseSwipeAction action = MagicMouseSwipeAction::kPassThrough;
  MagicMouseSwipeDirection direction = MagicMouseSwipeDirection::kNone;
  double progress = 0.0;
  bool finished = false;
  bool consume_event = false;
  bool started_from_tracking = false;
};

// Pure state machine for touchless macOS history swipes (Apple Magic Mouse
// 1-finger horizontal swipes and touchscreen scroll emulation) where AppKit
// delivers phased NSEventTypeScrollWheel streams without -touches*WithEvent:
// callbacks.
//
// Handles real-world Magic Mouse event characteristics that broke Chromium
// M160's touchless path:
//  - preserves initial scrollingDeltaX/Y carried on NSEventPhaseBegan and
//    NSEventPhaseEnded instead of dropping them;
//  - tolerates slight initial vertical finger-arc wobble on vertically
//    scrollable pages without permanently poisoning the gesture when Blink
//    confirms full horizontal root overscroll, while still locking out
//    horizontally scrollable containers (tables, carousels, canvases) and
//    CSS overscroll-behavior-x: none/contain;
//  - continues brisk 1-finger flicks across finger lift into momentum (with a
//    bounded grace timeout when no momentum follows) and resolves late
//    renderer ACKs that arrive after NSEventPhaseEnded within a short TTL.
class MagicMouseHistorySwipeTracker {
 public:
  // Horizontal travel in points required to complete history navigation on a
  // touchless surface (~55 mm Apple Magic Mouse).
  static constexpr double kSwipeThreshold = 60.0;
  // Minimum direct-phase horizontal travel before finger lift is treated as a
  // flick eligible for momentum continuation or late-ACK resolution.
  static constexpr double kMinimumFlickDistance = 24.0;
  // Maximum wait after NSEventPhaseEnded for an in-flight renderer ACK.
  static constexpr base::TimeDelta kLateAckTimeout = base::Milliseconds(350);

  // Resolves AppKit -swipeWithEvent: deltas (2-finger Magic Mouse or 3-finger
  // Trackpad swipe). Positive delta_x is swipe left (Back); negative delta_x
  // is swipe right (Forward).
  static MagicMouseSwipeDirection ResolveDiscreteSwipeDirection(double delta_x,
                                                                double delta_y);

  // Resolves touchless horizontal scroll direction from accumulated delta_x
  // (positive scrollingDeltaX -> Back, negative -> Forward).
  static MagicMouseSwipeDirection DirectionForScrollDelta(double delta_x);

  MagicMouseHistorySwipeTracker();
  MagicMouseHistorySwipeTracker(const MagicMouseHistorySwipeTracker&) = delete;
  MagicMouseHistorySwipeTracker& operator=(
      const MagicMouseHistorySwipeTracker&) = delete;
  ~MagicMouseHistorySwipeTracker();

  // Resets all per-gesture state (e.g. when a trackpad touch begins or the
  // host cancels the gesture).
  void Reset();

  // Marks the current gesture as cancelled (keeping momentum from re-entering).
  void Cancel();

  // Records Blink GestureScrollBegin ACK (non-synthetic, non-momentum only).
  void OnGestureScrollBegin(bool synthetic, bool is_momentum);

  // Records Blink root overscroll notification.
  void OnOverscrolled(bool propagates_x_scroll,
                      double latest_overscroll_delta_x,
                      double latest_overscroll_delta_y);

  // Records Blink GestureScrollUpdate ACK. `device_scale_factor` is the host
  // window's backing scale factor (e.g. 2.0 on Retina), which Blink applies to
  // `latest_overscroll_delta` while ACK `delta_x`/`delta_y` remain in DIPs.
  // When a brisk Magic Mouse flick already received NSEventPhaseEnded before
  // this ACK arrived, returns kNavigateAndComplete / kStartTracking / kCancel
  // if confirmation completes within kLateAckTimeout.
  MagicMouseSwipeResult OnGestureScrollUpdateAck(bool consumed,
                                                 bool is_momentum,
                                                 double delta_x,
                                                 double delta_y,
                                                 double device_scale_factor,
                                                 bool system_swipe_enabled,
                                                 bool delegate_allows_swiping,
                                                 bool can_navigate_back,
                                                 bool can_navigate_forward,
                                                 base::TimeTicks now);

  // Processes one touchless phased scroll event. `can_navigate_back` and
  // `can_navigate_forward` are evaluated by the caller for the gesture's
  // candidate direction (or both).
  MagicMouseSwipeResult OnScrollEvent(const MagicMouseScrollInput& input,
                                      bool can_navigate_back,
                                      bool can_navigate_forward,
                                      base::TimeTicks now);

  // Called when no scroll/momentum event arrives within the active tracking or
  // post-lift momentum grace window, ensuring the overlay never strands.
  MagicMouseSwipeResult OnInactivityTimeout();

  // Candidate direction for the current accumulated horizontal travel, or
  // kNone when not horizontally dominant. Used by Objective-C callers to gate
  // preference/delegate checks off the 120-Hz vertical-scroll hotpath.
  MagicMouseSwipeDirection PendingCandidateDirection(
      double extra_delta_x = 0.0,
      double extra_delta_y = 0.0) const;

  bool HasRendererConfirmationForDirection(
      MagicMouseSwipeDirection direction) const;

  bool is_tracking() const {
    return state_ == State::kTracking || state_ == State::kAwaitingMomentum;
  }
  bool is_awaiting_momentum() const {
    return state_ == State::kAwaitingMomentum;
  }
  bool is_completed() const { return state_ == State::kCompleted; }
  bool is_awaiting_late_ack() const { return awaiting_late_ack_; }
  bool is_horizontal_consumed() const { return horizontal_consumed_; }
  bool has_renderer_confirmation() const { return HasRendererConfirmation(); }
  MagicMouseSwipeDirection active_direction() const {
    return active_direction_;
  }
  double delta_x() const { return delta_x_; }
  double delta_y() const { return delta_y_; }

 private:
  enum class State {
    kPending = 0,
    kTracking = 1,
    kAwaitingMomentum = 2,
    kCompleted = 3,
    kCancelled = 4,
  };

  void BeginNewGesture();
  void AccumulateDelta(double dx, double dy);
  bool IsVerticallyDominated() const;
  bool IsHorizontallyDominant() const;
  bool CanNavigate(MagicMouseSwipeDirection direction,
                   bool can_navigate_back,
                   bool can_navigate_forward) const;
  bool HasRendererConfirmation() const;
  double DirectionalTravel(MagicMouseSwipeDirection direction) const;
  MagicMouseSwipeResult MakeProgressResult(MagicMouseSwipeAction action,
                                           MagicMouseSwipeDirection direction,
                                           bool consume_event,
                                           bool started_from_tracking) const;

  State state_ = State::kPending;
  MagicMouseSwipeDirection active_direction_ = MagicMouseSwipeDirection::kNone;

  double delta_x_ = 0.0;
  double delta_y_ = 0.0;
  double accumulated_abs_y_ = 0.0;

  // Renderer confirmation state for the current gesture.
  bool seen_gesture_scroll_begin_ = false;
  bool waiting_for_first_scroll_ = false;
  bool horizontal_unconsumed_ = false;
  bool horizontal_consumed_ = false;
  bool overscroll_propagates_x_ = false;
  MagicMouseSwipeDirection overscroll_direction_ =
      MagicMouseSwipeDirection::kNone;

  // Most recent unmatched DidOverscroll payload, paired with the immediately
  // following GestureScrollUpdate ACK from InputRouterImpl.
  bool has_unmatched_overscroll_ = false;
  bool last_overscroll_propagates_x_ = false;
  double last_overscroll_delta_x_ = 0.0;
  double last_overscroll_delta_y_ = 0.0;

  // Late-ACK recovery state when NSEventPhaseEnded arrives before Blink ACKs.
  bool awaiting_late_ack_ = false;
  bool momentum_ended_during_late_ack_ = false;
  std::optional<base::TimeTicks> late_ack_start_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_NAVIGATION_HISTORY_MAGIC_MOUSE_H_
