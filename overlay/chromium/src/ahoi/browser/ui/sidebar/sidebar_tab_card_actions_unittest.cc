// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_card_actions.h"

#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {
namespace {

using Actions = std::vector<SidebarTabCardAction>;

TEST(SidebarTabCardActionsTest, APageThatOffersNothingHasNoActions) {
  EXPECT_EQ(SidebarTabCardActionsFor({}), Actions());
  // A saved page that is the active tab and plays nothing.
  EXPECT_EQ(SidebarTabCardActionsFor({.is_temporary = false,
                                      .can_split_with_active_tab = false}),
            Actions());
}

TEST(SidebarTabCardActionsTest, ATemporaryTabCanBePinned) {
  EXPECT_EQ(SidebarTabCardActionsFor({.is_temporary = true}),
            Actions({SidebarTabCardAction::kPin}));
}

TEST(SidebarTabCardActionsTest, ABackgroundTabCanJoinTheActiveTab) {
  EXPECT_EQ(SidebarTabCardActionsFor({.can_split_with_active_tab = true}),
            Actions({SidebarTabCardAction::kSplit}));
}

TEST(SidebarTabCardActionsTest, ASplitPaneIsNeitherPinnedNorSplitAgain) {
  EXPECT_EQ(SidebarTabCardActionsFor({.is_temporary = true,
                                      .is_split_pane = true,
                                      .can_split_with_active_tab = true}),
            Actions());
  EXPECT_EQ(SidebarTabCardActionsFor({.is_temporary = true,
                                      .is_split_pane = true,
                                      .can_picture_in_picture = true}),
            Actions({SidebarTabCardAction::kEnterPictureInPicture}));
}

TEST(SidebarTabCardActionsTest, PictureInPictureFollowsThePage) {
  EXPECT_EQ(SidebarTabCardActionsFor({.can_picture_in_picture = true}),
            Actions({SidebarTabCardAction::kEnterPictureInPicture}));
  EXPECT_EQ(SidebarTabCardActionsFor({.can_picture_in_picture = true,
                                      .is_in_picture_in_picture = true}),
            Actions({SidebarTabCardAction::kExitPictureInPicture}));
  // A page that left picture-in-picture support behind offers no way back in.
  EXPECT_EQ(SidebarTabCardActionsFor({.is_in_picture_in_picture = true}),
            Actions());
}

TEST(SidebarTabCardActionsTest, TheActionsKeepOneOrder) {
  EXPECT_EQ(SidebarTabCardActionsFor({.is_temporary = true,
                                      .can_split_with_active_tab = true,
                                      .can_picture_in_picture = true}),
            Actions({SidebarTabCardAction::kPin, SidebarTabCardAction::kSplit,
                     SidebarTabCardAction::kEnterPictureInPicture}));
}

}  // namespace
}  // namespace ahoi::sidebar
