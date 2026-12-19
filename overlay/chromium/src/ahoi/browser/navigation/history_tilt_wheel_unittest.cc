// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_tilt_wheel.h"

#include <limits>

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

TiltWheelEventInput MakeTiltInput(double delta_x,
                                  double delta_y = 0.0,
                                  bool inverted = false) {
  TiltWheelEventInput input;
  input.is_precise = false;
  input.has_phase = false;
  input.has_disallowed_modifiers = false;
  input.direction_inverted_from_device = inverted;
  input.delta_x = delta_x;
  input.delta_y = delta_y;
  return input;
}

TEST(HistoryTiltWheelTest, PhysicalDirectionRespectsNaturalScrollingToggle) {
  // Natural Scrolling OFF (macOS classic): left tilt has positive deltaX,
  // right tilt has negative deltaX.
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            ResolveTiltWheelDirection(MakeTiltInput(+1.0, 0.0, false)));
  EXPECT_EQ(TiltWheelNavigationDirection::kForward,
            ResolveTiltWheelDirection(MakeTiltInput(-1.0, 0.0, false)));

  // Natural Scrolling ON: macOS negates deltaX; un-inverting keeps physical
  // tilt left = Back and physical tilt right = Forward.
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            ResolveTiltWheelDirection(MakeTiltInput(-1.0, 0.0, true)));
  EXPECT_EQ(TiltWheelNavigationDirection::kForward,
            ResolveTiltWheelDirection(MakeTiltInput(+1.0, 0.0, true)));
}

TEST(HistoryTiltWheelTest, RejectsPrecisePhasedModifiedAndNonHorizontalEvents) {
  TiltWheelEventInput precise = MakeTiltInput(+1.0);
  precise.is_precise = true;
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(precise));

  TiltWheelEventInput phased = MakeTiltInput(+1.0);
  phased.has_phase = true;
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(phased));

  // Shift+Scroll (horizontal wheel scroll) and Cmd/Ctrl/Option+Tilt must never
  // trigger history navigation.
  TiltWheelEventInput modified = MakeTiltInput(+1.0);
  modified.has_disallowed_modifiers = true;
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(modified));

  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(MakeTiltInput(0.0, +1.0)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(MakeTiltInput(+1.0, +1.0)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(MakeTiltInput(+1.0, -2.0)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(MakeTiltInput(0.0, 0.0)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            ResolveTiltWheelDirection(
                MakeTiltInput(std::numeric_limits<double>::quiet_NaN(), 0.0)));

  // Horizontal-dominant tilt with slight vertical wobble still resolves.
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            ResolveTiltWheelDirection(MakeTiltInput(+2.0, -0.5)));
}

TEST(HistoryTiltWheelTest, RequiresUnconsumedHorizontalOverscrollConfirmation) {
  HistoryTiltWheelTracker tracker;
  const base::TimeTicks t0 = base::TimeTicks() + base::Seconds(10);

  // 1) Consumed horizontal scroll (e.g. wide table/canvas) never navigates.
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t0));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/true, +40.0, 0.0,
                                             t0 + base::Milliseconds(5)));
  EXPECT_FALSE(tracker.has_pending());

  // 2) Partial scroll at edge (overscroll signalled, but scroll was consumed)
  //    must still not navigate until the user tilts again at the edge.
  const base::TimeTicks t1 = t0 + base::Milliseconds(100);
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t1));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -20.0, 0.0,
                         t1 + base::Milliseconds(4));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/true, +40.0, 0.0,
                                             t1 + base::Milliseconds(5)));

  // 3) CSS overscroll-behavior-x: none / contain suppresses navigation.
  const base::TimeTicks t2 = t0 + base::Milliseconds(200);
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t2));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/false, -40.0, 0.0,
                         t2 + base::Milliseconds(4));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t2 + base::Milliseconds(5)));

  // 4) Missing overscroll notification suppresses navigation.
  const base::TimeTicks t3 = t0 + base::Milliseconds(300);
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t3));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t3 + base::Milliseconds(5)));

  // 5) Propagating horizontal overscroll (opposite sign of delta_x) +
  //    unconsumed matching ACK confirms navigation.
  const base::TimeTicks t4 = t0 + base::Milliseconds(400);
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t4));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t4 + base::Milliseconds(4));
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t4 + base::Milliseconds(5)));
}

