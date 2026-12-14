// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media/auto_pip_window_cover.h"

#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::window_cover {
namespace {

constexpr int kOwnPid = 100;
constexpr int kTextEditPid = 200;
constexpr int kOverlayPid = 300;

// The browser window of the failed #102 run on the approved build host and the TextEdit
// window over it: 22 pt margin left and top, so AppKit kept the browser
// window visible.
constexpr Rect kBrowser{22, 61, 1200, 1159};
constexpr Rect kTextEditOver{0, 39, 1282, 1204};

WindowInfo Window(int pid, Rect bounds, int layer = 0, double alpha = 1.0) {
  WindowInfo info;
  info.owner_pid = pid;
  info.layer = layer;
  info.alpha = alpha;
  info.bounds = bounds;
  return info;
}

TEST(AutoPipWindowCoverTest, ContainsNeedsTheWholeRectangle) {
  EXPECT_TRUE(Contains(kTextEditOver, kBrowser));
  EXPECT_TRUE(Contains(kBrowser, kBrowser));
  EXPECT_FALSE(Contains(kBrowser, kTextEditOver));
  // One point short on the right (1221 < 1222) or at the bottom
  // (1219 < 1220) is a visible strip; equal edges are contained.
  EXPECT_FALSE(Contains(Rect{0, 39, 1221, 1204}, kBrowser));
  EXPECT_FALSE(Contains(Rect{0, 39, 1282, 1180}, kBrowser));
  EXPECT_TRUE(Contains(Rect{0, 39, 1282, 1181}, kBrowser));
  EXPECT_FALSE(Contains(kTextEditOver, Rect{22, 61, 0, 1159}));
}

// #102: the frontmost app's window over the whole browser window covers it.
TEST(AutoPipWindowCoverTest, FrontmostAppWindowOverEverythingCovers) {
  EXPECT_TRUE(IsCoveredByFrontmostApp({Window(kTextEditPid, kTextEditOver)},
                                      kBrowser, kOwnPid, kTextEditPid));
}

// #64 K4b step 2: a window over only part of the browser window opens nothing.
TEST(AutoPipWindowCoverTest, PartialCoverDoesNotCount) {
  EXPECT_FALSE(IsCoveredByFrontmostApp(
      {Window(kTextEditPid, Rect{234, 102, 673, 439})}, kBrowser, kOwnPid,
      kTextEditPid));
}

// Two windows that together span the browser window may still leave a gap
// at their corners, so only a single covering window counts.
TEST(AutoPipWindowCoverTest, TwoWindowsSideBySideDoNotCount) {
  EXPECT_FALSE(IsCoveredByFrontmostApp(
      {Window(kTextEditPid, Rect{0, 39, 640, 1204}),
       Window(kTextEditPid, Rect{640, 39, 642, 1204})},
      kBrowser, kOwnPid, kTextEditPid));
}

// A covering window of an app in the background is not what the user
// switched to (for example a transparent overlay app); nothing counts.
TEST(AutoPipWindowCoverTest, OnlyTheFrontmostAppCounts) {
  EXPECT_FALSE(IsCoveredByFrontmostApp({Window(kOverlayPid, kTextEditOver)},
                                       kBrowser, kOwnPid, kTextEditPid));
}

// While Ahoi itself is frontmost, Chromium's own manual check decides.
TEST(AutoPipWindowCoverTest, OwnAppNeverCounts) {
  EXPECT_FALSE(IsCoveredByFrontmostApp({Window(kOwnPid, kTextEditOver)},
                                       kBrowser, kOwnPid, kOwnPid));
  EXPECT_FALSE(IsCoveredByFrontmostApp({Window(kTextEditPid, kTextEditOver)},
                                       kBrowser, kOwnPid, /*frontmost=*/0));
}

// Panels, menus and system layers above the normal level, and faded or
// translucent windows, do not hide the page.
TEST(AutoPipWindowCoverTest, OnlyOpaqueNormalWindowsCount) {
  EXPECT_FALSE(IsCoveredByFrontmostApp(
      {Window(kTextEditPid, kTextEditOver, /*layer=*/3)}, kBrowser, kOwnPid,
      kTextEditPid));
  EXPECT_FALSE(IsCoveredByFrontmostApp(
      {Window(kTextEditPid, kTextEditOver, /*layer=*/0, /*alpha=*/0.0)},
      kBrowser, kOwnPid, kTextEditPid));
  EXPECT_FALSE(IsCoveredByFrontmostApp(
      {Window(kTextEditPid, kTextEditOver, /*layer=*/0, /*alpha=*/0.95)},
      kBrowser, kOwnPid, kTextEditPid));
}

// The covering window may come after unrelated ones in the list.
TEST(AutoPipWindowCoverTest, FindsTheCoveringWindowAnywhereAbove) {
  EXPECT_TRUE(IsCoveredByFrontmostApp(
      {Window(kOverlayPid, Rect{0, 0, 2056, 38}, /*layer=*/25),
       Window(kTextEditPid, Rect{100, 100, 300, 200}),
       Window(kTextEditPid, kTextEditOver)},
      kBrowser, kOwnPid, kTextEditPid));
}

TEST(AutoPipWindowCoverTest, NoWindowsAboveNoCover) {
  EXPECT_FALSE(IsCoveredByFrontmostApp({}, kBrowser, kOwnPid, kTextEditPid));
}

}  // namespace
}  // namespace ahoi::window_cover
