// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_merge_plan.h"

#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::window_merge {
namespace {

MergeWindow Normal(int id) {
  return {.id = id, .is_normal = true, .same_profile = true};
}

TEST(WindowMergePlanTest, MergesOtherNormalWindowsOfTheSameProfileInOrder) {
  const std::vector<MergeWindow> windows = {Normal(3), Normal(1), Normal(2)};
  EXPECT_EQ((std::vector<int>{3, 2}), WindowsToMerge(1, windows));
}

// Issue #81 criterion 4: separated Workspaces and incognito windows have
// their own Profile and never take part.
TEST(WindowMergePlanTest, NeverMergesAnotherProfile) {
  MergeWindow incognito = Normal(2);
  incognito.same_profile = false;
  MergeWindow separated = Normal(3);
  separated.same_profile = false;
  EXPECT_TRUE(WindowsToMerge(1, {Normal(1), incognito, separated}).empty());
}

TEST(WindowMergePlanTest, SkipsPopupsClosingAndHandedOverWindows) {
  MergeWindow popup = Normal(2);
  popup.is_normal = false;
  MergeWindow closing = Normal(3);
  closing.is_closing = true;
  MergeWindow hidden = Normal(4);
  hidden.is_hidden = true;
  EXPECT_EQ((std::vector<int>{5}),
            WindowsToMerge(1, {Normal(1), popup, closing, hidden, Normal(5)}));
}

TEST(WindowMergePlanTest, NothingWithoutAnOpenNormalTarget) {
  EXPECT_TRUE(WindowsToMerge(9, {Normal(1), Normal(2)}).empty());
  MergeWindow popup_target = Normal(1);
  popup_target.is_normal = false;
  EXPECT_TRUE(WindowsToMerge(1, {popup_target, Normal(2)}).empty());
  MergeWindow closing_target = Normal(1);
  closing_target.is_closing = true;
  EXPECT_TRUE(WindowsToMerge(1, {closing_target, Normal(2)}).empty());
  EXPECT_TRUE(WindowsToMerge(1, {Normal(1)}).empty());
}

}  // namespace
}  // namespace ahoi::window_merge
