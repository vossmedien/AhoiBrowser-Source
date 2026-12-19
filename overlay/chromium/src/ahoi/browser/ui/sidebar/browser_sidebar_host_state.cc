// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_state.h"

#include <algorithm>
#include <iterator>
#include <tuple>

#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_view.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"

#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

std::u16string SwitcherWorkspaceTitle(const SwitcherWorkspace& workspace,
                                      bool german) {
  return base::StrCat(
      {workspace.name,
       session::WorkspaceLevelSuffix(
           !workspace.key.profile_dir.empty()
               ? session::WorkspaceLevel::kSeparated
           : workspace.own_website_sessions
               ? session::WorkspaceLevel::kOwnWebsiteSessions
               : session::WorkspaceLevel::kShared,
           workspace.profile_name, german)});
}

SidebarDiscoveryState::SidebarDiscoveryState() = default;
SidebarDiscoveryState::~SidebarDiscoveryState() = default;

void SidebarDiscoveryState::RememberFocus(views::View& focused,
                                          SidebarDiscoveryView& discovery) {
  discovery.set_dismissed_by_pointer(false);
  focus_restore_discovery = &discovery;
  focus_restore_tracker.SetView(&focused);
  const views::FocusManager* const manager = focused.GetFocusManager();
  focus_restore_by_traversal =
      manager && manager->focus_change_reason() ==
                     views::FocusManager::FocusChangeReason::kFocusTraversal;
}

void SidebarDiscoveryState::RestoreFocus(views::View& view,
                                         bool did_activate) const {
  views::FocusManager* const manager = view.GetFocusManager();
  const bool pointer_dismissal =
      focus_restore_discovery && focus_restore_discovery->dismissed_by_pointer();
  if (manager && focus_restore_by_traversal && !did_activate &&
      !pointer_dismissal && view.IsFocusable()) {
    manager->SetFocusedViewWithReason(
        &view, views::FocusManager::FocusChangeReason::kFocusTraversal);
    return;
  }
  view.RequestFocus();
}

SidebarThumbnailState::SidebarThumbnailState() = default;
SidebarThumbnailState::~SidebarThumbnailState() = default;

void SidebarThumbnailState::ResetLiveCache() {
  release_timer.Stop();
  active_subscription_handles.clear();
  tab_cache_recency.clear();
  tab_cache.clear();
}

SidebarRuntimeRefreshState::SidebarRuntimeRefreshState() = default;
SidebarRuntimeRefreshState::~SidebarRuntimeRefreshState() = default;

SidebarGroupRecentState::SidebarGroupRecentState() = default;
SidebarGroupRecentState::~SidebarGroupRecentState() = default;

SidebarGroupDialogState::SidebarGroupDialogState() = default;
SidebarGroupDialogState::~SidebarGroupDialogState() = default;

SidebarWorkspaceDialogState::SidebarWorkspaceDialogState() = default;
SidebarWorkspaceDialogState::~SidebarWorkspaceDialogState() = default;

CrossLevelMoveRequest::CrossLevelMoveRequest() = default;
CrossLevelMoveRequest::CrossLevelMoveRequest(const CrossLevelMoveRequest&) =
    default;
CrossLevelMoveRequest& CrossLevelMoveRequest::operator=(
    const CrossLevelMoveRequest&) = default;
CrossLevelMoveRequest::~CrossLevelMoveRequest() = default;

SidebarContextMenuState::SidebarContextMenuState() = default;
SidebarContextMenuState::~SidebarContextMenuState() = default;

void BrowserSidebarHostView::ToggleBookmarkShelf() {
  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  if (appearance::CanToggleSidebarBookmarkShelf(*prefs)) {
    prefs->SetBoolean(appearance::kSidebarBookmarkShelfVisiblePref,
                      !appearance::IsSidebarBookmarkShelfVisible(*prefs));
  }
}

void BrowserSidebarHostView::ToggleSidebarFavorites() {
  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  if (appearance::CanToggleSidebarFavorites(*prefs)) {
    prefs->SetBoolean(appearance::kSidebarFavoritesVisiblePref,
                      !appearance::IsSidebarFavoritesVisible(*prefs));
  }
}

