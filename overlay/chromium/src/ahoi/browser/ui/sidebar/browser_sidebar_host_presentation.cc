// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/extensions/tab_group_sidebar_adapter_views.h"
#include "ahoi/browser/memory/tab_sleeping.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/sync_policy.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_open_row_continuity.h"
#include "ahoi/browser/ui/sidebar/sidebar_opening_page.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_saved_row_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/sidebar/sidebar_workspace_dots_view.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/bookmarks/bookmark_utils.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/alert/tab_alert_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

bool BrowserSidebarHostView::SetSidebarPresentationMode(
    SidebarPresentationMode mode) {
  if (!browser_ || !browser_->GetProfile() ||
      !SetPresentationMode(browser_->GetProfile()->GetPrefs(), mode)) {
    return false;
  }
  const bool applied = BrowserView::GetBrowserViewForBrowser(browser_.get())
                           ->SetAhoiSidebarPresentationMode(mode);
  if (applied) {
    PresentSidebarVisibilityAction();
    if (appearance_signal_source_) {
      OnAppearanceChanged(appearance_signal_source_->policy());
    }
  }
  return applied;
}

bool BrowserSidebarHostView::ToggleFloatingSidebar() {
  const SidebarPresentationMode current =
      BrowserView::GetBrowserViewForBrowser(browser_.get())
          ->GetAhoiSidebarPresentationMode();
  if (current == SidebarPresentationMode::kHidden) {
    return SetSidebarPresentationMode(
        GetVisibleModeBeforeHidden(*browser_->GetProfile()->GetPrefs()));
  }
  return SetSidebarPresentationMode(current ==
                                            SidebarPresentationMode::kFloating
                                        ? SidebarPresentationMode::kDocked
                                        : SidebarPresentationMode::kFloating);
}

bool BrowserSidebarHostView::ToggleSidebarVisibility() {
  const SidebarPresentationMode current =
      BrowserView::GetBrowserViewForBrowser(browser_.get())
          ->GetAhoiSidebarPresentationMode();
  if (current == SidebarPresentationMode::kHidden) {
    return RestoreSidebar();
  }
  return SetSidebarPresentationMode(SidebarPresentationMode::kHidden);
}

bool BrowserSidebarHostView::RestoreSidebar() {
  if (BrowserView::GetBrowserViewForBrowser(browser_.get())
          ->GetAhoiSidebarPresentationMode() !=
      SidebarPresentationMode::kHidden) {
    return false;
  }
  return SetSidebarPresentationMode(
      GetVisibleModeBeforeHidden(*browser_->GetProfile()->GetPrefs()));
}

void BrowserSidebarHostView::OnSidebarHeaderActionPressed(
    bool toggle_visibility,
    const ui::Event&) {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&BrowserSidebarHostView::RunSidebarHeaderAction,
                     weak_ptr_factory_.GetWeakPtr(), toggle_visibility));
}

void BrowserSidebarHostView::RunSidebarHeaderAction(bool toggle_visibility) {
  const SidebarPresentationMode current =
      BrowserView::GetBrowserViewForBrowser(browser_.get())
          ->GetAhoiSidebarPresentationMode();
  if (current == SidebarPresentationMode::kHidden) {
    // A hidden sidebar shows its header only while it is revealed at the
    // window edge. There the visibility button pins it again in the docked or
    // floating mode it had before hiding, as the keyboard shortcut and the
    // menu command do (#106 K1). Reapplying the hidden mode would only close
    // the temporary overlay. The dock/floating button restores a stable
    // docked surface before it can toggle presentation again.
    std::ignore = toggle_visibility ? RestoreSidebar()
                                    : SetSidebarPresentationMode(
                                          SidebarPresentationMode::kDocked);
    return;
  }
  std::ignore =
      toggle_visibility ? ToggleSidebarVisibility() : ToggleFloatingSidebar();
}

