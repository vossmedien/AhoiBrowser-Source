// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/live_preview/live_preview_service.h"
#include "ahoi/browser/live_preview/live_preview_service_factory.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/sync_policy.h"
#include "ahoi/browser/tab_tree/shared_settings_page.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_device_tab_commands.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_saved_row_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_order.h"
#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_units.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/toast/ahoi_toast.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

std::u16string SyncText(std::u16string_view german,
                        std::u16string_view english) {
  return std::u16string(
      base::StartsWith(base::i18n::GetDefaultIcuLocale().tag_string(), "de",
                       base::CompareCase::INSENSITIVE_ASCII)
          ? german
          : english);
}

}  // namespace
void BrowserSidebarHostView::PublishLocalDeviceTabs() {
  if (!profile_sync_service_ || !window_id_.has_value() || !tab_strip_model_) {
    return;
  }
  auto observed = BuildSharedTabCapture(0);
  if (observed_shared_tabs_ && *observed_shared_tabs_ == observed) {
    return;
  }
  observed_shared_tabs_ = std::move(observed);
  profile_sync_service_->RequestSharedTabCapture(
      window_id_->AsLowercaseString());
}
sync::LocalTabCapture BrowserSidebarHostView::BuildSharedTabCapture(
    uint64_t generation) const {
  sync::LocalTabCapture capture{.generation = generation};
  if (!session_bridge_ || !session_bridge_->is_ready() || !tab_strip_model_ ||
      !window_id_) {
    return capture;
  }
  capture.tabs.reserve(tab_strip_model_->count());
  tabs::TabInterface* const active_tab = tab_strip_model_->GetActiveTab();
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    content::WebContents* const contents = tab ? tab->GetContents() : nullptr;
    if (!tab || !contents) {
      return capture;
    }
    if (session_bridge_->IsSharedBindingInvalidatedForTab(tab)) {
      continue;
    }
    const auto page_id = session_bridge_->FindSharedTreeNodeIdForTab(tab);
    const auto presence_id = session_bridge_->GetPresenceIdForTab(tab);
    tab_tree::TreeNode page;
    if (!page_id || !presence_id || *page_id == *presence_id ||
        session_bridge_->tab_tree_store()->GetNode(*page_id, &page) !=
            tab_tree::TabTreeStore::Result::kOk ||
        page.tombstone || page.type != tab_tree::TreeNodeType::kSavedPage) {
      return capture;  // No missing/filtered row can attest a complete window.
    }
    const auto target = tab_tree::GetSharedPageTarget(page);
    if (!target) {
      return capture;
    }
    // Presence uses its shared Page; SessionBridge updates local navigation.
    capture.tabs.push_back(sync::LocalTabState{
        .stable_key = session_bridge_->GetPresenceStableKeyForTab(tab),
        .sync_id = *presence_id,
        .workspace_id = page.workspace_id,
        .url = target->url,
        .title = base::UTF16ToUTF8(tab_tree::GetSharedPageTitle(page)),
        .pinned = !page.is_temporary,
        .active = tab == active_tab,
        .tree_node_id = page.id,
        .target_kind = target->kind,
        .local_scheme = target->local_scheme});
  }
  capture.status = sync::LocalTabCaptureStatus::kComplete;
  return capture;
}
void BrowserSidebarHostView::PublishRequestedSharedTabCapture(
    uint64_t generation) {
  if (profile_sync_service_ && profile_sync_ui_attached_ && window_id_) {
    profile_sync_service_->PublishSharedTabCapture(
        window_id_->AsLowercaseString(), BuildSharedTabCapture(generation));
  }
}
void BrowserSidebarHostView::OnAhoiSharedTabSyncStateChanged(
    const sync::SharedTabSyncState&) {
  observed_shared_tabs_.reset();
  ScheduleRuntimePresentationRefresh();
}

void BrowserSidebarHostView::PublishDeviceTabCommands() {
  if (!command_service_) {
    return;
  }
  auto unprojected = device_tabs_snapshot_;
  std::erase_if(unprojected.remote_tabs, [this](const auto& tab) {
    return tab.target_kind == sync::SharedTabTargetKind::kLocalOnly ||
           HasProjectedSharedPage(tab);
  });
  CHECK(command_service_->ReplaceItems(
      CommandItemType::kDeviceTab,
      BuildDeviceTabCommandItems(unprojected, base::Time::Now())));
}

