// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/dialog_style.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_folder_name_suggestion.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

// The name the folder for the selected pages starts with, read from their
// titles and hosts; empty when they have nothing in common. The dialog's name
// field stays editable.
std::u16string SuggestNameForSelectedPages(
    const tab_organization::Snapshot& snapshot,
    const std::vector<base::Uuid>& selected_ids) {
  std::vector<FolderNamePage> pages;
  for (const tab_tree::TreeNode& node : snapshot.nodes) {
    if (!node.tombstone && node.type == tab_tree::TreeNodeType::kSavedPage &&
        node.workspace_id == snapshot.context.workspace_id &&
        std::ranges::contains(selected_ids, node.id)) {
      pages.push_back(
          {.title = node.title, .host = std::string(node.url.host())});
    }
  }
  return SuggestFolderName(pages);
}

}  // namespace

std::set<tabs::TabInterface*>
BrowserSidebarHostView::CollectTreeParentedTabsForPresentation(
    const std::optional<base::Uuid>& active_workspace) {
  const SidebarTreeViewModel& tree_model = controller_->view_model();
  // Reuse the existing tree projection. A cold collapsed folder need not have
  // cached its children: use at most one existing snapshot as a read-only
  // fallback, never a per-tab store query or another persistent tree.
  tab_tree::TabTreeSnapshot fallback_tree;
  std::unordered_map<base::Uuid, const tab_tree::TreeNode*, base::UuidHash>
      fallback_nodes;
  if (active_workspace) {
    bool needs_fallback = false;
    for (auto* tab : *tab_strip_model_) {
      const auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab);
      if (id && session_bridge_->GetWorkspaceForTab(tab) == active_workspace &&
          !tree_model.GetNode(*id)) {
        needs_fallback = true;
        break;
      }
    }
    if (needs_fallback &&
        session_bridge_->ExportTabTreeSnapshot(&fallback_tree)) {
      fallback_nodes.reserve(fallback_tree.nodes.size());
      for (const auto& node : fallback_tree.nodes) {
        fallback_nodes.emplace(node.id, &node);
      }
    }
  }
  const auto node_for_id = [&](const base::Uuid& id) {
    if (const auto found = fallback_nodes.find(id);
        found != fallback_nodes.end()) {
      return found->second;
    }
    return tree_model.GetNode(id);
  };
  const auto tree_parent_for_tab =
      [&](tabs::TabInterface* tab) -> std::optional<base::Uuid> {
    if (!tab || !active_workspace || !session_bridge_->tab_tree_store() ||
        session_bridge_->FindTabStripModelForTab(tab) != tab_strip_model_ ||
        session_bridge_->GetWorkspaceForTab(tab) != active_workspace) {
      return std::nullopt;
    }
    const auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab);
    const auto* node = id ? node_for_id(*id) : nullptr;
    if (!node || node->tombstone || !node->parent_id ||
        node->type != tab_tree::TreeNodeType::kSavedPage ||
        node->workspace_id != *active_workspace ||
        session_bridge_->tab_tree_store()->IsNodeArchived(node->id)) {
      return std::nullopt;
    }
    const auto* parent = node_for_id(*node->parent_id);
    return parent && !parent->tombstone &&
                   parent->type == tab_tree::TreeNodeType::kFolder &&
                   parent->workspace_id == *active_workspace &&
                   !session_bridge_->tab_tree_store()->IsNodeArchived(
                       parent->id)
               ? node->parent_id
               : std::nullopt;
  };
  std::set<tabs::TabInterface*> tree_parented_tabs;
  // A native split moves between the two existing projections as a whole.
  // Membership/order come from ListTabs, never URL or adjacency inference.
  for (const auto id : tab_strip_model_->ListSplits()) {
    const auto* split = tab_strip_model_->GetSplitData(id);
    if (!split || !split->visual_data()) {
      continue;
    }
    const auto members = split->ListTabs();
    if (members.size() < 2 || members.size() > 4) {
      continue;
    }
    const auto parent = tree_parent_for_tab(members.front());
    if (parent && std::ranges::all_of(members, [&](auto* member) {
          return tree_parent_for_tab(member) == parent;
        })) {
      tree_parented_tabs.insert(members.begin(), members.end());
    }
  }
  for (auto* tab : *tab_strip_model_) {
    if (!tab->GetSplit() && tree_parent_for_tab(tab)) {
      tree_parented_tabs.insert(tab);
    }
  }

  return tree_parented_tabs;
}

