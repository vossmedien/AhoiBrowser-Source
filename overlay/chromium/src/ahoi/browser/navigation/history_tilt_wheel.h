// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_HISTORY_TILT_WHEEL_H_
#define AHOI_BROWSER_NAVIGATION_HISTORY_TILT_WHEEL_H_

#include <optional>

#include "base/time/time.h"

namespace ahoi {

enum class TiltWheelNavigationDirection {
  kNone = 0,
  kBack = 1,
  kForward = 2,
};

struct TiltWheelEventInput {
  bool is_precise = false;
  bool has_phase = false;
  bool has_disallowed_modifiers = false;
  bool direction_inverted_from_device = false;
  double delta_x = 0.0;
  double delta_y = 0.0;
};

// Resolves a discrete horizontal mouse tilt-wheel event (e.g. Logitech MX
// left/right wheel click) into a history navigation direction. Physical tilt
// left always maps to kBack and physical tilt right always maps to kForward,
// accounting for macOS's Natural Scrolling inversion. Rejects precise/phased
// gestures, modified scrolls (Shift/Cmd/Ctrl/Option), and non-horizontal
// events.
TiltWheelNavigationDirection ResolveTiltWheelDirection(
    const TiltWheelEventInput& input);

// Tracks discrete mouse tilt-wheel navigation candidates across Blink's async
// overscroll + GestureScrollUpdate ACK cycle so horizontally scrollable page
// content keeps priority, stale or opposite-direction/vertical ACKs never
// cross-confirm a tilt, and held tilt wheels are debounced per direction.
class HistoryTiltWheelTracker {
 public:
  static constexpr base::TimeDelta kDefaultCooldown = base::Milliseconds(300);
  static constexpr base::TimeDelta kDefaultPendingTimeout =
      base::Milliseconds(1000);

  explicit HistoryTiltWheelTracker(
      base::TimeDelta cooldown = kDefaultCooldown,
      base::TimeDelta pending_timeout = kDefaultPendingTimeout);
  HistoryTiltWheelTracker(const HistoryTiltWheelTracker&) = delete;
  HistoryTiltWheelTracker& operator=(const HistoryTiltWheelTracker&) = delete;
  ~HistoryTiltWheelTracker();

  // Arms a pending tilt candidate when `input` is a valid, non-cooled-down
  // discrete horizontal tilt. Non-tilt or cooled-down events clear stale
  // pending state and return kNone.
  TiltWheelNavigationDirection OnWheelEvent(const TiltWheelEventInput& input,
                                            base::TimeTicks now);

  // Records renderer root horizontal overscroll for the active pending tilt.
  // Ignores expired pending state, non-horizontal overscroll, and overscroll
  // whose horizontal sign does not match the pending tilt (in Blink/cc,
  // `latest_overscroll_delta.x` has the opposite sign of `NSEvent.scrollingDeltaX`
  // / `WebGestureEvent.data.scroll_update.delta_x`).
  void OnOverscrolled(bool propagates_x_scroll,
                      double latest_overscroll_delta_x,
                      double latest_overscroll_delta_y,
                      base::TimeTicks now);

  // Evaluates a GestureScrollUpdate ACK. Ignores expired pending state,
  // non-horizontal updates, and updates whose `delta_x` sign does not match
  // the pending tilt (without consuming the pending tilt). Returns the
  // confirmed direction only when a matching horizontal update was unconsumed
  // and propagating horizontal overscroll was confirmed.
  TiltWheelNavigationDirection OnGestureScrollUpdateAck(bool consumed,
                                                        double delta_x,
                                                        double delta_y,
                                                        base::TimeTicks now);

  // Activates the per-direction repeat cooldown after navigation executes.
  void RecordNavigation(TiltWheelNavigationDirection direction,
                        base::TimeTicks timestamp);

  // Clears any un-ACKed pending tilt without clearing active cooldowns.
  void ResetPending();

  bool has_pending() const { return pending_.has_value(); }
  base::TimeTicks last_pending_timestamp() const {
    return last_pending_timestamp_;
  }

 private:
  struct PendingTilt {
    TiltWheelNavigationDirection direction =
        TiltWheelNavigationDirection::kNone;
    // +1 when raw NSEvent/WebGestureEvent delta_x > 0, -1 when < 0.
    int raw_delta_x_sign = 0;
    base::TimeTicks timestamp;
    bool overscroll_confirmed = false;
  };

  bool IsInCooldown(TiltWheelNavigationDirection direction,
                    base::TimeTicks now) const;
  bool ExpirePendingIfStale(base::TimeTicks now);

  base::TimeDelta cooldown_;
  base::TimeDelta pending_timeout_;
  std::optional<PendingTilt> pending_;
  base::TimeTicks last_pending_timestamp_;
  std::optional<base::TimeTicks> last_back_navigation_;
  std::optional<base::TimeTicks> last_forward_navigation_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_NAVIGATION_HISTORY_TILT_WHEEL_H_
