// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/media/pip_window_geometry.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::pip {
namespace {

// A 1440x900 display with a 25 px menu bar.
const gfx::Rect kWorkArea(0, 25, 1440, 875);

// #82 AK1: released anywhere, the window lands in the nearest corner.
TEST(PipWindowGeometryTest, SnapsIntoNearestCorner) {
  const gfx::Size size(320, 180);
  // Center in the top left quadrant.
  EXPECT_EQ(gfx::Rect(16, 41, 320, 180),
            SnapToNearestCorner(gfx::Rect(gfx::Point(200, 120), size),
                                kWorkArea, gfx::Vector2dF()));
  // Top right.
  EXPECT_EQ(gfx::Rect(1104, 41, 320, 180),
            SnapToNearestCorner(gfx::Rect(gfx::Point(900, 90), size),
                                kWorkArea, gfx::Vector2dF()));
  // Bottom left.
  EXPECT_EQ(gfx::Rect(16, 704, 320, 180),
            SnapToNearestCorner(gfx::Rect(gfx::Point(100, 600), size),
                                kWorkArea, gfx::Vector2dF()));
  // Bottom right.
  EXPECT_EQ(gfx::Rect(1104, 704, 320, 180),
            SnapToNearestCorner(gfx::Rect(gfx::Point(1000, 650), size),
                                kWorkArea, gfx::Vector2dF()));
}

TEST(PipWindowGeometryTest, SnappingIsStable) {
  const gfx::Rect snapped(1104, 704, 320, 180);
  EXPECT_EQ(snapped,
            SnapToNearestCorner(snapped, kWorkArea, gfx::Vector2dF()));
}

// "In eine Ecke werfen": a fast throw carries the window past the middle.
TEST(PipWindowGeometryTest, FlingPicksTheCornerItIsThrownTo) {
  // Center at x=560, left of the middle (720), thrown right at 2000 px/s:
  // 560 + 2000 * 0.18 = 920, so the right corner wins.
  const gfx::Rect window(400, 600, 320, 180);
  EXPECT_EQ(gfx::Rect(16, 704, 320, 180),
            SnapToNearestCorner(window, kWorkArea, gfx::Vector2dF()));
  EXPECT_EQ(gfx::Rect(1104, 704, 320, 180),
            SnapToNearestCorner(window, kWorkArea, gfx::Vector2dF(2000, 0)));
  // Thrown up.
  EXPECT_EQ(gfx::Rect(16, 41, 320, 180),
            SnapToNearestCorner(window, kWorkArea, gfx::Vector2dF(0, -2000)));
}

TEST(PipWindowGeometryTest, SnapRespectsWorkAreaOrigin) {
  // A second display to the right with its own work area.
  const gfx::Rect second(1440, 0, 1920, 1080);
  EXPECT_EQ(gfx::Rect(1456, 16, 320, 180),
            SnapToNearestCorner(gfx::Rect(1500, 100, 320, 180), second,
                                gfx::Vector2dF()));
}

// #82 AK2: dropped far enough over the outer edge, the window parks.
TEST(PipWindowGeometryTest, EdgeForDrop) {
  const gfx::Size size(320, 180);
  // 40 % of 320 = 128 px must hang over.
  EXPECT_EQ(ScreenEdge::kNone,
            EdgeForDrop(gfx::Rect(gfx::Point(-127, 300), size), kWorkArea));
  EXPECT_EQ(ScreenEdge::kLeft,
            EdgeForDrop(gfx::Rect(gfx::Point(-128, 300), size), kWorkArea));
  EXPECT_EQ(ScreenEdge::kNone,
            EdgeForDrop(gfx::Rect(gfx::Point(1247, 300), size), kWorkArea));
  EXPECT_EQ(ScreenEdge::kRight,
            EdgeForDrop(gfx::Rect(gfx::Point(1248, 300), size), kWorkArea));
}

TEST(PipWindowGeometryTest, NeighborDisplayIsNotAnEdge) {
  // The window straddles into a display on the right: the reachable screen
  // area is the union, so it does not park.
  const gfx::Rect screen_area(0, 25, 1440 + 1920, 875);
  EXPECT_EQ(ScreenEdge::kNone,
            EdgeForDrop(gfx::Rect(1300, 300, 320, 180), screen_area));
}

TEST(PipWindowGeometryTest, ParkedBoundsLeaveANarrowHandle) {
  const gfx::Rect left = ParkedBounds(gfx::Rect(-150, 300, 320, 180),
                                      kWorkArea, ScreenEdge::kLeft);
  EXPECT_EQ(gfx::Rect(28 - 320, 300, 320, 180), left);
  EXPECT_EQ(kEdgeHandleWidth, left.right() - kWorkArea.x());

  const gfx::Rect right = ParkedBounds(gfx::Rect(1300, 300, 320, 180),
                                       kWorkArea, ScreenEdge::kRight);
  EXPECT_EQ(gfx::Rect(1440 - 28, 300, 320, 180), right);
  EXPECT_EQ(kEdgeHandleWidth, kWorkArea.right() - right.x());
}

TEST(PipWindowGeometryTest, ParkedBoundsStayVerticallyOnScreen) {
  EXPECT_EQ(gfx::Rect(1412, 25, 320, 180),
            ParkedBounds(gfx::Rect(1300, -40, 320, 180), kWorkArea,
                         ScreenEdge::kRight));
  EXPECT_EQ(gfx::Rect(1412, 720, 320, 180),
            ParkedBounds(gfx::Rect(1300, 850, 320, 180), kWorkArea,
                         ScreenEdge::kRight));
}

TEST(PipWindowGeometryTest, ParkedWindowIsStillDroppedOverItsEdge) {
  const gfx::Rect parked = ParkedBounds(gfx::Rect(1300, 300, 320, 180),
                                        kWorkArea, ScreenEdge::kRight);
  EXPECT_EQ(ScreenEdge::kRight, EdgeForDrop(parked, kWorkArea));
  EXPECT_EQ(parked, ParkedBounds(parked, kWorkArea, ScreenEdge::kRight));
}

// #82 AK2: a click on the handle brings the window back into a corner on the
// same side.
TEST(PipWindowGeometryTest, UnparkReturnsToCornerOnThatSide) {
  EXPECT_EQ(gfx::Rect(1104, 41, 320, 180),
            UnparkedBounds(gfx::Rect(1412, 100, 320, 180), kWorkArea,
                           ScreenEdge::kRight));
  EXPECT_EQ(gfx::Rect(16, 704, 320, 180),
            UnparkedBounds(gfx::Rect(-292, 600, 320, 180), kWorkArea,
                           ScreenEdge::kLeft));
}

// #82 AK3: the pinch keeps the aspect ratio.
TEST(PipWindowGeometryTest, ScaleKeepsAspectRatio) {
  const gfx::Rect window(1104, 704, 320, 180);
  const gfx::Rect scaled =
      ScaleKeepingCorner(window, kWorkArea, 1.5f, 16.0f / 9.0f,
                         gfx::Size(260, 146), gfx::Size(1200, 675));
  EXPECT_EQ(480, scaled.width());
  EXPECT_EQ(270, scaled.height());
}

TEST(PipWindowGeometryTest, ScaleKeepsTheSnappedCorner) {
  // Bottom right corner stays fixed while growing.
  const gfx::Rect window(1104, 704, 320, 180);
  const gfx::Rect scaled =
      ScaleKeepingCorner(window, kWorkArea, 1.5f, 16.0f / 9.0f,
                         gfx::Size(260, 146), gfx::Size(1200, 675));
  EXPECT_EQ(window.right(), scaled.right());
  EXPECT_EQ(window.bottom(), scaled.bottom());

  // Top left corner stays fixed while shrinking.
  const gfx::Rect top_left(16, 41, 480, 270);
  const gfx::Rect smaller =
      ScaleKeepingCorner(top_left, kWorkArea, 0.8f, 16.0f / 9.0f,
                         gfx::Size(260, 146), gfx::Size(1200, 675));
  EXPECT_EQ(top_left.origin(), smaller.origin());
  EXPECT_EQ(gfx::Size(384, 216), smaller.size());
}

TEST(PipWindowGeometryTest, ScaleClampsToLimits) {
  const gfx::Rect window(16, 41, 320, 180);
  const gfx::Size min_size(260, 146);
  const gfx::Size max_size(800, 450);
  EXPECT_EQ(gfx::Size(800, 450),
            ScaleKeepingCorner(window, kWorkArea, 10.0f, 16.0f / 9.0f,
                               min_size, max_size)
                .size());
  const gfx::Rect smallest = ScaleKeepingCorner(
      window, kWorkArea, 0.1f, 16.0f / 9.0f, min_size, max_size);
  EXPECT_GE(smallest.width(), min_size.width());
  EXPECT_GE(smallest.height(), min_size.height());
  EXPECT_NEAR(16.0f / 9.0f,
              static_cast<float>(smallest.width()) / smallest.height(), 0.01f);
}

TEST(PipWindowGeometryTest, ScaleStaysInsideWorkArea) {
  const gfx::Rect window(1104, 704, 320, 180);
  const gfx::Rect scaled = ScaleKeepingCorner(
      window, kWorkArea, 20.0f, 16.0f / 9.0f, gfx::Size(260, 146),
      gfx::Size(4000, 2250));
  EXPECT_TRUE(kWorkArea.Contains(scaled));
}

TEST(PipWindowGeometryTest, ScaleIgnoresInvalidInput) {
  const gfx::Rect window(16, 41, 320, 180);
  EXPECT_EQ(window, ScaleKeepingCorner(window, kWorkArea, 0.0f, 16.0f / 9.0f,
                                       gfx::Size(), gfx::Size()));
  EXPECT_EQ(window, ScaleKeepingCorner(window, kWorkArea, -1.0f, 0.0f,
                                       gfx::Size(), gfx::Size()));
}

}  // namespace
}  // namespace ahoi::pip