std::optional<tab_organization::Snapshot>
BrowserSidebarHostView::CaptureTabOrganizationSnapshot(
    const base::Uuid& workspace_id) {
  if (!browser_ || !browser_->GetProfile()->IsRegularProfile() ||
      !session_bridge_ || !session_bridge_->is_ready() || !controller_ ||
      browser_->IsDeleteScheduled() ||
      controller_->view_model().workspace_id() != workspace_id ||
      session_bridge_->GetActiveWorkspaceForWindow(browser_) != workspace_id) {
    return std::nullopt;
  }
  const auto window = session_bridge_->GetWindowId(browser_);
  if (!window || !FindWorkspace(workspace_id)) {
    return std::nullopt;
  }
  tab_organization::Snapshot snapshot;
  snapshot.context.workspace_id = workspace_id;
  // These callbacks are bound to this host's WeakPtr and its exact regular
  // Profile. The address is an opaque lifetime identity, never a path/name;
  // an expired host cannot capture or commit through a reused address.
  snapshot.context.profile_token =
      base::NumberToString(reinterpret_cast<uintptr_t>(browser_->GetProfile()));
  snapshot.context.window_token = window->AsLowercaseString();
  snapshot.context.owner_generation = workspace_surface_generation_;
  // An unavailable native snapshot still opens a disabled, explained preview.
  // Only an expired or foreign owner returns no context at all.
  snapshot.splits_complete = session_bridge_->CaptureWorkspaceOrganization(
      browser_, workspace_id, &snapshot.nodes, &snapshot.splits,
      &snapshot.context.generation);
  return snapshot;
}

bool BrowserSidebarHostView::ShowTabOrganizationDialog(bool dry_run) {
  if (!session_bridge_ || !session_bridge_->is_ready() || !controller_ ||
      !modal_overlay_controller_ || !tree_view_ ||
      !controller_->view_model().workspace_id() || workspace_dialog_.widget ||
      group_dialog_.widget || structure_dialog_widget_ ||
      archive_search_widget_ || tab_organization_widget_ ||
      tab_organization_pending_) {
    return false;
  }
  // Index queries do not copy the tree or inspect each tab.
  if (dry_run) {
    return true;
  }
  const auto snapshot =
      CaptureTabOrganizationSnapshot(*controller_->view_model().workspace_id());
  if (!snapshot) {
    return false;
  }
  tab_organization::Request request;
  request.folder_name = l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_NEW_GROUP);
  request.selected_ids = tree_view_->multi_selection();
  if (std::u16string suggested_name =
          SuggestNameForSelectedPages(*snapshot, request.selected_ids);
      !suggested_name.empty()) {
    request.folder_name = std::move(suggested_name);
  }
  // Without an explicit multiple selection, show the complete Workspace in
  // the preview; never substitute just the active pane of a native split.
  tab_organization_pending_ = true;
  modal_overlay_controller_->RunWhenIdle(base::BindOnce(
      &BrowserSidebarHostView::OpenTabOrganizationDialog,
      weak_ptr_factory_.GetWeakPtr(), snapshot->context, std::move(request)));
  return true;
}

void BrowserSidebarHostView::OpenTabOrganizationDialog(
    tab_organization::Context expected,
    tab_organization::Request request) {
  tab_organization_pending_ = false;
  const auto snapshot = CaptureTabOrganizationSnapshot(expected.workspace_id);
  if (!snapshot || snapshot->context != expected || tab_organization_widget_ ||
      workspace_dialog_.widget || group_dialog_.widget ||
      structure_dialog_widget_ || archive_search_widget_) {
    return;
  }
  auto delegate = tab_organization::CreateTabOrganizationDialog(
      modal_overlay_controller_->center_anchor(), *snapshot, std::move(request),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> owner, base::Uuid workspace)
              -> std::optional<tab_organization::Snapshot> {
            return owner ? owner->CaptureTabOrganizationSnapshot(workspace)
                         : std::nullopt;
          },
          weak_ptr_factory_.GetWeakPtr(), expected.workspace_id),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> owner,
             const tab_organization::Proposal& proposal) {
            return owner ? owner->CommitTabOrganization(proposal)
                         : tab_organization::CommitOutcome::kOwnerUnavailable;
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(
          &BrowserSidebarHostView::RequestTabOrganizationDialogClose,
          weak_ptr_factory_.GetWeakPtr()));
  if (!delegate) {
    return;
  }
  auto widget = views::BubbleDialogDelegate::CreateBubble(
      delegate.get(),
      base::IgnoreArgs<views::Widget::ClosedReason>(
          base::BindOnce(&BrowserSidebarHostView::OnTabOrganizationDialogClosed,
                         weak_ptr_factory_.GetWeakPtr())));
  if (!widget) {
    return;
  }
  tab_organization_delegate_ = std::move(delegate);
  tab_organization_widget_ = std::move(widget);
  dialog_style::ApplyDialogChrome(*tab_organization_delegate_);
  if (!modal_overlay_controller_->ShowPanel(
          tab_organization_widget_.get(),
          base::BindRepeating(
              &BrowserSidebarHostView::CloseTabOrganizationDialogNow,
              weak_ptr_factory_.GetWeakPtr()))) {
    OnTabOrganizationDialogClosed();
  }
}

