// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_CARD_ACTIONS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_CARD_ACTIONS_H_

#include <vector>

namespace ahoi::sidebar {

// What the hover card of a tab offers below its preview.
enum class SidebarTabCardAction {
  // Saves a temporary tab in the workspace.
  kPin,
  // Opens the tab as a further pane next to the active tab.
  kSplit,
  kEnterPictureInPicture,
  kExitPictureInPicture,
};

// What the sidebar knows about the hovered page when its card opens.
struct SidebarTabCardState {
  // An open tab that no saved page owns yet.
  bool is_temporary = false;
  bool is_split_pane = false;
  // Another tab is active and its split still takes this one.
  bool can_split_with_active_tab = false;
  bool can_picture_in_picture = false;
  bool is_in_picture_in_picture = false;
};

// The actions the card shows, in display order; none for a page that offers
// nothing. A split pane is neither pinned nor split again from the card,
// because both would first take it out of the split it is shown in.
std::vector<SidebarTabCardAction> SidebarTabCardActionsFor(
    const SidebarTabCardState& state);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_CARD_ACTIONS_H_