void BrowserSidebarHostView::UpdateSidebarSectionsVisibility() {
  const auto& prefs = *browser_->GetProfile()->GetPrefs();
  // The menu always offers the floating presentation and the bookmark
  // manager, so it stays enabled even when both sections are policy-locked.
  sidebar_sections_button_->SetEnabled(true);
  const bool visible = appearance::IsSidebarFavoritesVisible(prefs);
  // Native SetVisible clears descendant focus. Hand it to the persistent
  // options action before hiding the whole section; no favorite ID is removed.
  if (!visible && GetFocusManager() &&
      favorites_section_->Contains(GetFocusManager()->GetFocusedView())) {
    sidebar_sections_button_->RequestFocus();
  }
  favorites_section_->SetVisible(visible);
  SynchronizeSelection();
  ScheduleRuntimePresentationRefresh();
}

std::optional<base::Uuid> BrowserSidebarHostView::SidebarFavoritesWorkspace()
    const {
  const Profile* const profile = browser_->GetProfile();
  if (!profile || !profile->IsRegularProfile() || profile->IsOffTheRecord() ||
      !session_bridge_ || !session_bridge_->is_ready()) {
    return std::nullopt;
  }
  const auto active = session_bridge_->GetActiveWorkspaceForWindow(browser_);
  return active && active == controller_->view_model().workspace_id()
             ? active
             : std::nullopt;
}

bool BrowserSidebarHostView::ResolveSidebarFavorite(
    const base::Uuid& workspace_id,
    const base::Uuid& node_id,
    tab_tree::TreeNode* node) const {
  if (SidebarFavoritesWorkspace() != workspace_id ||
      session_bridge_->tab_tree_store()->GetNode(node_id, node) !=
          tab_tree::TabTreeStore::Result::kOk ||
      !IsSidebarFavoriteTarget(*node, workspace_id)) {
    return false;
  }
  if (auto* tab = session_bridge_->FindTabByTreeNodeId(node_id)) {
    // Remote moves retain a live tab's local session. Never activate that
    // preserved tab from a favorite whose node now belongs to another Space.
    auto* window = tab->GetBrowserWindowInterface();
    if (session_bridge_->GetWorkspaceForTab(tab) != workspace_id || !window ||
        window->GetProfile() != browser_->GetProfile()) {
      return false;
    }
  }
  return true;
}

std::vector<SidebarFavoritesView::Item>
BrowserSidebarHostView::SidebarFavoriteItems() {
  std::vector<SidebarFavoritesView::Item> result;
  const auto workspace = SidebarFavoritesWorkspace();
  if (!workspace) {
    return result;
  }
  for (const auto& id : appearance::GetSidebarFavorites(
           *browser_->GetProfile()->GetPrefs(), *workspace)) {
    tab_tree::TreeNode node;
    if (ResolveSidebarFavorite(*workspace, id, &node)) {
      auto* tab = session_bridge_->FindTabByTreeNodeId(id);
      result.push_back({.workspace_id = *workspace,
                        .node_id = id,
                        .title = node.title.empty()
                                     ? base::UTF8ToUTF16(node.url.spec())
                                     : node.title,
                        .icon = GetSavedPageIcon(node),
                        .active = tab &&
                                  tab_strip_model_->GetActiveTab() == tab &&
                                  session_bridge_->FindTabStripModelForTab(tab) ==
                                      tab_strip_model_});
    }
  }
  return result;
}

bool BrowserSidebarHostView::ShouldRepresentSidebarFavoriteOnly(
    const base::Uuid& node_id) const {
  tab_tree::TreeNode node;
  const auto workspace = SidebarFavoritesWorkspace();
  if (!workspace || !discovery_state_.query.empty() ||
      !appearance::IsSidebarFavoritesVisible(
          *browser_->GetProfile()->GetPrefs()) ||
      !IsSidebarFavorite(node_id) ||
      !ResolveSidebarFavorite(*workspace, node_id, &node)) {
    return false;
  }
  auto* tab = session_bridge_->FindTabByTreeNodeId(node_id);
  // Preserve complete native and unloaded archive groups, including their
  // visible split controls. Only the ordinary standalone proxy is replaced.
  return (!tab || (!tab->IsSplit() && !tab->GetGroup().has_value())) &&
         session_bridge_->GetArchivePageGroup(node_id).size() <= 1;
}