bool BrowserSidebarHostView::OnKeyPressed(const ui::KeyEvent& event) {
  const int flags = event.flags();
  const bool command_or_control =
      (flags & ui::EF_COMMAND_DOWN) || (flags & ui::EF_CONTROL_DOWN);
  const bool shift = flags & ui::EF_SHIFT_DOWN;
  if (event.key_code() == ui::VKEY_ESCAPE && discovery_view_ &&
      discovery_view_->is_open()) {
    return discovery_view_->CloseOrClear();
  }
  if (command_or_control && shift && event.key_code() == ui::VKEY_S) {
    return ToggleFloatingSidebar();
  }
  if (command_or_control && shift && event.key_code() == ui::VKEY_H) {
    return ToggleSidebarVisibility();
  }
  return views::View::OnKeyPressed(event);
}

bool BrowserSidebarHostView::IsSavedPageBookmarked(
    const tab_tree::TreeNode& node) const {
  if (node.type != tab_tree::TreeNodeType::kSavedPage) {
    return false;
  }
  tabs::TabInterface* tab = session_bridge_->FindTabByTreeNodeId(node.id);
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  return IsUrlBookmarked(contents ? chrome::GetURLToBookmark(contents)
                                  : node.url);
}

void BrowserSidebarHostView::RefreshThumbnailCache() {
  if (!tab_strip_model_) {
    thumbnails_.ResetLiveCache();
    return;
  }

  // Subscriptions open lazily on hover/drag/preview; only prune closed tabs.
  std::set<int> live_handles;
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (tab) {
      live_handles.insert(tab->GetHandle().raw_value());
    }
  }
  for (auto it = thumbnails_.tab_cache.begin();
       it != thumbnails_.tab_cache.end();) {
    if (live_handles.contains(it->first)) {
      ++it;
      continue;
    }
    thumbnails_.active_subscription_handles.erase(it->first);
    thumbnails_.tab_cache_recency.erase(it->first);
    it = thumbnails_.tab_cache.erase(it);
  }
}

std::vector<gfx::ImageSkia> BrowserSidebarHostView::GetCachedDragThumbnails(
    const std::vector<tabs::TabInterface*>& tabs) const {
  std::vector<gfx::ImageSkia> thumbnails;
  thumbnails.reserve(tabs.size());
  for (tabs::TabInterface* tab : tabs) {
    if (!tab) {
      thumbnails.emplace_back();
      continue;
    }
    const auto it = thumbnails_.tab_cache.find(tab->GetHandle().raw_value());
    if (it != thumbnails_.tab_cache.end() && !it->second->image().isNull() &&
        !it->second->image().size().IsEmpty()) {
      thumbnails.push_back(it->second->image());
    } else {
      // Preserve the split member count even while one member still awaits
      // an asynchronous thumbnail; the preview header can then show a
      // truthful multi-tab indicator and use the favicon/title fallback.
      thumbnails.emplace_back();
    }
  }
  return thumbnails;
}

