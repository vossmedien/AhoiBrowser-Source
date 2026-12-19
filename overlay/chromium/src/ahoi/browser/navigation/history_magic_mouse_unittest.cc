// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_magic_mouse.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

base::TimeTicks AtMs(int64_t ms) {
  return base::TimeTicks() + base::Milliseconds(ms);
}

MagicMouseScrollInput DirectScroll(MagicMouseSwipePhase phase,
                                   double dx,
                                   double dy = 0.0) {
  MagicMouseScrollInput input;
  input.phase = phase;
  input.delta_x = dx;
  input.delta_y = dy;
  return input;
}

MagicMouseScrollInput MomentumScroll(MagicMouseSwipePhase momentum_phase,
                                     double dx,
                                     double dy = 0.0) {
  MagicMouseScrollInput input;
  input.momentum_phase = momentum_phase;
  input.delta_x = dx;
  input.delta_y = dy;
  return input;
}

MagicMouseSwipeResult AckUpdate(MagicMouseHistorySwipeTracker& tracker,
                                bool consumed,
                                double dx,
                                double dy,
                                int64_t ms,
                                double scale = 1.0,
                                bool can_back = true,
                                bool can_forward = true) {
  return tracker.OnGestureScrollUpdateAck(
      consumed, /*is_momentum=*/false, dx, dy, scale, true, true, can_back,
      can_forward, AtMs(ms));
}

TEST(HistoryMagicMouseTest, BeganAndEndedDeltasContributeToSwipeThreshold) {
  MagicMouseHistorySwipeTracker tracker;

  // Initial Magic Mouse travel on Began must not be discarded.
  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0), true, true,
      AtMs(100));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  EXPECT_DOUBLE_EQ(20.0, tracker.delta_x());

  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -20.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, 20.0, 0.0, 110);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 30.0, 0.0), true, true,
      AtMs(120));
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_TRUE(res.consume_event);
  EXPECT_FALSE(res.finished);

  // Final delta on Ended pushes cumulative travel from 50 to 62 >= 60 pt.
  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 12.0, 0.0), true, true,
      AtMs(135));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_TRUE(res.finished);
  EXPECT_TRUE(res.consume_event);
  EXPECT_TRUE(res.started_from_tracking);
}

TEST(HistoryMagicMouseTest,
     InitialVerticalWobbleOnScrollablePageDoesNotPoisonSwipe) {
  MagicMouseHistorySwipeTracker tracker;

  // Slightly arced 1-finger Magic Mouse start on a vertically scrollable page:
  // Blink consumes vertical delta_y while reporting full horizontal root
  // overscroll on delta_x.
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 6.0, -3.0),
                        true, true, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -6.0, 0.0);
  AckUpdate(tracker, /*consumed=*/true, 6.0, -3.0, 115);

  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 34.0, -2.0), true, true,
      AtMs(125));
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 28.0, 0.0), true, true,
      AtMs(136));
  EXPECT_EQ(MagicMouseSwipeAction::kUpdateTracking, res.action);
  EXPECT_TRUE(res.finished);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(150));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
}

TEST(HistoryMagicMouseTest,
     PureVerticalFirstTickFollowedByHorizontalUnconsumedRecovers) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 0.0, -2.0),
                        true, true, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  AckUpdate(tracker, /*consumed=*/true, 0.0, -2.0, 110);

  // Subsequent rail-locked horizontal updates are unconsumed at root edge.
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 35.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, -35.0, 0.0, 120);

  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, -65.0, 0.0), true, true,
      AtMs(130));
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kForward, res.direction);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(140));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kForward, res.direction);
}

