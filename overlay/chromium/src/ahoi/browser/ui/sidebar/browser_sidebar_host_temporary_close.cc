// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/session/group_page_close.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_saved_row_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/events/event.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

bool IsPresentableRemoteTemporaryUrl(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.has_username() &&
         !url.has_password();
}

}  // namespace

std::vector<base::Uuid>
BrowserSidebarHostView::CollectUnopenedRemoteTemporaryNodeIds(
    const std::optional<base::Uuid>& active_workspace) const {
  std::vector<base::Uuid> node_ids;
  if (!active_workspace.has_value() || !controller_ ||
      controller_->is_search_projection_active() || !session_bridge_ ||
      !session_bridge_->is_ready() || !session_bridge_->tab_tree_store()) {
    return node_ids;
  }

  std::set<base::Uuid> remote_presence_ids;
  for (const sync::RemoteTabRecord& tab : device_tabs_snapshot_.remote_tabs) {
    const GURL remote_url(tab.url);
    if (HasProjectedSharedPage(tab) || tab.tombstone ||
        !tab.tree_node_id.has_value() ||
        !IsPresentableRemoteTemporaryUrl(remote_url)) {
      continue;
    }
    if (tab.workspace_id.has_value() && *tab.workspace_id != *active_workspace) {
      continue;
    }
    remote_presence_ids.insert(*tab.tree_node_id);
  }

  std::vector<tab_tree::TreeNode> root_nodes;
  if (session_bridge_->tab_tree_store()->GetChildren(
          *active_workspace, std::nullopt, &root_nodes) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return node_ids;
  }

  const std::set<base::Uuid> restored_archive_pages =
      session_bridge_->GetRestoredArchivePageIds();
  for (const tab_tree::TreeNode& node : root_nodes) {
    const bool has_remote_presence = remote_presence_ids.contains(node.id);
    if (!has_remote_presence && !IsPresentableRemoteTemporaryUrl(node.url)) {
      continue;
    }
    const std::optional<base::Uuid> creator =
        profile_sync_service_
            ? profile_sync_service_->GetSharedTabProvenance(node.id)
                  .creation_device
            : std::nullopt;
    const SavedRowRuntimeFacts facts{
        .has_live_tab =
            session_bridge_->FindTabByTreeNodeId(node.id) != nullptr,
        .archived =
            session_bridge_->tab_tree_store()->IsNodeArchived(node.id),
        .created_on_other_device =
            creator.has_value() && profile_sync_service_ &&
            *creator != profile_sync_service_->local_device_id(),
        .open_on_other_device = std::ranges::binary_search(
            device_tabs_snapshot_.remote_open_page_ids, node.id),
        .restored_from_archive = restored_archive_pages.contains(node.id)};
    if (ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
            node, facts, has_remote_presence)) {
      node_ids.push_back(node.id);
    }
  }
  return node_ids;
}

bool BrowserSidebarHostView::DeleteUnopenedRemoteTemporaryNodes(
    const std::optional<base::Uuid>& workspace_id,
    const std::vector<base::Uuid>& node_ids) {
  if (node_ids.empty() || !workspace_id.has_value() || !controller_ ||
      controller_->is_search_projection_active() || !session_bridge_ ||
      !session_bridge_->is_ready() || !session_bridge_->tab_tree_store()) {
    return false;
  }
  // Re-validate against live state so pages opened, saved, archived or moved
  // while a beforeunload prompt was open are never deleted.
  const std::vector<base::Uuid> current_candidates =
      CollectUnopenedRemoteTemporaryNodeIds(workspace_id);
  const std::set<base::Uuid> allowed(current_candidates.begin(),
                                     current_candidates.end());
  std::set<base::Uuid> seen;
  std::vector<base::Uuid> deletable;
  deletable.reserve(node_ids.size());
  for (const base::Uuid& id : node_ids) {
    if (allowed.contains(id) && seen.insert(id).second) {
      deletable.push_back(id);
    }
  }
  if (deletable.empty()) {
    return false;
  }
  const tab_tree::TabTreeStore::Result result =
      session_bridge_->tab_tree_store()->DeleteNodesAtomically(
          deletable, base::Time::Now(), /*record_undo=*/true);
  if (result != tab_tree::TabTreeStore::Result::kOk) {
    OnMutationFailed(result);
    return false;
  }
  ScheduleRuntimePresentationRefresh();
  return true;
}

void BrowserSidebarHostView::CloseAllTemporaryTabs(const ui::Event&) {
  if (!tab_strip_model_ || !controller_ || !session_bridge_) {
    return;
  }
  const std::optional<base::Uuid> active_workspace =
      controller_->view_model().workspace_id();
  std::vector<base::WeakPtr<tabs::TabInterface>> tabs_to_close;
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (!tab || tab->IsPinned() ||
        session_bridge_->FindTreeNodeIdForTab(tab).has_value()) {
      continue;
    }
    const std::optional<base::Uuid> tab_workspace =
        session_bridge_->GetWorkspaceForTab(tab);
    if (!active_workspace.has_value() || !tab_workspace.has_value() ||
        active_workspace == tab_workspace) {
      tabs_to_close.push_back(tab->GetWeakPtr());
    }
  }
  CloseTemporaryTabs(std::move(tabs_to_close),
                     CollectUnopenedRemoteTemporaryNodeIds(active_workspace));
}

void BrowserSidebarHostView::CloseTemporaryTabs(
    std::vector<base::WeakPtr<tabs::TabInterface>> tabs_to_close,
    std::vector<base::Uuid> remote_node_ids) {
  if (!tab_strip_model_ || !controller_ || !session_bridge_) {
    return;
  }
  const std::optional<base::Uuid> active_workspace =
      controller_->view_model().workspace_id();
  // Ahoi intentionally keeps the browser window and workspace alive when the
  // last temporary tab is closed. The empty native surface is owned by
  // BrowserView; never create a synthetic replacement WebContents here.
  // Handoff 006: ask every page first; one veto keeps all of them open.
  if (close_all_temporary_ ||
      (tabs_to_close.empty() && remote_node_ids.empty()) ||
      !SidebarTabListAccess::BeforeCloseAll(this, tabs_to_close,
                                            remote_node_ids)) {
    return;
  }
  if (tabs_to_close.empty()) {
    std::ignore =
        DeleteUnopenedRemoteTemporaryNodes(active_workspace, remote_node_ids);
    return;
  }
  std::vector<content::WebContents*> pages;
  for (const auto& tab : tabs_to_close) {
    if (tab) {
      pages.push_back(tab->GetContents());
    }
  }
  close_all_temporary_ = session::GroupPageClose::Ask(
      std::move(pages),
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> view,
             std::optional<base::Uuid> workspace_id,
             std::vector<base::Uuid> remote_ids, bool all_agreed) {
            if (!view) {
              return;
            }
            std::unique_ptr<session::GroupPageClose> group =
                std::move(view->close_all_temporary_);
            if (all_agreed && group) {
              if (view->DeleteUnopenedRemoteTemporaryNodes(workspace_id,
                                                           remote_ids)) {
                SidebarTabListAccess::RecordCloseAllRemoteDeleteUndo(
                    view.get());
              }
              group->ClosePages();
            } else if (!all_agreed) {
              SidebarTabListAccess::CloseAllVetoed(view.get());
            }
          },
          weak_ptr_factory_.GetWeakPtr(), active_workspace,
          std::move(remote_node_ids)));
}

}  // namespace ahoi::sidebar