void BrowserSidebarHostView::RefreshRuntimePresentation(
    bool refresh_auxiliary) {
  bool structure_dirty = false;
  if (!runtime_refresh_.gate.BeginRefresh(IsSidebarDragActive(),
                                          &structure_dirty)) {
    // Thumbnail capture, media state and remote-tab updates are asynchronous.
    // Rebuilding here would RemoveAllChildViews(), destroy the native drag
    // source and make the group/split targets flash away mid-gesture.
    return;
  }
  runtime_refresh_.coalesce_timer.Stop();
  if (auto* groups = session_bridge_->GetTabGroupSidebarAdapter(browser_)) {
    const auto workspace = controller_->view_model().workspace_id();
    if (workspace && groups->IsTitleEditing(*workspace)) {
      // Enter/Escape, focus loss or losing the group releases this editor.
      // A favicon/title refresh must not discard a user's unfinished rename.
      return;
    }
  }
  ++runtime_refresh_.generation;  // Invalidate queued constructor refreshes.
  auto stored_splits = session_bridge_->GetStoredSplits();
  structure_dirty |= stored_splits != runtime_refresh_.stored_splits;
  runtime_refresh_.stored_splits = std::move(stored_splits);
  if (!tab_strip_model_ || !open_tabs_container_ || !open_tabs_header_) {
    return;
  }
  SidebarWorkspaceDotsView::RefreshInHost(*this);
  // Preserve the keyboard selection by ID before replacing row pointers.
  std::optional<SidebarDiscoveryPrimaryResult> primary_result_before_refresh;
  if (discovery_state_.primary_selection.has_value() &&
      *discovery_state_.primary_selection <
          discovery_state_.primary_results.size()) {
    primary_result_before_refresh = discovery_state_.primary_results
        [*discovery_state_.primary_selection];
    primary_result_before_refresh->row = nullptr;
  }
  ClearSidebarDiscoveryPrimarySelection(/*restore_tree_selection=*/false);
  if (runtime_refresh_.auxiliary_ready && refresh_auxiliary) {
    RefreshThumbnailCache();
    RefreshMediaTrackers();
    PublishLocalDeviceTabs();
    PublishDeviceTabCommands();
  }
  SidebarOpenRowContinuity row_continuity(*open_tabs_container_);
  site_groups_->Clear();
  open_tabs_container_->RemoveAllChildViews();
  const std::optional<base::Uuid> active_workspace =
      controller_->view_model().workspace_id();

  const bool search_active = !discovery_state_.query.empty();
  const SidebarTreeViewModel& tree_model = controller_->view_model();
  const std::set<tabs::TabInterface*> tree_parented_tabs =
      search_active ? std::set<tabs::TabInterface*>()
                    : CollectTreeParentedTabsForPresentation(active_workspace);

  auto* const group_adapter =
      session_bridge_->GetTabGroupSidebarAdapter(browser_);
  const auto native_groups = group_adapter && active_workspace
      ? group_adapter->ReadGroups(*active_workspace)
      : std::vector<extensions::SidebarTabGroup>();
  std::set<tabs::TabInterface*> native_group_members;
  for (const auto& group : native_groups) {
    for (const auto& member : group.members) {
      if (member) {
        native_group_members.insert(member.get());
      }
    }
  }
  std::map<tab_groups::TabGroupId, views::View*> group_contents;
  const auto parent_for_tab = [&](tabs::TabInterface* tab) -> views::View* {
    for (const auto& group : native_groups) {
      if (tab->GetGroup() != group.id || !native_group_members.contains(tab)) {
        continue;
      }
      if (const auto existing = group_contents.find(group.id);
          existing != group_contents.end()) {
        return existing->second;
      }
      views::View* contents = nullptr;
      open_tabs_container_->AddChildView(extensions::CreateTabGroupSidebarFolder(
          group_adapter->GetWeakPtr(), group, !discovery_state_.query.empty(),
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host,
                 const drag::SidebarTabDragPayload& payload) {
                tabs::TabInterface* resolved = nullptr;
                if (host && payload.is_valid()) {
                  resolved = payload.saved_node_id
                      ? host->session_bridge_->FindTabByTreeNodeId(
                            *payload.saved_node_id)
                      : host->FindRuntimeTab(*payload.runtime_tab_handle);
                }
                return resolved ? resolved->GetWeakPtr()
                                : base::WeakPtr<tabs::TabInterface>();
              }, weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              &BrowserSidebarHostView::ClearDropTargetPresentation,
              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host) {
                if (host) {
                  host->OnSidebarDragStateChanged(std::nullopt);
                  host->OnTemporaryTabDragStateChanged(std::nullopt);
                }
              }, weak_ptr_factory_.GetWeakPtr()), &contents));
      group_contents.emplace(group.id, contents);
      return contents;
    }
    return open_tabs_container_;
  };
  const auto is_visible_open_tab =
      [this, &active_workspace, &native_group_members,
       &tree_parented_tabs](tabs::TabInterface* tab) {
        // Treeparent is the explicit organization destination. Existing
        // native group data stays untouched; only one row owns each tab.
        if (tree_parented_tabs.contains(tab)) {
          return false;
        }
        if (!tab || (session_bridge_->FindTreeNodeIdForTab(tab).has_value() &&
                     !native_group_members.contains(tab))) {
          return false;
        }
        const std::optional<base::Uuid> tab_workspace =
            session_bridge_->GetWorkspaceForTab(tab);
        return !active_workspace.has_value() || !tab_workspace.has_value() ||
               active_workspace == tab_workspace;
      };
  const auto is_visible_workspace_tab =
      [this, &active_workspace](tabs::TabInterface* tab) {
        if (!tab) {
          return false;
        }
        const std::optional<base::Uuid> tab_workspace =
            session_bridge_->GetWorkspaceForTab(tab);
        return !active_workspace.has_value() || !tab_workspace.has_value() ||
               active_workspace == tab_workspace;
      };
  const auto is_search_match_tab = [this,
                                    search_active](tabs::TabInterface* tab) {
    if (!search_active) {
      return true;
    }
    if (!tab) {
      return false;
    }
    if (const std::optional<base::Uuid> saved_node_id =
            session_bridge_->FindTreeNodeIdForTab(tab);
        saved_node_id.has_value()) {
      return controller_->view_model().IsSearchMatch(*saved_node_id);
    }
    return discovery_state_.runtime_tab_handles.contains(
        tab->GetHandle().raw_value());
  };
  const bool unread_badges = appearance::IsSidebarUnreadBadgeEnabled(
      *browser_->GetProfile()->GetPrefs());
  const auto create_open_tab_row = [this, search_active,
                                    unread_badges](tabs::TabInterface* tab) {
    const std::optional<base::Uuid> saved_node_id =
        session_bridge_->FindTreeNodeIdForTab(tab);
    const auto shared_id = session_bridge_->FindSharedTreeNodeIdForTab(tab);
    auto status = GetTabAlertStatusText(tab);
    ui::ImageModel origin_badge;
    const bool remote_selected = shared_id && IsRemoteTabSelected(*shared_id);
    if (shared_id && (!saved_node_id || remote_selected)) {
      origin_badge = GetSharedTabOriginIcon(*shared_id);
      if (!status.empty()) {
        status += u" — ";
      }
      status += GetSharedTabOriginText(*shared_id, !saved_node_id);
    }
    const bool bookmarked =
        tab->GetContents() &&
        IsUrlBookmarked(chrome::GetURLToBookmark(tab->GetContents()));
    if (bookmarked) {
      if (!status.empty()) {
        status += u" — ";
      }
      status += l10n_util::GetStringUTF16(
          IDS_NTP_MODULES_HISTORY_CLUSTERS_BOOKMARKED);
    }
    OpenTabLook look = GetOpenTabLook(tab, session_bridge_->tab_tree_store(),
                                      shared_id, favicon_cache_);
    auto row = CreateOpenTabRowView(
        tab, saved_node_id, std::move(look.favicon), GetMediaAlertForTab(tab),
        std::move(status), tab == tab_strip_model_->GetActiveTab(),
        ahoi::memory::IsTabSleeping(tab), /*drag_enabled=*/!search_active,
        base::BindRepeating(&BrowserSidebarHostView::ActivateRuntimeTab,
                            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(&BrowserSidebarHostView::CloseRuntimeTab,
                            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               base::WeakPtr<tabs::TabInterface> tab) {
              return host ? host->GetRuntimeTabPreviewThumbnails(tab)
                          : std::vector<gfx::ImageSkia>();
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(&BrowserSidebarHostView::OnRuntimeTabHoverChanged,
                            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(&BrowserSidebarHostView::OnSidebarDragStateChanged,
                            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            &BrowserSidebarHostView::OnTemporaryTabDragStateChanged,
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            &BrowserSidebarHostView::ClaimDropTargetPresentation,
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               std::optional<base::Uuid> source_node_id,
               std::optional<int> source_runtime_handle,
               base::WeakPtr<tabs::TabInterface> target,
               OpenTabDropPosition position) {
              return host && host->CanDropOnRuntimeTab(source_node_id,
                                                       source_runtime_handle,
                                                       target, position);
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               std::optional<base::Uuid> source_node_id,
               std::optional<int> source_runtime_handle,
               base::WeakPtr<tabs::TabInterface> target,
               OpenTabDropPosition position) {
              if (!host || !host->DropOnRuntimeTab(source_node_id,
                                                   source_runtime_handle,
                                                   target, position)) {
                return false;
              }
              if (host && source_runtime_handle &&
                  (position == OpenTabDropPosition::kBefore ||
                   position == OpenTabDropPosition::kAfter)) {
                host->site_groups_->OnTabDropped(*source_runtime_handle,
                                                 target.get());
              }
              return true;
            },
            weak_ptr_factory_.GetWeakPtr()),
        this, std::move(origin_badge), bookmarked,
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               base::WeakPtr<tabs::TabInterface> tab,
               const ui::MouseEvent& event) {
              return host && host->OnRuntimeMultiSelect(tab, event);
            },
            weak_ptr_factory_.GetWeakPtr()),
        unread_badges, std::move(look.title));
    if (remote_selected) {
      row->SetBorder(CreateRemoteSelectionDot());
    }
    return row;
  };

  // Rebuild open rows, including saved members of native groups, from Chromium's
  // authoritative SplitTabData. Walking the tab strip keeps split and
  // ordinary rows in Chromium pane order without adjacency inference.
  std::set<tabs::TabInterface*> presented_temporary_tabs;
  // A native TabInterface pointer is normally stable, but a drag can overlap
  // a WebContents/session reconciliation frame where a wrapper is rebound.
  // Keep the process-local handle as the final identity guard so one runtime
  // tab cannot briefly render twice in the temporary section during a move.
  std::set<int> presented_temporary_handles;
  std::set<base::Uuid> mixed_split_saved_nodes;
  // Root/mismatched split units keep their runtime projection; parented
  // units use existing tree rows, without an implicit Save conversion.
  for (tabs::TabInterface* tab : *tab_strip_model_) {
    if (is_visible_open_tab(tab)) {
      if (const auto id = session_bridge_->FindSharedTreeNodeIdForTab(tab)) {
        mixed_split_saved_nodes.insert(*id);
      }
    }
  }
  for (int index = 0; index < tab_strip_model_->count(); ++index) {
    tabs::TabInterface* tab = tab_strip_model_->GetTabAtIndex(index);
    if (!is_visible_open_tab(tab)) {
      continue;
    }
    const int tab_handle = tab->GetHandle().raw_value();
    if (presented_temporary_tabs.contains(tab) ||
        presented_temporary_handles.contains(tab_handle)) {
      continue;
    }

    const split_tabs::SplitTabData* split_data =
        tab->GetSplit().has_value()
            ? tab_strip_model_->GetSplitData(*tab->GetSplit())
            : nullptr;
    if (split_data && split_data->visual_data()) {
      const std::vector<tabs::TabInterface*> split_tabs =
          split_data->ListTabs();
      size_t saved_member_count = 0;
      for (tabs::TabInterface* pane : split_tabs) {
        saved_member_count +=
            session_bridge_->FindTreeNodeIdForTab(pane).has_value() ? 1u : 0u;
      }
      const bool all_members_are_visible_temporary =
          split_tabs.size() >= 2 &&
          std::ranges::all_of(split_tabs, is_visible_open_tab);
      const bool is_visible_mixed_split =
          split_tabs.size() >= 2 && saved_member_count > 0 &&
          saved_member_count < split_tabs.size() &&
          std::ranges::all_of(split_tabs, is_visible_workspace_tab);
      if (all_members_are_visible_temporary || is_visible_mixed_split) {
        if (search_active &&
            !std::ranges::any_of(split_tabs, is_search_match_tab)) {
          // A split is one visual and interaction unit. Mark its temporary
          // members as visited even when the complete unit is filtered out so
          // a later pane cannot leak back as a detached ordinary row.
          for (tabs::TabInterface* split_tab : split_tabs) {
            if (is_visible_open_tab(split_tab)) {
              presented_temporary_tabs.insert(split_tab);
              presented_temporary_handles.insert(
                  split_tab->GetHandle().raw_value());
            }
          }
          continue;
        }
        std::vector<std::unique_ptr<views::View>> split_rows;
        split_rows.reserve(split_tabs.size());
        for (tabs::TabInterface* split_tab : split_tabs) {
          split_rows.push_back(create_open_tab_row(split_tab));
          if (const std::optional<base::Uuid> saved_node_id =
                  session_bridge_->FindTreeNodeIdForTab(split_tab);
              saved_node_id.has_value()) {
            mixed_split_saved_nodes.insert(*saved_node_id);
          }
          presented_temporary_tabs.insert(split_tab);
          presented_temporary_handles.insert(split_tab->GetHandle().raw_value());
        }
        const std::optional<split_tabs::SplitTabId> split_id = tab->GetSplit();
        CHECK(split_id.has_value());
        parent_for_tab(tab)->AddChildView(CreateOpenTabSplitRowView(
            std::move(split_rows), *split_data->visual_data(),
            base::BindRepeating(
                [](base::WeakPtr<BrowserSidebarHostView> host,
                   split_tabs::SplitTabId id, size_t divider_index,
                   double ratio, bool done_resizing) {
                  return host && host->ResizeSidebarSplit(id, divider_index,
                                                          ratio, done_resizing);
                },
                weak_ptr_factory_.GetWeakPtr(), *split_id)));
        continue;
      }
    }

    presented_temporary_tabs.insert(tab);
    presented_temporary_handles.insert(tab_handle);
    if (!is_search_match_tab(tab)) {
      continue;
    }
    parent_for_tab(tab)->AddChildView(create_open_tab_row(tab));
  }
  // A closed temporary tab of an unrestored session is not a saved row; see
  // ShouldHideClosedTemporaryPageRow. Hiding it is presentation-only, so a
  // later session restore that binds its tab brings it back under "Open tabs".
  const std::set<base::Uuid> restored_archive_pages =
      session_bridge_->GetRestoredArchivePageIds();
  for (const SidebarTreeViewModel::Row& row : tree_model.rows()) {
    const tab_tree::TreeNode* const node = tree_model.GetNode(row.node_id);
    if (!node || !node->is_temporary) {
      continue;
    }
    const std::optional<base::Uuid> creator =
        profile_sync_service_
            ? profile_sync_service_->GetSharedTabProvenance(node->id)
                  .creation_device
            : std::nullopt;
    const SavedRowRuntimeFacts facts{
        .has_live_tab =
            session_bridge_->FindTabByTreeNodeId(node->id) != nullptr,
        .archived = session_bridge_->tab_tree_store() &&
                    session_bridge_->tab_tree_store()->IsNodeArchived(node->id),
        .created_on_other_device =
            creator.has_value() &&
            *creator != profile_sync_service_->local_device_id(),
        .restored_from_archive = restored_archive_pages.contains(node->id)};
    if (ShouldHideClosedTemporaryPageRow(*node, facts)) {
      mixed_split_saved_nodes.insert(node->id);
    }
  }
  if (const auto workspace = SidebarFavoritesWorkspace()) {
    // Membership scans the compact favorites list; cache validated IDs here
    // if large collections make the repeated membership checks costly.
    for (const auto& id : appearance::GetSidebarFavorites(
             *browser_->GetProfile()->GetPrefs(), *workspace)) {
      if (ShouldRepresentSidebarFavoriteOnly(id)) {
        mixed_split_saved_nodes.insert(id);
      }
    }
  }
  // Suppression is presentation-only and is recalculated from authoritative
  // SplitTabData and native groups on every refresh. Ungrouping therefore
  // restores the exact persistent saved-page proxies without a store write.
  tree_view_->SetRuntimeCompositeSuppressedNodes(
      std::move(mixed_split_saved_nodes));
  const bool has_open_tabs = !open_tabs_container_->children().empty();
  // The action closes every temporary tab in the workspace, including rows
  // hidden by the active filter. Do not present that destructive global
  // action beside a partial search projection.
  open_tabs_header_->SetVisible(has_open_tabs && !search_active);
  open_tabs_container_->SetVisible(true);
  open_tabs_container_->InvalidateLayout();
  if (runtime_refresh_.auxiliary_ready) {
    RefreshRemoteTabPresentation();
  } else {
    site_groups_->Arrange(search_active, tab_strip_model_->GetActiveTab());
    open_row_motion_->OnRowsRebuilt(active_workspace, search_active);
  }
  scroll_view_->InvalidateLayout();
  if (tree_view_) {
    const std::vector<std::vector<base::Uuid>> split_groups =
        GetSplitSavedPageGroups();
    const bool split_groups_changed =
        split_groups != runtime_refresh_.last_presented_split_groups;
    runtime_refresh_.last_presented_split_groups = split_groups;
    if (structure_dirty || split_groups_changed) {
      tree_view_->OnSplitGroupsChanged();
    } else {
      tree_view_->OnRuntimePresentationChanged();
    }
    tree_view_->PruneMultiSelectionToVisibleRows();
  }
  RebuildSidebarDiscoveryPrimaryResults();
  bool primary_selection_restored = false;
  if (primary_result_before_refresh.has_value()) {
    for (size_t index = 0; index < discovery_state_.primary_results.size();
         ++index) {
      const SidebarDiscoveryPrimaryResult& candidate =
          discovery_state_.primary_results[index];
      const bool same_identity =
          candidate.kind == primary_result_before_refresh->kind &&
          ((candidate.kind == SidebarDiscoveryPrimaryResultKind::kTreeNode &&
            candidate.node_id == primary_result_before_refresh->node_id) ||
           (candidate.kind == SidebarDiscoveryPrimaryResultKind::kDeviceTab &&
            candidate.device_tab_stable_id ==
                primary_result_before_refresh->device_tab_stable_id) ||
           (candidate.kind == SidebarDiscoveryPrimaryResultKind::kRuntimeTab &&
            candidate.runtime_tab_handle ==
                primary_result_before_refresh->runtime_tab_handle));
      if (!same_identity) {
        continue;
      }
      discovery_state_.primary_selection = index;
      switch (candidate.kind) {
        case SidebarDiscoveryPrimaryResultKind::kTreeNode:
          primary_selection_restored =
              controller_->SelectNode(candidate.node_id);
          break;
        case SidebarDiscoveryPrimaryResultKind::kDeviceTab:
          SetRemoteTabSearchSelected(candidate.row, true);
          primary_selection_restored = candidate.row != nullptr;
          break;
        case SidebarDiscoveryPrimaryResultKind::kRuntimeTab:
          SetOpenTabSearchSelected(candidate.row, true);
          primary_selection_restored = candidate.row != nullptr;
          break;
      }
      if (!primary_selection_restored) {
        discovery_state_.primary_selection.reset();
      }
      break;
    }
  }
  if (!primary_selection_restored && discovery_view_) {
    if (primary_result_before_refresh.has_value() &&
        primary_result_before_refresh->kind ==
            SidebarDiscoveryPrimaryResultKind::kTreeNode) {
      std::ignore = controller_->SelectNode(std::nullopt);
    }
    discovery_view_->InvalidatePrimaryResultSelection();
  }
  PreferredSizeChanged();
  row_continuity.Restore(runtime_refresh_.restoring_row_hover);
}

ui::ImageModel BrowserSidebarHostView::GetFaviconForUrl(const GURL& page_url) {
  auto cached = favicon_cache_.find(page_url);
  if (cached != favicon_cache_.end()) {
    return cached->second;
  }
  if (favicon_service_ && page_url.is_valid() && !page_url.is_empty() &&
      requested_favicon_urls_.insert(page_url).second) {
    favicon_service_->GetFaviconImageForPageURL(
        page_url,
        base::BindOnce(&BrowserSidebarHostView::OnFaviconAvailable,
                       weak_ptr_factory_.GetWeakPtr(), page_url),
        &favicon_task_tracker_);
  }
  return ui::ImageModel();
}

}  // namespace ahoi::sidebar