bool BrowserSidebarHostView::HasProjectedSharedPage(
    const sync::RemoteTabRecord& tab) const {
  if (!tab.tree_node_id || !session_bridge_ || !session_bridge_->is_ready()) {
    return false;
  }
  tab_tree::TreeNode page;
  if (session_bridge_->tab_tree_store()->GetNode(*tab.tree_node_id, &page) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return false;
  }
  if (page.tombstone) {
    // Suppress a local or synced delete before the device echo arrives.
    return true;
  }
  if (page.type != tab_tree::TreeNodeType::kSavedPage) {
    return false;
  }
  if (!page.is_temporary || page.parent_id.has_value()) {
    return true;
  }
  return session_bridge_->FindTabByTreeNodeId(page.id) != nullptr ||
         session_bridge_->tab_tree_store()->IsNodeArchived(page.id) ||
         session_bridge_->GetRestoredArchivePageIds().contains(page.id);
}

void BrowserSidebarHostView::RefreshRemoteTabPresentation() {
  if (!remote_tabs_header_ || !remote_tabs_container_ ||
      !open_tabs_container_ || !open_tabs_header_) {
    return;
  }
  site_groups_->Clear();
  remote_tabs_container_->RemoveAllChildViews();
  std::vector<views::View*> previous_rows;
  for (views::View* child : open_tabs_container_->children()) {
    if (IsRemoteTemporaryRow(child)) {
      previous_rows.push_back(child);
    }
  }
  for (views::View* row : previous_rows) {
    open_tabs_container_->RemoveChildViewT(row);
  }

  std::vector<LiveTemporaryRowUnit> live_units =
      CollectLiveTemporaryRowUnitsFromContainer(
          open_tabs_container_, session_bridge_, tab_strip_model_);
  const std::optional<base::Uuid> active_workspace =
      controller_ ? controller_->view_model().workspace_id() : std::nullopt;
  // Root temporary pages use their synced sort_key, never presence or native
  // tab order. A local active tab still remains at its common position.
  std::vector<base::Uuid> canonical_temporary_ids;
  if (active_workspace && session_bridge_ && session_bridge_->is_ready() &&
      session_bridge_->tab_tree_store()) {
    std::vector<tab_tree::TreeNode> root_nodes;
    if (session_bridge_->tab_tree_store()->GetChildren(
            *active_workspace, std::nullopt, &root_nodes) ==
        tab_tree::TabTreeStore::Result::kOk) {
      for (const tab_tree::TreeNode& node : root_nodes) {
        if (!node.tombstone && node.is_temporary &&
            !node.parent_id.has_value()) {
          if (!std::ranges::contains(canonical_temporary_ids, node.id)) {
            canonical_temporary_ids.push_back(node.id);
          }
        }
      }
    }
  }
  const std::vector<size_t> canonical_live_order =
      CanonicalLiveTemporaryUnitOrder(live_units, canonical_temporary_ids);
  if (!canonical_temporary_ids.empty()) {
    const std::vector<views::View*> live_rows(
        open_tabs_container_->children().begin(),
        open_tabs_container_->children().end());
    std::vector<LiveTemporaryRowUnit> ordered_units;
    ordered_units.reserve(live_units.size());
    for (size_t position = 0; position < canonical_live_order.size();
         ++position) {
      const size_t index = canonical_live_order[position];
      if (open_tabs_container_->children()[position] != live_rows[index]) {
        open_tabs_container_->ReorderChildView(live_rows[index], position);
      }
      ordered_units.push_back(std::move(live_units[index]));
    }
    live_units = std::move(ordered_units);
  }
  const bool search_active =
      !discovery_state_.query.empty() ||
      (controller_ && controller_->is_search_projection_active());
  const base::Time now = base::Time::Now();
  std::vector<base::Uuid> remote_ids;
  std::vector<std::unique_ptr<views::View>> remote_rows;
  const auto add_remote_row = [&](const sync::RemoteTabRecord& tab,
                                  const GURL& remote_url,
                                  bool is_local_only_placeholder) {
    sync::DeviceType device_type = sync::DeviceType::kOther;
    std::u16string device_name;
    std::u16string remote_status =
        SyncText(u"Gerät nicht verfügbar", u"Device unavailable");
    bool remote_actions_available = false;
    const auto device = std::ranges::find(
        device_tabs_snapshot_.devices, tab.device_id, &sync::DeviceRecord::id);
    if (device != device_tabs_snapshot_.devices.end()) {
      device_type = device->type;
      device_name = base::UTF8ToUTF16(device->display_name);
      if (device->retired || device->tombstone) {
        remote_status =
            SyncText(u"Gerätezugriff widerrufen", u"Device access revoked");
      } else {
        const auto is_actionable = [&](const sync::DeviceSessionRecord& s) {
          return s.device_id == tab.device_id && s.active && !s.tombstone &&
                 now - s.last_seen <= sync::kRemoteSessionActionableAge;
        };
        const bool online =
            tab.session_id.is_valid()
                ? std::ranges::any_of(
                      device_tabs_snapshot_.sessions,
                      [&](const sync::DeviceSessionRecord& s) {
                        return s.id == tab.session_id && is_actionable(s);
                      })
                : std::ranges::any_of(device_tabs_snapshot_.sessions,
                                      is_actionable);
        if (online) {
          remote_status = SyncText(u"Online", u"Online");
          remote_actions_available = true;
        } else {
          remote_status = SyncText(u"Offline", u"Offline");
        }
      }
    }
    std::u16string workspace_name;
    if (tab.workspace_id.has_value()) {
      const auto workspace =
          std::ranges::find(device_tabs_snapshot_.workspaces, *tab.workspace_id,
                            &sync::WorkspaceRecord::id);
      if (workspace != device_tabs_snapshot_.workspaces.end()) {
        workspace_name = base::UTF8ToUTF16(workspace->name);
      }
    }
    const base::TimeDelta elapsed =
        std::max(base::TimeDelta(), now - tab.last_active);
    const auto weak_host = weak_ptr_factory_.GetWeakPtr();
    RemoteTabRowActions actions;
    actions.open_here = base::BindRepeating(
        [](base::WeakPtr<BrowserSidebarHostView> host,
           sync::RemoteTabRecord remote_tab) {
          if (host && host->OpenRemoteTab(std::move(remote_tab))) {
            host->ScheduleCloseSidebarDiscoveryAfterActivation();
          }
        },
        weak_host);
    if (is_local_only_placeholder) {
      actions.activate_local_only =
          base::BindRepeating(&BrowserSidebarHostView::ActivateLocalOnlyTab,
                              weak_host, tab, device_name,
                              remote_actions_available &&
                                  device_type == sync::DeviceType::kMacDesktop);
    }
    actions.take_over = base::BindRepeating(
        [](base::WeakPtr<BrowserSidebarHostView> host,
           sync::RemoteTabRecord remote_tab) {
          if (!host || !remote_tab.tree_node_id ||
              !host->OpenRemoteTab(remote_tab)) {
            return;
          }
          // Opening one pane opens its whole split, so the split is saved as
          // one unit too instead of leaving it half saved, half temporary.
          for (const base::Uuid& id : host->session_bridge_->GetArchivePageGroup(
                   *remote_tab.tree_node_id)) {
            if (auto* open_tab =
                    host->session_bridge_->FindTabByTreeNodeId(id)) {
              std::ignore = host->session_bridge_->SaveTabAtWorkspaceRoot(
                  open_tab->GetBrowserWindowInterface(), open_tab);
            }
          }
        },
        weak_host);
    // Desktop has no Ed25519 signing identity; focus_remote stays null.
    actions.select = base::BindRepeating(
        [](base::WeakPtr<BrowserSidebarHostView> host,
           const sync::RemoteTabRecord& r, const ui::MouseEvent& e) {
          return host && host->OnRemoteTabMultiSelect(r, e);
        },
        weak_host);
    actions.show_multi_select_menu = base::BindRepeating(
        [](base::WeakPtr<BrowserSidebarHostView> host,
           const sync::RemoteTabRecord& remote_tab,
           const gfx::Point& screen_point,
           ui::mojom::MenuSourceType source_type) {
          return host && remote_tab.tree_node_id.has_value() &&
                 host->ShowMultiSelectionMenu(*remote_tab.tree_node_id,
                                              screen_point, source_type);
        },
        weak_host);
    if (!search_active) {
      actions.delete_tab = base::BindRepeating(
          &BrowserSidebarHostView::DeleteRemoteTab, weak_host);
    }
    actions.clear_multi_selection = base::BindRepeating(
        [](base::WeakPtr<BrowserSidebarHostView> host) {
          if (host && host->tree_view_) {
            host->tree_view_->ClearMultiSelection();
          }
        },
        weak_host);
    remote_ids.push_back(tab.tree_node_id && tab.tree_node_id->is_valid()
                             ? *tab.tree_node_id
                             : tab.id);
    if (tab.tree_node_id && IsRemoteTabSelected(*tab.tree_node_id)) {
      remote_status.append(SyncText(u" · Auf anderem Gerät aktiv",
                                    u" · Active on another device"));
    }
    remote_rows.push_back(CreateRemoteTabRowView(
        {.tab = tab,
         .device_type = device_type,
         .device_name = std::move(device_name),
         .workspace_name = std::move(workspace_name),
         .relative_activity =
             ui::TimeFormat::Simple(ui::TimeFormat::FORMAT_ELAPSED,
                                    ui::TimeFormat::LENGTH_SHORT, elapsed),
         .remote_status = std::move(remote_status),
         .favicon = is_local_only_placeholder ? ui::ImageModel()
                                              : GetFaviconForUrl(remote_url),
         .remote_actions_available = remote_actions_available,
         .selected_elsewhere =
             tab.tree_node_id && IsRemoteTabSelected(*tab.tree_node_id),
         .is_local_only_placeholder = is_local_only_placeholder},
        std::move(actions)));
  };

  std::set<base::Uuid> handled_tree_node_ids;
  for (const sync::RemoteTabRecord& tab : device_tabs_snapshot_.remote_tabs) {
    // Provider data is untrusted at the final presentation boundary too.
    const GURL remote_url(tab.url);
    const bool is_local_only =
        tab.target_kind == sync::SharedTabTargetKind::kLocalOnly;
    if (HasProjectedSharedPage(tab) || tab.tombstone ||
        (is_local_only ? !tab.url.empty() || !tab.local_scheme.has_value()
                       : !remote_url.is_valid() ||
                             !remote_url.SchemeIsHTTPOrHTTPS() ||
                             remote_url.has_username() ||
                             remote_url.has_password())) {
      continue;
    }
    if (!search_active && active_workspace.has_value() &&
        tab.workspace_id.has_value() && *tab.workspace_id != *active_workspace) {
      continue;
    }
    if (search_active &&
        !discovery_state_.device_tab_ids.contains(
            base::StrCat({tab.device_id.AsLowercaseString(), ":",
                          tab.id.AsLowercaseString()}))) {
      continue;
    }
    if (tab.tree_node_id && tab.tree_node_id->is_valid() &&
        !handled_tree_node_ids.insert(*tab.tree_node_id).second) {
      continue;
    }
    add_remote_row(tab, remote_url, is_local_only);
  }

  // Remote temporary pages synced via TabTreeStore may exist without a live
  // RemoteTabRecord (e.g. while the other device is offline). Keep those it
  // still lists as open visible in the temporary section rather than "Saved".
  if (controller_ && session_bridge_ && session_bridge_->is_ready() &&
      profile_sync_service_) {
    const SidebarTreeViewModel& tree_model = controller_->view_model();
    const std::set<base::Uuid> restored_archive_pages =
        session_bridge_->GetRestoredArchivePageIds();
    for (const SidebarTreeViewModel::Row& row : tree_model.rows()) {
      const tab_tree::TreeNode* const node = tree_model.GetNode(row.node_id);
      if (!node || !node->is_temporary ||
          node->target_kind == sync::SharedTabTargetKind::kLocalOnly ||
          handled_tree_node_ids.contains(node->id)) {
        continue;
      }
      const std::optional<base::Uuid> creator =
          profile_sync_service_->GetSharedTabProvenance(node->id)
              .creation_device;
      const SavedRowRuntimeFacts facts{
          .has_live_tab =
              session_bridge_->FindTabByTreeNodeId(node->id) != nullptr,
          .archived =
              session_bridge_->tab_tree_store() &&
              session_bridge_->tab_tree_store()->IsNodeArchived(node->id),
          .created_on_other_device =
              creator.has_value() &&
              *creator != profile_sync_service_->local_device_id(),
          .open_on_other_device = std::ranges::binary_search(
              device_tabs_snapshot_.remote_open_page_ids, node->id),
          .restored_from_archive = restored_archive_pages.contains(node->id)};
      if (!ShouldPresentRemoteTemporaryPageRow(*node, facts)) {
        continue;
      }
      if (search_active && !tree_model.IsSearchMatch(node->id)) {
        continue;
      }
      const GURL remote_url = node->url;
      if (!remote_url.is_valid() || !remote_url.SchemeIsHTTPOrHTTPS() ||
          remote_url.has_username() || remote_url.has_password()) {
        continue;
      }
      sync::RemoteTabRecord synthesized;
      synthesized.id = node->id;
      synthesized.tree_node_id = node->id;
      synthesized.device_id = *creator;
      synthesized.workspace_id = node->workspace_id;
      synthesized.url = remote_url.spec();
      synthesized.title =
          base::UTF16ToUTF8(tab_tree::GetSharedPageTitle(*node));
      synthesized.opened_at = node->created_at;
      synthesized.last_active = node->modified_at;
      synthesized.pinned = false;
      add_remote_row(synthesized, remote_url, false);
    }
  }
  if (!canonical_temporary_ids.empty() && remote_ids.size() > 1u) {
    const std::vector<base::Uuid> canonical_remote_ids =
        OrderRemoteTemporaryTabsByCanonicalTree(remote_ids,
                                                 canonical_temporary_ids);
    std::vector<base::Uuid> ordered_ids;
    std::vector<std::unique_ptr<views::View>> ordered_rows;
    ordered_ids.reserve(remote_ids.size());
    ordered_rows.reserve(remote_rows.size());
    for (const base::Uuid& id : canonical_remote_ids) {
      const auto it = std::ranges::find(remote_ids, id);
      if (it == remote_ids.end()) {
        continue;
      }
      const size_t index = static_cast<size_t>(it - remote_ids.begin());
      ordered_ids.push_back(remote_ids[index]);
      ordered_rows.push_back(std::move(remote_rows[index]));
    }
    remote_ids = std::move(ordered_ids);
    remote_rows = std::move(ordered_rows);
  }
  const std::vector<TemporaryRowOrderEntry> empty_order;
  const std::vector<TemporaryRowOrderEntry>& previous_order =
      active_workspace.has_value() &&
              temporary_row_order_by_workspace_.contains(*active_workspace)
          ? temporary_row_order_by_workspace_.at(*active_workspace)
          : empty_order;
  const std::vector<TemporaryRowOrderEntry> canonical_previous_order =
      BuildCanonicalTemporaryRowAnchors(previous_order,
                                        canonical_temporary_ids);
  const std::vector<MergedTemporaryRowRef> merged =
      MergeTemporarySidebarRows(canonical_previous_order, live_units,
                                remote_ids);
  // A split that is open on another device is one row here as well, at the
  // position of its topmost pane. Search keeps listing the matching pages.
  std::vector<std::vector<size_t>> remote_splits;
  std::vector<split_tabs::SplitTabVisualData> remote_split_visuals;
  if (!search_active) {
    std::vector<std::vector<base::Uuid>> members;
    for (const auto& split : runtime_refresh_.stored_splits) {
      members.push_back(split.topology.member_ids);
    }
    remote_splits = FindRemoteTemporarySplitRows(remote_ids, members);
    for (const std::vector<size_t>& panes : remote_splits) {
      const auto split = std::ranges::find_if(
          runtime_refresh_.stored_splits, [&](const auto& candidate) {
            return std::ranges::equal(
                candidate.topology.member_ids, panes, {}, {},
                [&](size_t pane) { return remote_ids[pane]; });
          });
      CHECK(split != runtime_refresh_.stored_splits.end());
      remote_split_visuals.push_back(session::SplitVisuals(*split));
    }
  }
  size_t view_position = 0;
  for (const MergedTemporaryRowRef& ref : merged) {
    if (ref.kind == MergedTemporaryRowRef::Kind::kRemote) {
      const auto split =
          std::ranges::find_if(remote_splits, [&](const auto& panes) {
            return std::ranges::contains(panes, ref.index);
          });
      std::unique_ptr<views::View> row;
      if (split == remote_splits.end()) {
        row = std::move(remote_rows[ref.index]);
      } else if (remote_rows[ref.index]) {
        std::vector<std::unique_ptr<views::View>> panes;
        for (const size_t pane : *split) {
          panes.push_back(std::move(remote_rows[pane]));
        }
        row = CreateOpenTabSplitRowView(
            std::move(panes),
            remote_split_visuals[split - remote_splits.begin()]);
      } else {
        continue;  // Already part of the shared row above.
      }
      open_tabs_container_->AddChildViewAt(std::move(row), view_position);
    }
    ++view_position;
  }
  if (!search_active && active_workspace.has_value()) {
    const bool retain_missing_store_node = [&]() {
      if (!profile_sync_service_) {
        return false;
      }
      const sync::SharedTabSyncState& sync_state =
          profile_sync_service_->shared_tab_sync_state();
      return !sync_state.projection_ready &&
             (sync_state.issue == sync::SharedTabSyncIssue::kBootstrapPending ||
              sync_state.issue == sync::SharedTabSyncIssue::kRecoveryPending ||
              sync_state.issue == sync::SharedTabSyncIssue::kNativeNotReady);
    }();
    const std::set<base::Uuid> restored_archive_pages =
        session_bridge_ && session_bridge_->is_ready()
            ? session_bridge_->GetRestoredArchivePageIds()
            : std::set<base::Uuid>();
    const auto should_retain_absent_node = [&](const base::Uuid& node_id) {
      if (!session_bridge_ || !session_bridge_->is_ready() ||
          !session_bridge_->tab_tree_store()) {
        return true;
      }
      tab_tree::TreeNode page;
      if (session_bridge_->tab_tree_store()->GetNode(node_id, &page) !=
          tab_tree::TabTreeStore::Result::kOk) {
        return retain_missing_store_node;
      }
      return !page.tombstone &&
             page.type == tab_tree::TreeNodeType::kSavedPage &&
             page.is_temporary && !page.parent_id.has_value() &&
             page.workspace_id == *active_workspace &&
             !session_bridge_->tab_tree_store()->IsNodeArchived(page.id) &&
             !restored_archive_pages.contains(page.id);
    };
    temporary_row_order_by_workspace_[*active_workspace] =
        BuildRetainedTemporaryRowOrder(canonical_previous_order, merged,
                                       live_units, remote_ids,
                                       should_retain_absent_node);
  }
  // Like Arc, a tab from another device is an ordinary row marked by its
  // device icon inside the unified temporary list rather than a separate block.
  remote_tabs_header_->SetVisible(false);
  remote_tabs_container_->SetVisible(false);
  remote_tabs_container_->InvalidateLayout();
  open_tabs_header_->SetVisible(!open_tabs_container_->children().empty() &&
                                !search_active);
  site_groups_->Arrange(search_active, tab_strip_model_
                                           ? tab_strip_model_->GetActiveTab()
                                           : nullptr);
  open_row_motion_->OnRowsRebuilt(controller_->view_model().workspace_id(),
                                  search_active);
  open_tabs_container_->InvalidateLayout();
}