void BrowserSidebarHostView::ActivateSidebarFavorite(base::Uuid workspace_id,
                                                     base::Uuid node_id) {
  tab_tree::TreeNode node;
  if (!IsSidebarFavorite(node_id) ||
      !ResolveSidebarFavorite(workspace_id, node_id, &node)) {
    return;
  }
  // Let Button complete dispatch; native activation can destroy its window.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> host, base::Uuid workspace,
             base::Uuid id) {
            tab_tree::TreeNode target;
            if (host && host->IsSidebarFavorite(id) &&
                host->ResolveSidebarFavorite(workspace, id, &target)) {
              host->ActivateSavedPage(target);
            }
          },
          weak_ptr_factory_.GetWeakPtr(), workspace_id, node_id));
}

void BrowserSidebarHostView::CloseSidebarFavorite(base::Uuid workspace_id,
                                                 base::Uuid node_id) {
  tab_tree::TreeNode node;
  if (!IsSidebarFavorite(node_id) ||
      !ResolveSidebarFavorite(workspace_id, node_id, &node)) {
    return;
  }
  auto* tab = session_bridge_->FindTabByTreeNodeId(node_id);
  if (!tab || tab_strip_model_->GetActiveTab() != tab ||
      session_bridge_->FindTabStripModelForTab(tab) != tab_strip_model_) {
    return;
  }
  // Finish Button dispatch before native close can tear down this view. Bind
  // the exact live tab: a queued close must never target a later reopening.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> host, base::Uuid workspace,
             base::Uuid id, base::WeakPtr<tabs::TabInterface> target) {
            tab_tree::TreeNode node;
            if (!host || !target || !host->IsSidebarFavorite(id) ||
                !host->ResolveSidebarFavorite(workspace, id, &node) ||
                host->session_bridge_->FindTabByTreeNodeId(id) != target.get() ||
                host->tab_strip_model_->GetActiveTab() != target.get() ||
                host->session_bridge_->FindTabStripModelForTab(target.get()) !=
                    host->tab_strip_model_) {
              return;
            }
            // Chromium owns beforeunload, cancellation and Saved-tab lifetime.
            target->Close();
          },
          weak_ptr_factory_.GetWeakPtr(), workspace_id, node_id,
          tab->GetWeakPtr()));
}

void BrowserSidebarHostView::ShowSidebarFavoriteMenu(
    base::Uuid workspace_id,
    base::Uuid node_id,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  tab_tree::TreeNode node;
  if (!ResolveSidebarFavorite(workspace_id, node_id, &node) ||
      !IsSidebarFavorite(node_id)) {
    return;
  }
  // Hydrate the existing native menu's model, including a closed folder's
  // saved child. This changes only the presentation cache, never the store.
  std::ignore = controller_->view_model().CacheNode(node);
  favorite_context_workspace_ = workspace_id;
  const auto alive = weak_ptr_factory_.GetWeakPtr();
  ShowNodeContextMenu(node_id, point, source_type);
  if (alive) {
    favorite_context_workspace_.reset();
  }
}

void BrowserSidebarHostView::AddCurrentSidebarFavorite() {
  const auto workspace = SidebarFavoritesWorkspace();
  auto* tab = tab_strip_model_->GetActiveTab();
  if (workspace && tab) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&BrowserSidebarHostView::AddSidebarFavoriteForTab,
                       weak_ptr_factory_.GetWeakPtr(), *workspace,
                       tab->GetWeakPtr()));
  }
}

bool BrowserSidebarHostView::CanAddCurrentSidebarFavorite() const {
  const auto workspace = SidebarFavoritesWorkspace();
  const auto* pref = browser_->GetProfile()->GetPrefs()->FindPreference(
      appearance::kSidebarFavoritesPref);
  auto* tab = tab_strip_model_->GetActiveTab();
  return workspace && pref && pref->IsUserModifiable() && tab &&
         session_bridge_->GetWorkspaceForTab(tab) == workspace;
}

