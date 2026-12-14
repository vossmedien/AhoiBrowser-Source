// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOOKS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOOKS_H_

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/functional/callback.h"
#include "base/uuid.h"

namespace ui {
class OSExchangeData;
}

namespace ahoi::sidebar {

// #78 Z2 and #79 Z3: what the saved tree asks its host for everyday tab
// handling. The host installs these once (sidebar_tab_list_host.cc); a tree
// without them (tests) keeps today's behavior.
struct SidebarTabListHooks {
  SidebarTabListHooks();
  SidebarTabListHooks(const SidebarTabListHooks&);
  SidebarTabListHooks& operator=(const SidebarTabListHooks&);
  ~SidebarTabListHooks();

  // Mutes or unmutes the live tab of a saved row (P258).
  base::RepeatingCallback<bool(const base::Uuid&)> toggle_saved_page_muted;
  // Closes the live tab of a saved row and keeps the row (R37 middle click).
  base::RepeatingCallback<bool(const base::Uuid&)> close_saved_page_tab;
  // Whether the live page of a saved row is loading (P403 loading bar).
  base::RepeatingCallback<bool(const base::Uuid&)> saved_page_loading;
  // Links, files and bookmark folders dropped from outside the sidebar at an
  // already validated slot of the saved tree (#79).
  base::RepeatingCallback<bool(const ui::OSExchangeData&,
                               const SidebarTreeController::DropTarget&)>
      drop_external;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOOKS_H_
