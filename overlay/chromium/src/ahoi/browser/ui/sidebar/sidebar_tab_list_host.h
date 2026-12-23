// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOST_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOST_H_

#include <memory>
#include <string_view>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_import.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"

namespace ahoi::drag {
struct ExternalDropFolder;
}

namespace ahoi::tab_tree {
struct TreeNode;
}

namespace tabs {
class TabInterface;
}

namespace ui {
class DialogModel;
class OSExchangeData;
}

namespace views {
class View;
}

namespace ahoi::sidebar {

class BrowserSidebarHostView;

// #78 Z2 "Tabs im Alltag" and #79 Z3 "Ziehen und Ablegen" for one sidebar
// host. Friend of BrowserSidebarHostView, so the host keeps a few one-line
// calls and all tab-list behavior lives here.
class SidebarTabListAccess {
 public:
  // Installs the saved-tree hooks right after the tree view exists.
  static void Install(BrowserSidebarHostView* host);
  // Installs the double click and the foreign drops of the open-tabs area.
  static void InstallOpenTabs(BrowserSidebarHostView* host);
  // Connects the website groups of the open tabs (sidebar_site_groups.h).
  static void InstallSiteGroups(BrowserSidebarHostView* host);
  // Shows a question beside the open tabs, one at a time. False when another
  // one is showing.
  static bool ShowDialog(BrowserSidebarHostView* host,
                         std::unique_ptr<ui::DialogModel> dialog);
  // Runs first in the host's ⌘Z: undoes the latest close-all or drop when no
  // newer saved-tree change exists. False leaves ⌘Z to the saved tree.
  static bool Undo(BrowserSidebarHostView* host);
  // Called by "Close all" with the local tabs and unopened remote temporary
  // tabs it is about to close. False when a confirmation was shown instead
  // (P228); the answer closes the same tabs.
  static bool BeforeCloseAll(
      BrowserSidebarHostView* host,
      const std::vector<base::WeakPtr<tabs::TabInterface>>& tabs,
      const std::vector<base::Uuid>& remote_pages);
  // Marks the active "Close all" undo entry as also covering an atomic remote
  // temporary-tab deletion in TabTreeStore so one ⌘Z restores both.
  static void RecordCloseAllRemoteDeleteUndo(BrowserSidebarHostView* host);
  // Called when a page vetoed "Close all" and nothing closed: drops the undo
  // entry BeforeCloseAll() recorded for it.
  static void CloseAllVetoed(BrowserSidebarHostView* host);
  static bool RunCommand(BrowserSidebarHostView* host, std::string_view id);
  // Keeps tabs opened by a drop on the open tabs undoable with ⌘Z.
  static void RecordOpenedTabs(
      BrowserSidebarHostView* host,
      std::vector<base::WeakPtr<tabs::TabInterface>> tabs);

 private:
  static void RunConfirmedCloseAll(
      base::WeakPtr<BrowserSidebarHostView> host,
      std::vector<base::WeakPtr<tabs::TabInterface>> tabs,
      std::vector<base::Uuid> remote_pages);
  // sidebar_tab_list_commands.cc: the keyboard tab-list commands.
  static bool RunListCommand(BrowserSidebarHostView* host,
                             std::string_view id);
  // Opens the "new group" dialog, around the active tab with `with_tab`.
  static bool ShowNewGroupDialog(BrowserSidebarHostView* host,
                                 bool with_tab,
                                 bool dry_run);
  static bool CopyTabsAsMarkdown(BrowserSidebarHostView* host,
                                 const base::Uuid& workspace_id);
  static bool MoveActiveTab(BrowserSidebarHostView* host,
                            tabs::TabInterface* active,
                            const tab_tree::TreeNode* saved,
                            bool down);
};

bool IsSidebarTabLoading(tabs::TabInterface* tab);
bool ToggleSidebarTabMuted(tabs::TabInterface* tab);
// #79: opens dropped links and files as tabs right before or after `anchor`.
// `row` locates the sidebar host that keeps the drop undoable.
bool OpenExternalDropBesideTab(views::View* row,
                               tabs::TabInterface* anchor,
                               const ui::OSExchangeData& data,
                               bool after);
// #79 K4: a dropped bookmark folder as the saved folder it becomes, pages and
// subfolders in their bookmark order. An untitled folder gets a name, so it
// never refuses the whole import.
SidebarImportedNode ImportedNodeFromDroppedFolder(
    const drag::ExternalDropFolder& folder);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LIST_HOST_H_