void BrowserSidebarHostView::AddSidebarFavoriteForTab(
    base::Uuid workspace_id,
    base::WeakPtr<tabs::TabInterface> tab) {
  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  const auto* pref = prefs->FindPreference(appearance::kSidebarFavoritesPref);
  if (!tab || SidebarFavoritesWorkspace() != workspace_id || !pref ||
      !pref->IsUserModifiable() ||
      session_bridge_->GetWorkspaceForTab(tab.get()) != workspace_id ||
      session_bridge_->FindTabStripModelForTab(tab.get()) != tab_strip_model_) {
    return;
  }
  const auto id = session_bridge_->SaveTabAtWorkspaceRoot(browser_, tab.get());
  tab_tree::TreeNode node;
  if (!id || !ResolveSidebarFavorite(workspace_id, *id, &node)) {
    return;
  }
  auto favorites = appearance::GetSidebarFavorites(*prefs, workspace_id);
  if (std::ranges::find(favorites, *id) == favorites.end()) {
    favorites.push_back(*id);
    std::ignore =
        appearance::SetSidebarFavorites(*prefs, workspace_id, favorites);
  }
}

bool BrowserSidebarHostView::IsSidebarFavorite(
    const base::Uuid& node_id) const {
  const auto workspace = SidebarFavoritesWorkspace();
  if (!workspace) {
    return false;
  }
  const auto ids = appearance::GetSidebarFavorites(
      *browser_->GetProfile()->GetPrefs(), *workspace);
  return std::ranges::find(ids, node_id) != ids.end();
}

void BrowserSidebarHostView::ToggleSidebarFavorite(const base::Uuid& node_id) {
  const auto workspace = SidebarFavoritesWorkspace();
  tab_tree::TreeNode node;
  if (!workspace || !ResolveSidebarFavorite(*workspace, node_id, &node)) {
    return;
  }
  auto* prefs = browser_->GetProfile()->GetPrefs();
  auto ids = appearance::GetSidebarFavorites(*prefs, *workspace);
  const auto found = std::ranges::find(ids, node_id);
  if (found == ids.end()) {
    ids.push_back(node_id);
  } else {
    ids.erase(found);
  }
  std::ignore = appearance::SetSidebarFavorites(*prefs, *workspace, ids);
}

bool BrowserSidebarHostView::CanMoveSidebarFavorite(const base::Uuid& node_id,
                                                    int delta) const {
  return SidebarFavoriteNeighbor(node_id, delta).has_value();
}

std::optional<base::Uuid> BrowserSidebarHostView::SidebarFavoriteNeighbor(
    const base::Uuid& node_id,
    int delta) const {
  const auto workspace = SidebarFavoritesWorkspace();
  tab_tree::TreeNode node;
  if (!workspace || !ResolveSidebarFavorite(*workspace, node_id, &node)) {
    return std::nullopt;
  }
  const auto ids = appearance::GetSidebarFavorites(
      *browser_->GetProfile()->GetPrefs(), *workspace);
  const auto found = std::ranges::find(ids, node_id);
  if (found == ids.end()) {
    return std::nullopt;
  }
  auto next = found;
  while (delta < 0 ? next != ids.begin() : std::next(next) != ids.end()) {
    next = delta < 0 ? std::prev(next) : std::next(next);
    if (ResolveSidebarFavorite(*workspace, *next, &node)) {
      return *next;
    }
  }
  return std::nullopt;
}

void BrowserSidebarHostView::MoveSidebarFavorite(const base::Uuid& node_id,
                                                 int delta) {
  const auto neighbor = SidebarFavoriteNeighbor(node_id, delta);
  if (!neighbor) {
    return;
  }
  const auto workspace = *SidebarFavoritesWorkspace();
  auto* prefs = browser_->GetProfile()->GetPrefs();
  auto ids = appearance::GetSidebarFavorites(*prefs, workspace);
  const auto found = std::ranges::find(ids, node_id);
  // Ignore dormant/stale references when moving visible tiles; keep them
  // intact so an explicit native undo can restore their former targets.
  std::iter_swap(found, std::ranges::find(ids, *neighbor));
  std::ignore = appearance::SetSidebarFavorites(*prefs, workspace, ids);
}

}  // namespace ahoi::sidebar