TEST(HistoryMagicMouseTest, BriskFlickContinuesThroughMomentumAndSwallowsTail) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 14.0, 0.0),
                        true, true, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -14.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, 14.0, 0.0, 112);

  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 26.0, 0.0), true, true,
      AtMs(122));
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_FALSE(res.finished);

  // Finger lifts at 40 pt (< 60 pt threshold, >= 24 pt flick floor).
  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(135));
  EXPECT_EQ(MagicMouseSwipeAction::kWaitForMomentum, res.action);
  EXPECT_TRUE(res.consume_event);
  EXPECT_TRUE(tracker.is_awaiting_momentum());

  // Flick momentum begins with +14 pt (total 54 pt) -> still updating.
  res = tracker.OnScrollEvent(
      MomentumScroll(MagicMouseSwipePhase::kBegan, 14.0, 0.0), true, true,
      AtMs(146));
  EXPECT_EQ(MagicMouseSwipeAction::kUpdateTracking, res.action);
  EXPECT_TRUE(res.consume_event);
  EXPECT_FALSE(res.finished);

  // Next momentum event crosses 60 pt -> navigates immediately!
  res = tracker.OnScrollEvent(
      MomentumScroll(MagicMouseSwipePhase::kChanged, 12.0, 0.0), true, true,
      AtMs(157));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_TRUE(res.consume_event);
  EXPECT_TRUE(res.started_from_tracking);

  // Remaining momentum tail is swallowed without double-navigating.
  res = tracker.OnScrollEvent(
      MomentumScroll(MagicMouseSwipePhase::kChanged, 10.0, 0.0), true, true,
      AtMs(168));
  EXPECT_EQ(MagicMouseSwipeAction::kConsumeOnly, res.action);
  EXPECT_TRUE(res.consume_event);
}

TEST(HistoryMagicMouseTest, SlowPartialDragCancelsOnGraceTimeoutWithoutMomentum) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 15.0, 0.0),
                        true, true, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -15.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, 15.0, 0.0, 110);
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kChanged, 25.0, 0.0),
                        true, true, AtMs(125));
  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(140));
  EXPECT_EQ(MagicMouseSwipeAction::kWaitForMomentum, res.action);

  res = tracker.OnInactivityTimeout();
  EXPECT_EQ(MagicMouseSwipeAction::kCancel, res.action);
  EXPECT_FALSE(tracker.is_tracking());
}

TEST(HistoryMagicMouseTest, FastFlickPendingAtEndedNavigatesImmediately) {
  MagicMouseHistorySwipeTracker tracker;

  // ACK arrives right after the last Changed event, so state is still kPending
  // when Ended arrives with 70 pt accumulated.
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0),
                        true, true, AtMs(100));
  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 50.0, 0.0), true, true,
      AtMs(111));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);

  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -20.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, 20.0, 0.0, 120);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(122));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_FALSE(res.started_from_tracking);
}

TEST(HistoryMagicMouseTest, LateRendererAckAfterEndedResolvesBriskFlick) {
  MagicMouseHistorySwipeTracker tracker;

  // All direct events finish in 30 ms before Blink's async ACK returns.
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, -18.0, 0.0),
                        true, true, AtMs(100));
  tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, -28.0, 0.0), true, true,
      AtMs(111));
  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(125));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  EXPECT_TRUE(tracker.is_awaiting_late_ack());

  // Momentum contributes additional unconsumed travel while ACK is in flight.
  res = tracker.OnScrollEvent(
      MomentumScroll(MagicMouseSwipePhase::kBegan, -20.0, 0.0), true, true,
      AtMs(136));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);

  // Blink confirms unconsumed horizontal root overscroll 25 ms after Ended.
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 18.0, 0.0);
  res = AckUpdate(tracker, /*consumed=*/false, -18.0, 0.0, 150);
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kForward, res.direction);
  EXPECT_FALSE(res.started_from_tracking);
  EXPECT_TRUE(tracker.is_completed());
}

TEST(HistoryMagicMouseTest,
     LateAckGuardsConsumedScrollerCssOverscrollAndTimeout) {
  // 1) Horizontally scrollable table/carousel consumes scroll -> never fires.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 30.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 45.0, 0.0), true, true,
        AtMs(111));
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0),
                          true, true, AtMs(125));
    EXPECT_TRUE(tracker.is_awaiting_late_ack());

    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    auto res = AckUpdate(tracker, /*consumed=*/true, 30.0, 0.0, 140);
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
    EXPECT_FALSE(tracker.is_awaiting_late_ack());
  }

  // 2) CSS overscroll-behavior-x: none/contain -> never fires.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 30.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 45.0, 0.0), true, true,
        AtMs(111));
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0),
                          true, true, AtMs(125));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/false, -30.0, 0.0);
    auto res = AckUpdate(tracker, /*consumed=*/false, 30.0, 0.0, 140);
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  }

  // 3) Stale late ACK past 350 ms TTL expires cleanly.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 30.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 45.0, 0.0), true, true,
        AtMs(111));
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0),
                          true, true, AtMs(125));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -30.0, 0.0);
    auto res = AckUpdate(tracker, /*consumed=*/false, 30.0, 0.0, 500);
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
    EXPECT_FALSE(tracker.is_awaiting_late_ack());
  }
}

