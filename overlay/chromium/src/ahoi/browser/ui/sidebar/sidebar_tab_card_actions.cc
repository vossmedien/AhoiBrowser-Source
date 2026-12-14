// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_card_actions.h"

namespace ahoi::sidebar {

std::vector<SidebarTabCardAction> SidebarTabCardActionsFor(
    const SidebarTabCardState& state) {
  std::vector<SidebarTabCardAction> actions;
  if (state.is_temporary && !state.is_split_pane) {
    actions.push_back(SidebarTabCardAction::kPin);
  }
  if (state.can_split_with_active_tab && !state.is_split_pane) {
    actions.push_back(SidebarTabCardAction::kSplit);
  }
  if (state.can_picture_in_picture) {
    actions.push_back(state.is_in_picture_in_picture
                          ? SidebarTabCardAction::kExitPictureInPicture
                          : SidebarTabCardAction::kEnterPictureInPicture);
  }
  return actions;
}

}  // namespace ahoi::sidebar
