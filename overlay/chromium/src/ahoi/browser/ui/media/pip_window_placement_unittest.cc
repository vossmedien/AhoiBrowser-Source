// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_placement.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::pip {
namespace {

const gfx::Rect kWorkArea(0, 25, 1440, 875);

base::TimeTicks At(int milliseconds) {
  return base::TimeTicks() + base::Milliseconds(1000 + milliseconds);
}

TEST(PipWindowPlacementTest, BrowserMovesNeverSnap) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(500, 300, 320, 180), At(0),
                          /*pointer_down=*/false);
  EXPECT_FALSE(placement.has_pending_drag());
  EXPECT_EQ(std::nullopt,
            placement.OnMovesSettled(gfx::Rect(500, 300, 320, 180), kWorkArea,
                                     kWorkArea, At(100)));
}

// #82 AK1.
TEST(PipWindowPlacementTest, ReleasedDragSnapsIntoNearestCorner) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(400, 500, 320, 180), At(0), true);
  placement.OnWindowMoved(gfx::Rect(402, 500, 320, 180), At(16), true);
  EXPECT_TRUE(placement.has_pending_drag());
  // Released after a pause: no fling.
  EXPECT_EQ(gfx::Rect(16, 704, 320, 180),
            placement.OnMovesSettled(gfx::Rect(402, 500, 320, 180), kWorkArea,
                                     kWorkArea, At(600)));
  EXPECT_FALSE(placement.has_pending_drag());
  EXPECT_FALSE(placement.is_parked());
}

TEST(PipWindowPlacementTest, ThrownWindowLandsWhereItWasThrown) {
  PipWindowPlacement placement;
  // 40 px per 16 ms = 2500 px/s to the right, released while moving.
  placement.OnWindowMoved(gfx::Rect(360, 500, 320, 180), At(0), true);
  placement.OnWindowMoved(gfx::Rect(400, 500, 320, 180), At(16), true);
  EXPECT_EQ(gfx::Rect(1104, 704, 320, 180),
            placement.OnMovesSettled(gfx::Rect(400, 500, 320, 180), kWorkArea,
                                     kWorkArea, At(116)));
}

TEST(PipWindowPlacementTest, AlreadyInCornerNeedsNoMove) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(1104, 704, 320, 180), At(0), true);
  EXPECT_EQ(std::nullopt,
            placement.OnMovesSettled(gfx::Rect(1104, 704, 320, 180), kWorkArea,
                                     kWorkArea, At(500)));
}

// #82 AK2: park at the edge, click to bring back.
TEST(PipWindowPlacementTest, DropOverEdgeParksAndClickReturns) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(1300, 300, 320, 180), At(0), true);
  const std::optional<gfx::Rect> parked =
      placement.OnMovesSettled(gfx::Rect(1300, 300, 320, 180), kWorkArea,
                               kWorkArea, At(500));
  ASSERT_TRUE(parked.has_value());
  EXPECT_EQ(gfx::Rect(1412, 300, 320, 180), *parked);
  EXPECT_TRUE(placement.is_parked());
  EXPECT_EQ(ScreenEdge::kRight, placement.parked_edge());

  // The parking animation moves the window; that is not a user drag.
  placement.OnWindowMoved(*parked, At(600), false);
  EXPECT_EQ(std::nullopt,
            placement.OnMovesSettled(*parked, kWorkArea, kWorkArea, At(700)));
  EXPECT_TRUE(placement.is_parked());

  EXPECT_EQ(gfx::Rect(1104, 41, 320, 180),
            placement.Unpark(*parked, kWorkArea));
  EXPECT_FALSE(placement.is_parked());
}

TEST(PipWindowPlacementTest, KeepParkedFollowsSizeChanges) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(-200, 300, 320, 180), At(0), true);
  ASSERT_TRUE(placement
                  .OnMovesSettled(gfx::Rect(-200, 300, 320, 180), kWorkArea,
                                  kWorkArea, At(500))
                  .has_value());
  ASSERT_EQ(ScreenEdge::kLeft, placement.parked_edge());
  // The browser fits the window to a new video size.
  EXPECT_EQ(gfx::Rect(28 - 400, 300, 400, 225),
            placement.KeepParked(gfx::Rect(16, 300, 400, 225), kWorkArea));

  PipWindowPlacement free_window;
  EXPECT_EQ(gfx::Rect(16, 300, 400, 225),
            free_window.KeepParked(gfx::Rect(16, 300, 400, 225), kWorkArea));
}

TEST(PipWindowPlacementTest, DraggingAParkedWindowUnparksIt) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(1300, 300, 320, 180), At(0), true);
  ASSERT_TRUE(placement
                  .OnMovesSettled(gfx::Rect(1300, 300, 320, 180), kWorkArea,
                                  kWorkArea, At(500))
                  .has_value());
  ASSERT_TRUE(placement.is_parked());
  placement.OnWindowMoved(gfx::Rect(900, 300, 320, 180), At(800), true);
  EXPECT_FALSE(placement.is_parked());
}