TEST(HistoryMagicMouseTest,
     GuardsModifiersVerticalScrollMomentumStartAndDiscreteSwipe) {
  // 1) Pure momentum without direct travel never starts swiping.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 0.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 0.0, 0.0);
    AckUpdate(tracker, /*consumed=*/false, 0.0, 0.0, 110);
    auto res = tracker.OnScrollEvent(
        MomentumScroll(MagicMouseSwipePhase::kChanged, 90.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  }

  // 2) Shift+Scroll horizontal pan never hijacks into Back/Forward even if
  //    Shift is released mid-gesture.
  {
    MagicMouseHistorySwipeTracker tracker;
    MagicMouseScrollInput began =
        DirectScroll(MagicMouseSwipePhase::kBegan, 25.0, 0.0);
    began.has_disallowed_modifiers = true;
    tracker.OnScrollEvent(began, true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -25.0, 0.0);
    AckUpdate(tracker, /*consumed=*/false, 25.0, 0.0, 110);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 60.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  }

  // 3) Pure vertical overscroll cannot confirm horizontal swipe.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 0.0, 10.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 0.0, -10.0);
    AckUpdate(tracker, /*consumed=*/false, 0.0, 10.0, 110);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 70.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  }

  // 4) Discrete 2-finger Magic Mouse / 3-finger Trackpad swipeWithEvent:.
  EXPECT_EQ(MagicMouseSwipeDirection::kBack,
            MagicMouseHistorySwipeTracker::ResolveDiscreteSwipeDirection(1.0,
                                                                         0.0));
  EXPECT_EQ(MagicMouseSwipeDirection::kForward,
            MagicMouseHistorySwipeTracker::ResolveDiscreteSwipeDirection(-1.0,
                                                                         0.0));
  EXPECT_EQ(MagicMouseSwipeDirection::kNone,
            MagicMouseHistorySwipeTracker::ResolveDiscreteSwipeDirection(0.0,
                                                                         1.0));
  EXPECT_EQ(MagicMouseSwipeDirection::kNone,
            MagicMouseHistorySwipeTracker::ResolveDiscreteSwipeDirection(1.0,
                                                                         1.0));
}

TEST(HistoryMagicMouseTest, ReversingDirectionCancelsWithoutFlippingNavigation) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 15.0, 0.0),
                        true, true, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -15.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, 15.0, 0.0, 110);

  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, 30.0, 0.0), true, true,
      AtMs(120));
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);

  // User changes their mind and drags back past zero before lifting finger.
  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, -50.0, 0.0), true, true,
      AtMs(135));
  EXPECT_EQ(MagicMouseSwipeAction::kUpdateTracking, res.action);
  EXPECT_DOUBLE_EQ(0.0, res.progress);
  EXPECT_FALSE(res.finished);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
      AtMs(150));
  EXPECT_EQ(MagicMouseSwipeAction::kCancel, res.action);
  EXPECT_FALSE(tracker.is_completed());
}

TEST(HistoryMagicMouseTest, LateAckMidMomentumStartsTrackingAndFinishes) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 15.0, 0.0),
                        true, true, AtMs(100));
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kChanged, 20.0, 0.0),
                        true, true, AtMs(111));
  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0),
                        true, true, AtMs(125));
  EXPECT_TRUE(tracker.is_awaiting_late_ack());

  // Momentum starts (+10 pt -> 45 pt total < 60 pt), then ACK arrives.
  tracker.OnScrollEvent(MomentumScroll(MagicMouseSwipePhase::kBegan, 10.0, 0.0),
                        true, true, AtMs(136));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -15.0, 0.0);
  auto res = AckUpdate(tracker, /*consumed=*/false, 15.0, 0.0, 142);
  EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_TRUE(tracker.is_awaiting_momentum());

  // Next momentum event crosses 60 pt -> navigates immediately!
  res = tracker.OnScrollEvent(
      MomentumScroll(MagicMouseSwipePhase::kChanged, 18.0, 0.0), true, true,
      AtMs(152));
  EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
  EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  EXPECT_TRUE(res.started_from_tracking);
}

