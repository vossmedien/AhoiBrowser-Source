// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_list_policy.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {
namespace {

TEST(SidebarTabListPolicyTest, CloseAllAsksOnlyFromTheThresholdOn) {
  EXPECT_FALSE(CloseAllNeedsConfirmation(0, /*confirmed=*/false));
  EXPECT_FALSE(CloseAllNeedsConfirmation(kCloseAllConfirmThreshold - 1,
                                         /*confirmed=*/false));
  EXPECT_TRUE(CloseAllNeedsConfirmation(kCloseAllConfirmThreshold,
                                        /*confirmed=*/false));
  // The answer of the dialog itself is never asked again.
  EXPECT_FALSE(CloseAllNeedsConfirmation(kCloseAllConfirmThreshold + 20,
                                         /*confirmed=*/true));
  // Combined local + unopened remote counts cross the same confirmation gate.
  constexpr size_t kLocalTabs = 2;
  constexpr size_t kRemoteTabs = kCloseAllConfirmThreshold - kLocalTabs;
  EXPECT_FALSE(CloseAllNeedsConfirmation(kLocalTabs, /*confirmed=*/false));
  EXPECT_TRUE(
      CloseAllNeedsConfirmation(kLocalTabs + kRemoteTabs, /*confirmed=*/false));
}

TEST(SidebarTabListPolicyTest, MuteAllMutesWhileAnyTabCanStillSound) {
  EXPECT_EQ(MuteAllAction::kMuteAll, DecideMuteAll(1, 0));
  EXPECT_EQ(MuteAllAction::kMuteAll, DecideMuteAll(1, 5));
  EXPECT_EQ(MuteAllAction::kUnmuteAll, DecideMuteAll(0, 3));
  EXPECT_EQ(MuteAllAction::kNone, DecideMuteAll(0, 0));
}

TEST(SidebarTabListPolicyTest, DuplicatePinsKeepTheFirstOccurrence) {
  EXPECT_EQ((std::vector<size_t>{2, 3}),
            FindDuplicatePageIndices({GURL("https://a.example/"),
                                      GURL("https://b.example/"),
                                      GURL("https://a.example/"),
                                      GURL("https://b.example/"), GURL(),
                                      GURL()}));
  EXPECT_TRUE(FindDuplicatePageIndices({}).empty());
}

TEST(SidebarTabListPolicyTest, MarkdownListHasOneItemPerLink) {
  EXPECT_EQ(u"- [A](https://a.example/)\n- [B](https://b.example/)\n",
            JoinMarkdownList(
                {u"[A](https://a.example/)", u"[B](https://b.example/)"}));
  EXPECT_EQ(u"", JoinMarkdownList({}));
}

}  // namespace
}  // namespace ahoi::sidebar