// macOS moves a background-dragged window in the window server and reports
// the move only at the end; pointer samples carry the drag instead.
TEST(PipWindowPlacementTest, PointerSamplesAloneSnapAndFling) {
  PipWindowPlacement placement;
  placement.OnUserDragSample(gfx::Point(520, 590), At(0));
  placement.OnUserDragSample(gfx::Point(560, 590), At(16));
  EXPECT_TRUE(placement.has_pending_drag());
  // The window server reports the final frame after the release.
  placement.OnWindowMoved(gfx::Rect(400, 500, 320, 180), At(110), false);
  EXPECT_EQ(gfx::Rect(1104, 704, 320, 180),
            placement.OnMovesSettled(gfx::Rect(400, 500, 320, 180), kWorkArea,
                                     kWorkArea, At(130)));
}

TEST(PipWindowPlacementTest, ClickWithoutMovementIsNoDrag) {
  PipWindowPlacement placement;
  // AppKit announces a move on mouse down; a click jitters by a pixel.
  placement.OnUserDragSample(gfx::Point(520, 590), At(0));
  placement.OnUserDragSample(gfx::Point(521, 591), At(16));
  EXPECT_FALSE(placement.has_pending_drag());
  EXPECT_EQ(std::nullopt,
            placement.OnMovesSettled(gfx::Rect(400, 500, 320, 180), kWorkArea,
                                     kWorkArea, At(130)));
  // After the release the next press starts a new slop square.
  placement.CancelPendingDrag();
  placement.OnUserDragSample(gfx::Point(700, 590), At(500));
  placement.OnUserDragSample(gfx::Point(701, 590), At(516));
  EXPECT_FALSE(placement.has_pending_drag());
  placement.OnUserDragSample(gfx::Point(704, 590), At(532));
  EXPECT_TRUE(placement.has_pending_drag());
}

TEST(PipWindowPlacementTest, PointerVelocityWinsOverWindowSamples) {
  PipWindowPlacement placement;
  // Window samples suggest a throw to the right, pointer samples a slow
  // drag; mixing them would invent a jump between two different points.
  placement.OnWindowMoved(gfx::Rect(360, 500, 320, 180), At(0), true);
  placement.OnUserDragSample(gfx::Point(500, 590), At(8));
  placement.OnWindowMoved(gfx::Rect(400, 500, 320, 180), At(16), true);
  placement.OnUserDragSample(gfx::Point(501, 590), At(24));
  EXPECT_EQ(gfx::Rect(16, 704, 320, 180),
            placement.OnMovesSettled(gfx::Rect(400, 500, 320, 180), kWorkArea,
                                     kWorkArea, At(124)));
}

TEST(PipWindowPlacementTest, CancelKeepsTheParkedState) {
  // Chromium's forced tucking takes over: the drag is dropped, the parked
  // state stays so the handle still works after untucking.
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(1300, 300, 320, 180), At(0), true);
  ASSERT_TRUE(placement
                  .OnMovesSettled(gfx::Rect(1300, 300, 320, 180), kWorkArea,
                                  kWorkArea, At(500))
                  .has_value());
  ASSERT_TRUE(placement.is_parked());
  placement.CancelPendingDrag();
  EXPECT_FALSE(placement.has_pending_drag());
  EXPECT_TRUE(placement.is_parked());
}

// #82 AK3: tiny pinch steps add up instead of being rounded away.
TEST(PipWindowPlacementTest, SlowPinchAccumulates) {
  PipWindowPlacement placement;
  const gfx::Rect start(16, 41, 320, 180);
  placement.BeginPinch(start);
  gfx::Rect bounds = start;
  for (int i = 0; i < 100; ++i) {
    bounds = placement.UpdatePinch(bounds, 0.001f, kWorkArea, 16.0f / 9.0f,
                                   gfx::Size(260, 146), gfx::Size(1200, 675));
  }
  EXPECT_GT(bounds.width(), 345);
  EXPECT_NEAR(16.0f / 9.0f, static_cast<float>(bounds.width()) /
                                static_cast<float>(bounds.height()),
              0.01f);
  EXPECT_EQ(start.origin(), bounds.origin());
  placement.EndPinch();
}

TEST(PipWindowPlacementTest, PinchBackFromTheLimitIsImmediate) {
  PipWindowPlacement placement;
  const gfx::Rect start(16, 41, 320, 180);
  placement.BeginPinch(start);
  const gfx::Rect largest =
      placement.UpdatePinch(start, 9.0f, kWorkArea, 16.0f / 9.0f,
                            gfx::Size(260, 146), gfx::Size(800, 450));
  EXPECT_EQ(800, largest.width());
  const gfx::Rect smaller =
      placement.UpdatePinch(largest, -0.5f, kWorkArea, 16.0f / 9.0f,
                            gfx::Size(260, 146), gfx::Size(800, 450));
  EXPECT_EQ(400, smaller.width());
}

TEST(PipWindowPlacementTest, ResetForgetsEverything) {
  PipWindowPlacement placement;
  placement.OnWindowMoved(gfx::Rect(1300, 300, 320, 180), At(0), true);
  ASSERT_TRUE(placement
                  .OnMovesSettled(gfx::Rect(1300, 300, 320, 180), kWorkArea,
                                  kWorkArea, At(500))
                  .has_value());
  placement.OnWindowMoved(gfx::Rect(1300, 300, 320, 180), At(600), true);
  placement.Reset();
  EXPECT_FALSE(placement.is_parked());
  EXPECT_FALSE(placement.has_pending_drag());
}

}  // namespace
}  // namespace ahoi::pip