tab_organization::CommitOutcome BrowserSidebarHostView::CommitTabOrganization(
    const tab_organization::Proposal& proposal) {
  using Outcome = tab_organization::CommitOutcome;
  using Store = tab_tree::TabTreeStore;
  const auto current =
      CaptureTabOrganizationSnapshot(proposal.context().workspace_id);
  if (!current || !tab_organization_widget_ ||
      !modal_overlay_controller_->IsShowingPanel(
          tab_organization_widget_.get())) {
    return Outcome::kOwnerUnavailable;
  }
  std::vector<Store::FolderGroup> groups;
  groups.reserve(proposal.folders().size());
  for (const auto& folder : proposal.folders()) {
    Store::FolderGroup group{.anchor_id = folder.anchor_id,
                             .title = folder.title,
                             .icon = u"folder",
                             .accent_argb = std::nullopt};
    for (const auto& unit : folder.units) {
      for (const auto& page : unit.pages) {
        group.sources.push_back(page.original);
      }
    }
    groups.push_back(std::move(group));
  }
  const auto owner = weak_ptr_factory_.GetWeakPtr();
  const uint64_t selection_revision = tree_view_->multi_selection_revision();
  auto* store = session_bridge_->tab_tree_store();
  if (!store) {
    return Outcome::kOwnerUnavailable;
  }
  // On the existing owning sequence, with no callback/task/native mutation
  // between this final validation and the one transaction/one durable Undo.
  if (proposal.Revalidate(*current) != tab_organization::Status::kOk) {
    return Outcome::kStale;
  }
  std::vector<base::Uuid> folders;
  const auto result = store->CreateFoldersAroundNodesAtomically(
      groups, base::Time::Now(), &folders);
  if (result != Store::Result::kOk) {
    return result == Store::Result::kCancelled ? Outcome::kStale
                                               : Outcome::kFailed;
  }
  // Store notification can close this host. A committed operation remains an
  // applied operation; never claim failure and invite a duplicate commit.
  if (owner && owner->controller_ &&
      owner->controller_->view_model().workspace_id() ==
          proposal.context().workspace_id) {
    for (const auto& id : folders) {
      if (!owner || !owner->controller_) {
        break;
      }
      const auto expanded = owner->controller_->ExpandNode(id);
      if (expanded != Store::Result::kOk) {
        break;
      }
    }
    if (owner && owner->tree_view_) {
      owner->tree_view_->ClearMultiSelectionIfUnchanged(selection_revision);
      if (owner) {
        owner->ScheduleRuntimePresentationRefresh();
      }
    }
  }
  return Outcome::kApplied;
}

void BrowserSidebarHostView::RequestTabOrganizationDialogClose() {
  if (tab_organization_widget_) {
    modal_overlay_controller_->RequestClose(tab_organization_widget_.get());
  }
}

void BrowserSidebarHostView::CloseTabOrganizationDialogNow() {
  if (tab_organization_widget_) {
    tab_organization_widget_->Close();
  }
}

void BrowserSidebarHostView::OnTabOrganizationDialogClosed() {
  const auto owner = weak_ptr_factory_.GetWeakPtr();
  if (tab_organization_widget_) {
    modal_overlay_controller_->NotifyPanelClosed(
        tab_organization_widget_.get());
  }
  if (!owner) {
    return;
  }
  // Same posted teardown and input-client detachment as the existing group
  // dialog. Keep the delegate alive until its client-owned Widget is gone.
  PrepareDialogWidgetForDestruction(tab_organization_widget_.get());
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](std::unique_ptr<views::Widget> widget,
                        std::unique_ptr<views::BubbleDialogDelegate> delegate) {
                       PrepareDialogWidgetForDestruction(widget.get(),
                                                         /*remove_views=*/true);
                       widget.reset();
                       delegate.reset();
                     },
                     std::move(tab_organization_widget_),
                     std::move(tab_organization_delegate_)));
}

}  // namespace ahoi::sidebar