TEST(HistoryMagicMouseTest, CannotNavigateInDirectionLeavesGestureUnconsumed) {
  MagicMouseHistorySwipeTracker tracker;

  tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, -20.0, 0.0),
                        /*can_navigate_back=*/true,
                        /*can_navigate_forward=*/false, AtMs(100));
  tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
  tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 20.0, 0.0);
  AckUpdate(tracker, /*consumed=*/false, -20.0, 0.0, 110, /*scale=*/1.0,
            /*can_back=*/true, /*can_forward=*/false);

  auto res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kChanged, -50.0, 0.0),
      /*can_navigate_back=*/true, /*can_navigate_forward=*/false, AtMs(120));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  EXPECT_FALSE(res.consume_event);

  res = tracker.OnScrollEvent(
      DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0),
      /*can_navigate_back=*/true, /*can_navigate_forward=*/false, AtMs(130));
  EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  EXPECT_FALSE(tracker.is_completed());
}

TEST(HistoryMagicMouseTest, Retina2xGuardsPartialHorizontalScrollAndAllowsArc) {
  // 1) Pure horizontal scroll on 2x Retina where table scrolls 8 pt (16 px)
  //    out of 20 pt (40 px) and overscrolls -24 px: must NEVER navigate.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -24.0, 0.0);
    AckUpdate(tracker, /*consumed=*/true, 20.0, 0.0, 110, /*scale=*/2.0);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 60.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
    EXPECT_TRUE(tracker.is_horizontal_consumed());
  }

  // 2) Slightly diagonal scroll on 2x Retina where table still consumes 8 pt
  //    (16 px) horizontally and overscrolls only -24 px of 40 px: must block.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 2.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -24.0, 0.0);
    AckUpdate(tracker, /*consumed=*/true, 20.0, 2.0, 110, /*scale=*/2.0);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 60.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
    EXPECT_TRUE(tracker.is_horizontal_consumed());
  }

  // 3) Arced 1-finger swipe on 2x Retina vertically-scrollable page: Blink
  //    consumes dy=4 px and overscrolls full dx=-24 px for 12 pt -> navigates!
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kBegan, 12.0, -2.0), true, true,
        AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -24.0, 0.0);
    AckUpdate(tracker, /*consumed=*/true, 12.0, -2.0, 110, /*scale=*/2.0);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 55.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
    res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kEnded, 0.0, 0.0), true, true,
        AtMs(130));
    EXPECT_EQ(MagicMouseSwipeAction::kNavigateAndComplete, res.action);
    EXPECT_EQ(MagicMouseSwipeDirection::kBack, res.direction);
  }
}

TEST(HistoryMagicMouseTest,
     StalePreGsbAckOppositeSignAndTrackingTimeoutAreGuarded) {
  // 1) Stale overscroll + unconsumed ACK from a previous gesture arriving
  //    after Began and before OnGestureScrollBegin must not hijack a new table
  //    scroll.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 20.0, 0.0);
    AckUpdate(tracker, /*consumed=*/false, -20.0, 0.0, 105);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 50.0, 0.0), true, true,
        AtMs(115));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
    EXPECT_FALSE(tracker.has_renderer_confirmation());
  }

  // 2) Opposite-direction overscroll cannot confirm reversed swipe direction.
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, 20.0, 0.0);
    AckUpdate(tracker, /*consumed=*/false, -20.0, 0.0, 110);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 50.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kPassThrough, res.action);
  }

  // 3) Inactivity watchdog cancels an active kTracking gesture if Ended never
  //    arrives (e.g. tab/app switch while finger is down).
  {
    MagicMouseHistorySwipeTracker tracker;
    tracker.OnScrollEvent(DirectScroll(MagicMouseSwipePhase::kBegan, 20.0, 0.0),
                          true, true, AtMs(100));
    tracker.OnGestureScrollBegin(/*synthetic=*/false, /*is_momentum=*/false);
    tracker.OnOverscrolled(/*propagates_x_scroll=*/true, -20.0, 0.0);
    AckUpdate(tracker, /*consumed=*/false, 20.0, 0.0, 110);
    auto res = tracker.OnScrollEvent(
        DirectScroll(MagicMouseSwipePhase::kChanged, 20.0, 0.0), true, true,
        AtMs(120));
    EXPECT_EQ(MagicMouseSwipeAction::kStartTracking, res.action);
    EXPECT_TRUE(tracker.is_tracking());

    res = tracker.OnInactivityTimeout();
    EXPECT_EQ(MagicMouseSwipeAction::kCancel, res.action);
    EXPECT_FALSE(tracker.is_tracking());
  }
}

}  // namespace
}  // namespace ahoi