int BrowserSidebarHostView::ComputeTemporaryPageInsertIndex(
    const tab_tree::TreeNode& page) {
  if (!tab_strip_model_ || !session_bridge_ || !page.is_temporary ||
      page.parent_id.has_value()) {
    return -1;
  }
  const std::optional<base::Uuid> active_workspace =
      controller_ ? controller_->view_model().workspace_id() : std::nullopt;
  const std::optional<base::Uuid> target_workspace =
      page.workspace_id.is_valid() ? std::make_optional(page.workspace_id)
                                   : active_workspace;
  const std::set<tabs::TabInterface*> tree_parented_tabs =
      controller_ ? CollectTreeParentedTabsForPresentation(target_workspace)
                  : std::set<tabs::TabInterface*>();
  const std::vector<LiveTemporaryRowUnit> live_units =
      CollectLiveTemporaryRowUnitsFromTabStrip(
          tab_strip_model_, session_bridge_, browser_, tree_parented_tabs,
          target_workspace);
  const int first_non_pinned_index =
      tab_strip_model_->IndexOfFirstNonPinnedTab();
  int fallback_index = -1;
  for (const LiveTemporaryRowUnit& unit : live_units) {
    if (!unit.pinned && unit.first_tab_strip_index >= 0) {
      fallback_index =
          std::max(unit.first_tab_strip_index, first_non_pinned_index);
      break;
    }
  }
  const std::vector<TemporaryRowOrderEntry> empty_order;
  const std::vector<TemporaryRowOrderEntry>& previous_order =
      target_workspace.has_value() &&
              temporary_row_order_by_workspace_.contains(*target_workspace)
          ? temporary_row_order_by_workspace_.at(*target_workspace)
          : empty_order;
  return ComputeRemoteTabInsertIndex(previous_order, live_units, page.id,
                                     fallback_index, first_non_pinned_index);
}