TEST(HistoryTiltWheelTest, RejectsVerticalOverscrollAndOppositeDirectionAck) {
  HistoryTiltWheelTracker tracker;
  const base::TimeTicks t0 = base::TimeTicks() + base::Seconds(30);

  // Pure vertical overscroll (e.g. in-flight vertical scroll at top of page)
  // must NOT confirm a horizontal tilt.
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t0));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 0.0, -40.0,
                         t0 + base::Milliseconds(2));
  // In-flight vertical and zero-delta GSU ACKs are ignored without clearing
  // the pending horizontal tilt.
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, 0.0, +40.0,
                                             t0 + base::Milliseconds(3)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, 0.0, 0.0,
                                             t0 + base::Milliseconds(4)));
  EXPECT_TRUE(tracker.has_pending());
  // Because vertical overscroll did not confirm horizontal overscroll, an
  // unconsumed horizontal GSU without horizontal overscroll does NOT navigate.
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t0 + base::Milliseconds(5)));
  EXPECT_FALSE(tracker.has_pending());

  // Rapid left (+1) followed by right (-1) before left's ACK arrives: left's
  // stale overscroll (-40) and GSU (+40) must NOT cross-confirm kForward!
  const base::TimeTicks t1 = t0 + base::Milliseconds(100);
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t1));
  ASSERT_EQ(TiltWheelNavigationDirection::kForward,
            tracker.OnWheelEvent(MakeTiltInput(-1.0),
                                 t1 + base::Milliseconds(5)));
  // Stale overscroll + GSU from the earlier left (+1) tilt arrive:
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t1 + base::Milliseconds(8));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t1 + base::Milliseconds(9)));
  // Pending kForward is still armed until its own (-40) GSU arrives:
  EXPECT_TRUE(tracker.has_pending());
  // Right tilt was consumed by wide content (no +40 overscroll): must NOT fire.
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/true, -40.0, 0.0,
                                             t1 + base::Milliseconds(12)));
  EXPECT_FALSE(tracker.has_pending());
}

TEST(HistoryTiltWheelTest, ExpiresPendingTiltAfterTimeout) {
  HistoryTiltWheelTracker tracker(base::Milliseconds(300),
                                  base::Milliseconds(1000));
  const base::TimeTicks t0 = base::TimeTicks() + base::Seconds(40);

  // If JS wheel handler calls preventDefault() (no GSU ACK arrives), pending
  // state expires after 1000 ms so a later unrelated overscroll cannot fire.
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t0));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t0 + base::Milliseconds(1001));
  EXPECT_FALSE(tracker.has_pending());
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t0 + base::Milliseconds(1002)));
}

TEST(HistoryTiltWheelTest, EnforcesPerDirectionCooldownForHeldTiltWheel) {
  HistoryTiltWheelTracker tracker(base::Milliseconds(300));
  const base::TimeTicks t0 = base::TimeTicks() + base::Seconds(50);

  // First left tilt confirms and records Back navigation.
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t0));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t0 + base::Milliseconds(4));
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t0 + base::Milliseconds(5)));
  tracker.RecordNavigation(TiltWheelNavigationDirection::kBack,
                           tracker.last_pending_timestamp());

  // Repeat left ticks inside 300 ms cooldown are suppressed.
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnWheelEvent(MakeTiltInput(+1.0),
                                 t0 + base::Milliseconds(80)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnWheelEvent(MakeTiltInput(+1.0),
                                 t0 + base::Milliseconds(299)));

  // Opposite direction (right tilt -> Forward) works immediately.
  const base::TimeTicks t_right = t0 + base::Milliseconds(120);
  ASSERT_EQ(TiltWheelNavigationDirection::kForward,
            tracker.OnWheelEvent(MakeTiltInput(-1.0), t_right));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, +40.0, 0.0,
                         t_right + base::Milliseconds(4));
  EXPECT_EQ(TiltWheelNavigationDirection::kForward,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, -40.0, 0.0,
                                             t_right + base::Milliseconds(5)));
  tracker.RecordNavigation(TiltWheelNavigationDirection::kForward,
                           tracker.last_pending_timestamp());

  // Once 300 ms elapses, a fresh left tilt navigates Back again.
  const base::TimeTicks t_back2 = t0 + base::Milliseconds(300);
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t_back2));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t_back2 + base::Milliseconds(4));
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t_back2 + base::Milliseconds(5)));
}

TEST(HistoryTiltWheelTest, RapidPreAckRepeatAndNonTiltReset) {
  HistoryTiltWheelTracker tracker(base::Milliseconds(300));
  const base::TimeTicks t0 = base::TimeTicks() + base::Seconds(20);

  // A rapid repeat tick arriving before Blink ACKs must not clobber overscroll
  // state or cause double navigation.
  ASSERT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0), t0));
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -40.0, 0.0,
                         t0 + base::Milliseconds(5));
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnWheelEvent(MakeTiltInput(+1.0),
                                 t0 + base::Milliseconds(10)));
  EXPECT_EQ(TiltWheelNavigationDirection::kBack,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t0 + base::Milliseconds(12)));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, +40.0, 0.0,
                                             t0 + base::Milliseconds(15)));

  // A subsequent vertical wheel event clears stale pending tilt state.
  const base::TimeTicks t1 = t0 + base::Milliseconds(400);
  ASSERT_EQ(TiltWheelNavigationDirection::kForward,
            tracker.OnWheelEvent(MakeTiltInput(-1.0), t1));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnWheelEvent(MakeTiltInput(0.0, +1.0),
                                 t1 + base::Milliseconds(20)));
  EXPECT_FALSE(tracker.has_pending());
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, +40.0, 0.0,
                         t1 + base::Milliseconds(25));
  EXPECT_EQ(TiltWheelNavigationDirection::kNone,
            tracker.OnGestureScrollUpdateAck(/*consumed=*/false, -40.0, 0.0,
                                             t1 + base::Milliseconds(26)));
}

}  // namespace
}  // namespace ahoi
