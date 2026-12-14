// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/tab_mru.h"

#include <set>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

TEST(TabMruTest, ReturnsPreviousTabAndTogglesBack) {
  TabMru mru;
  mru.RecordActivation(1);
  mru.RecordActivation(2);
  mru.RecordActivation(3);
  const auto any = [](int32_t) { return true; };
  EXPECT_EQ(2, mru.LastUsedBefore(3, any));
  mru.RecordActivation(2);
  EXPECT_EQ(3, mru.LastUsedBefore(2, any));
}

TEST(TabMruTest, SkipsIneligibleAndRemovedTabs) {
  TabMru mru;
  for (int32_t id : {1, 2, 3, 4}) {
    mru.RecordActivation(id);
  }
  // 3 belongs to another Workspace; 2 was closed.
  mru.Remove(2);
  const std::set<int32_t> same_workspace = {1, 2, 4};
  EXPECT_EQ(1, mru.LastUsedBefore(4, [&](int32_t id) {
    return same_workspace.contains(id);
  }));
  EXPECT_FALSE(mru.LastUsedBefore(1, [](int32_t id) { return id == 1; }));
  EXPECT_FALSE(TabMru().LastUsedBefore(1, [](int32_t) { return true; }));
}

TEST(TabMruTest, RepeatedActivationKeepsOneEntryAndIsBounded) {
  TabMru mru;
  mru.RecordActivation(7);
  mru.RecordActivation(7);
  EXPECT_EQ(1u, mru.size());
  for (int32_t id = 0; id < static_cast<int32_t>(TabMru::kMaxEntries) + 10;
       ++id) {
    mru.RecordActivation(id);
  }
  EXPECT_EQ(TabMru::kMaxEntries, mru.size());
}

// #117 K4: closing returns to the tab used before it, in the same Workspace,
// and a sleeping tab only when no awake one qualifies.
TEST(TabMruTest, SuccessorOnClosePrefersTheLastUsedAwakeTab) {
  TabMru mru;
  for (int32_t id : {1, 2, 3, 4, 5}) {
    mru.RecordActivation(id);
  }
  const auto any = [](int32_t) { return true; };
  EXPECT_EQ(4, mru.SuccessorOnClose(5, any, any));

  // 4 sleeps, 3 is in another Workspace: the awake 2 wins over the sleeping 4.
  const std::set<int32_t> sleeping = {4};
  const auto same_workspace = [](int32_t id) { return id != 3; };
  const auto awake = [&](int32_t id) { return !sleeping.contains(id); };
  EXPECT_EQ(2, mru.SuccessorOnClose(5, same_workspace, awake));

  // Only sleeping tabs qualify: the most recently used of them.
  const auto none_awake = [](int32_t) { return false; };
  EXPECT_EQ(4, mru.SuccessorOnClose(5, any, none_awake));

  // Nothing else was ever activated.
  EXPECT_FALSE(
      mru.SuccessorOnClose(5, [](int32_t id) { return id == 5; }, any));
  EXPECT_FALSE(TabMru().SuccessorOnClose(1, any, any));
}

}  // namespace
}  // namespace ahoi