void BrowserSidebarHostView::ActivateLocalOnlyTab(
    const sync::RemoteTabRecord& tab,
    const std::u16string& device_name,
    bool can_ask_device) {
  const auto open = [this](const GURL& url) {
    NavigateParams params(browser_, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    ::Navigate(&params);
    ScheduleCloseSidebarDiscoveryAfterActivation();
  };
  const auto settings =
      tab.local_scheme == "chrome"
          ? tab_tree::SettingsPageForSharedTitle(base::UTF8ToUTF16(tab.title))
          : std::nullopt;
  if (settings) {
    open(tab_tree::SettingsPageUrl(*settings));
    return;
  }
  const bool is_file = tab.local_scheme == "file";
  auto* const previews =
      is_file && can_ask_device && tab.tree_node_id
          ? live_preview::LivePreviewServiceFactory::GetForProfile(
                browser_->GetProfile())
          : nullptr;
  if (previews) {
    previews->AllowStart(*tab.tree_node_id, tab.device_id);
    open(live_preview::LivePreviewService::PreviewUrl(*tab.tree_node_id,
                                                      tab.device_id));
    return;
  }
  toast::Show(browser_,
              is_file ? toast::Event::kFileOnOtherDevice
                      : toast::Event::kInternalPageOnOtherDevice,
              device_name);
}

bool BrowserSidebarHostView::OpenRemoteTab(sync::RemoteTabRecord tab) {
  if (tab.target_kind == sync::SharedTabTargetKind::kLocalOnly ||
      !tab.tree_node_id || !session_bridge_ || !session_bridge_->is_ready()) {
    return false;
  }
  tab_tree::TreeNode page;
  if (session_bridge_->tab_tree_store()->GetNode(*tab.tree_node_id, &page) !=
          tab_tree::TabTreeStore::Result::kOk ||
      page.tombstone) {
    return false;  // Wait for its actual Page, never copy a URL into a new ID.
  }
  // Materializes at the monotonic TabStripModel slot matching the row's visual
  // position so clicking a remote temporary tab opens it in place.
  return OpenPageWithSplit(page);
}

void BrowserSidebarHostView::OnAhoiDeviceTabsChanged(
    const sync::DeviceTabsSnapshot& snapshot) {
  const base::Uuid local_device_id =
      profile_sync_service_ ? profile_sync_service_->local_device_id()
                            : base::Uuid();
  const bool presentation_changed = HasRemoteDeviceTabsPresentationChange(
      device_tabs_snapshot_, snapshot, local_device_id);
  device_tabs_snapshot_ = snapshot;
  if (!presentation_changed) {
    return;
  }
  PublishDeviceTabCommands();
  RefreshRemoteTabSelection();
}

}  // namespace ahoi::sidebar
