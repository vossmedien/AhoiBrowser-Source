// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_commands.h"

#include <map>
#include <numeric>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/shell/window_merge_plan.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/base_window.h"

namespace ahoi::window_commands {
namespace {

// The merge plan's view of every browser window, plus a weak handle per id
// so a window that closes during the merge is skipped.
std::vector<window_merge::MergeWindow> SnapshotWindows(
    BrowserWindowInterface* target,
    std::map<int, base::WeakPtr<BrowserWindowInterface>>* handles) {
  std::vector<window_merge::MergeWindow> windows;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        ui::BaseWindow* const window = browser->GetWindow();
        const int id = browser->GetSessionID().id();
        windows.push_back(window_merge::MergeWindow{
            .id = id,
            .is_normal =
                browser->GetType() == BrowserWindowInterface::TYPE_NORMAL,
            .same_profile = browser->GetProfile() == target->GetProfile(),
            .is_closing = browser->IsDeleteScheduled() || !window,
            .is_hidden =
                window && !window->IsVisible() && !window->IsMinimized(),
        });
        if (handles) {
          (*handles)[id] = browser->GetWeakPtr();
        }
        return true;
      },
      BrowserCollection::Order::kActivation);
  return windows;
}

}  // namespace

bool CanMergeAllWindows(BrowserWindowInterface* target) {
  return target &&
         !window_merge::WindowsToMerge(target->GetSessionID().id(),
                                       SnapshotWindows(target, nullptr))
              .empty();
}

size_t MergeAllWindows(BrowserWindowInterface* target) {
  if (!target) {
    return 0;
  }
  std::map<int, base::WeakPtr<BrowserWindowInterface>> handles;
  const std::vector<int> sources = window_merge::WindowsToMerge(
      target->GetSessionID().id(), SnapshotWindows(target, &handles));
  if (sources.empty()) {
    return 0;
  }
  const base::WeakPtr<BrowserWindowInterface> target_handle =
      target->GetWeakPtr();
  TabStripModel* const target_model = target->GetTabStripModel();
  tabs::TabInterface* const active_before = target_model->GetActiveTab();
  const base::WeakPtr<tabs::TabInterface> active_tab =
      active_before ? active_before->GetWeakPtr() : nullptr;

  size_t merged = 0;
  for (const int id : sources) {
    const base::WeakPtr<BrowserWindowInterface> source = handles[id];
    if (!target_handle || target_handle->IsDeleteScheduled()) {
      break;
    }
    if (!source || source->IsDeleteScheduled()) {
      continue;
    }
    const int count = source->GetTabStripModel()->count();
    if (count > 0) {
      std::vector<int> indices(static_cast<size_t>(count));
      std::iota(indices.begin(), indices.end(), 0);
      chrome::MoveTabsToExistingWindow(source.get(), target, indices);
    }
    // Ahoi keeps an empty normal window open; the merged one goes away.
    if (source && !source->IsDeleteScheduled() && source->GetWindow()) {
      source->GetWindow()->Close();
    }
    ++merged;
  }

  if (!target_handle || target_handle->IsDeleteScheduled()) {
    return merged;
  }
  // Moving activates each source's active tab in turn. Give the target its
  // own active tab back, or when it had no page select the Workspace of the
  // page now active, through the bridge's single writer so the shown
  // Workspace and the active tab never disagree.
  tabs::TabInterface* const to_activate =
      active_tab ? active_tab.get() : target_model->GetActiveTab();
  SessionBridge* const bridge =
      SessionBridgeFactory::GetForProfile(target->GetProfile());
  if (to_activate &&
      !(bridge && bridge->ActivateTabInItsWorkspace(
                      to_activate, WorkspaceActivationSource::kSidebar,
                      /*user_gesture=*/true))) {
    // An untracked tab: plain activation keeps at least the page shown.
    const int index = target_model->GetIndexOfTab(to_activate);
    if (index != TabStripModel::kNoTab) {
      target_model->ActivateTabAt(index);
    }
  }
  return merged;
}

}  // namespace ahoi::window_commands
