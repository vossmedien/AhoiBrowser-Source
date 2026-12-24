// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/media/media_mini_player_types.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_card_actions.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

constexpr size_t kMaximumSavedThumbnailSnapshots = 64;
constexpr size_t kMaximumCachedLiveThumbnails = 24;
constexpr base::TimeDelta kThumbnailSubscriptionReleaseDelay =
    base::Milliseconds(500);

gfx::ImageSkia RasterizePreviewIcon(const ui::ImageModel& icon,
                                    const ui::ColorProvider* colors) {
  return !icon.IsEmpty() && (colors || icon.IsImage()) ? icon.Rasterize(colors)
                                                       : gfx::ImageSkia();
}

}  // namespace

void BrowserSidebarHostView::InitializeTabPreviewController() {
  tab_preview_controller_ = std::make_unique<SidebarTabPreviewController>(
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const SidebarTabPreviewTarget& target)
              -> std::optional<SidebarTabPreviewData> {
            return host ? host->ResolveTabPreviewData(target) : std::nullopt;
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const SidebarTabPreviewTarget& target, const views::View* anchor) {
            return host && host->ValidateTabPreviewAnchor(target, anchor);
          },
          weak_ptr_factory_.GetWeakPtr()));
  tab_preview_controller_->SetActionCallback(
      base::BindRepeating(&BrowserSidebarHostView::RunTabCardAction,
                          weak_ptr_factory_.GetWeakPtr()));
  tab_preview_controller_->SetInactiveCallback(base::BindRepeating(
      &BrowserSidebarHostView::ScheduleIdleThumbnailSubscriptionRelease,
      weak_ptr_factory_.GetWeakPtr()));
}

void BrowserSidebarHostView::EnsureTabThumbnailSubscription(
    tabs::TabInterface* tab,
    std::set<int>* keep_handles) {
  if (!tab || !tab->GetContents()) {
    return;
  }
  const int handle = tab->GetHandle().raw_value();
  auto [it, inserted] = thumbnails_.tab_cache.try_emplace(handle, nullptr);
  if (inserted) {
    it->second = std::make_unique<CachedTabThumbnail>(
        base::BindRepeating(&BrowserSidebarHostView::OnTabThumbnailChanged,
                            weak_ptr_factory_.GetWeakPtr(), handle));
  }
  thumbnails_.tab_cache_recency[handle] = ++thumbnails_.tab_recency;
  it->second->Observe(tab);
  thumbnails_.active_subscription_handles.insert(handle);
  if (keep_handles) {
    keep_handles->insert(handle);
  }
}

void BrowserSidebarHostView::KeepOnlyThumbnailSubscriptions(
    const std::set<int>& keep_handles) {
  for (auto it = thumbnails_.active_subscription_handles.begin();
       it != thumbnails_.active_subscription_handles.end();) {
    if (keep_handles.contains(*it)) {
      ++it;
      continue;
    }
    if (const auto cached = thumbnails_.tab_cache.find(*it);
        cached != thumbnails_.tab_cache.end() && cached->second) {
      cached->second->PauseSubscription();
    }
    it = thumbnails_.active_subscription_handles.erase(it);
  }
  while (thumbnails_.tab_cache.size() > kMaximumCachedLiveThumbnails) {
    int oldest_handle = -1;
    uint64_t oldest_recency = 0;
    for (const auto& [handle, entry] : thumbnails_.tab_cache) {
      if (keep_handles.contains(handle) || (entry && entry->is_subscribed())) {
        continue;
      }
      const auto recency_it = thumbnails_.tab_cache_recency.find(handle);
      const uint64_t recency =
          recency_it != thumbnails_.tab_cache_recency.end() ? recency_it->second
                                                            : 0;
      if (oldest_handle == -1 || recency < oldest_recency) {
        oldest_handle = handle;
        oldest_recency = recency;
      }
    }
    if (oldest_handle == -1) {
      break;
    }
    thumbnails_.tab_cache.erase(oldest_handle);
    thumbnails_.tab_cache_recency.erase(oldest_handle);
  }
}

void BrowserSidebarHostView::ScheduleIdleThumbnailSubscriptionRelease() {
  thumbnails_.release_timer.Start(
      FROM_HERE, kThumbnailSubscriptionReleaseDelay,
      base::BindOnce(&BrowserSidebarHostView::ReleaseIdleThumbnailSubscriptions,
                     weak_ptr_factory_.GetWeakPtr()));
}

void BrowserSidebarHostView::ReleaseIdleThumbnailSubscriptions() {
  std::set<int> keep_handles;
  const auto collect_runtime_tab = [&](tabs::TabInterface* tab) {
    if (!tab || !tab_strip_model_) {
      return;
    }
    if (tab->GetSplit().has_value()) {
      if (const split_tabs::SplitTabData* const split_data =
              tab_strip_model_->GetSplitData(*tab->GetSplit())) {
        for (tabs::TabInterface* pane : split_data->ListTabs()) {
          if (pane) {
            keep_handles.insert(pane->GetHandle().raw_value());
          }
        }
        return;
      }
    }
    keep_handles.insert(tab->GetHandle().raw_value());
  };
  const auto collect_saved_node = [&](const base::Uuid& node_id) {
    if (!session_bridge_) {
      return;
    }
    for (const base::Uuid& pane_id : GetMoveGroupNodeIds(node_id)) {
      if (tabs::TabInterface* const live_tab =
              session_bridge_->FindTabByTreeNodeId(pane_id)) {
        keep_handles.insert(live_tab->GetHandle().raw_value());
      }
    }
  };
  if (tab_preview_controller_ && tab_preview_controller_->IsActive() &&
      tab_preview_controller_->active_target().has_value()) {
    const SidebarTabPreviewTarget& target =
        *tab_preview_controller_->active_target();
    if (target.kind == SidebarTabPreviewTarget::Kind::kRuntimeTab) {
      collect_runtime_tab(FindRuntimeTab(target.runtime_tab_handle));
    } else {
      collect_saved_node(target.saved_node_id);
    }
  }
  if (dragged_runtime_tab_handle_.has_value()) {
    collect_runtime_tab(FindRuntimeTab(*dragged_runtime_tab_handle_));
  }
  if (dragged_node_id_.has_value()) {
    collect_saved_node(*dragged_node_id_);
  }
  KeepOnlyThumbnailSubscriptions(keep_handles);
}

void BrowserSidebarHostView::RetainDragThumbnailSubscriptions() {
  thumbnails_.release_timer.Stop();
  std::set<int> drag_handles;
  if (dragged_runtime_tab_handle_.has_value() && tab_strip_model_) {
    if (tabs::TabInterface* const tab =
            FindRuntimeTab(*dragged_runtime_tab_handle_)) {
      const split_tabs::SplitTabData* const split_data =
          tab->GetSplit().has_value()
              ? tab_strip_model_->GetSplitData(*tab->GetSplit())
              : nullptr;
      for (tabs::TabInterface* pane :
           split_data ? split_data->ListTabs()
                      : std::vector<tabs::TabInterface*>{tab}) {
        EnsureTabThumbnailSubscription(pane, &drag_handles);
      }
    }
  }
  if (dragged_node_id_.has_value() && session_bridge_) {
    for (const base::Uuid& pane_id : GetMoveGroupNodeIds(*dragged_node_id_)) {
      EnsureTabThumbnailSubscription(
          session_bridge_->FindTabByTreeNodeId(pane_id), &drag_handles);
    }
  }
  KeepOnlyThumbnailSubscriptions(drag_handles);
}

void BrowserSidebarHostView::OnTabThumbnailChanged(int runtime_tab_handle) {
  const auto cache = thumbnails_.tab_cache.find(runtime_tab_handle);
  if (tabs::TabInterface* tab = FindRuntimeTab(runtime_tab_handle)) {
    const std::optional<base::Uuid> node_id =
        session_bridge_->FindTreeNodeIdForTab(tab);
    if (node_id.has_value()) {
      const gfx::ImageSkia image =
          cache != thumbnails_.tab_cache.end() && cache->second
              ? cache->second->image()
              : gfx::ImageSkia();
      if (!image.isNull() && !image.size().IsEmpty()) {
        content::WebContents* const contents = tab->GetContents();
        StoreSavedTabThumbnailSnapshot(
            *node_id, contents ? contents->GetLastCommittedURL() : GURL(),
            image);
      } else {
        thumbnails_.saved_snapshots.erase(*node_id);
      }
    }
  }
  if (tab_preview_controller_) {
    tab_preview_controller_->Refresh();
  }
}

std::vector<gfx::ImageSkia>
BrowserSidebarHostView::GetRuntimeTabPreviewThumbnails(
    base::WeakPtr<tabs::TabInterface> tab) const {
  if (!tab ||
      session_bridge_->FindTabStripModelForTab(tab.get()) != tab_strip_model_) {
    return {};
  }
  if (tab->GetSplit().has_value()) {
    const split_tabs::SplitTabData* const split_data =
        tab_strip_model_->GetSplitData(*tab->GetSplit());
    if (split_data) {
      return GetCachedDragThumbnails(split_data->ListTabs());
    }
  }
  return GetCachedDragThumbnails({tab.get()});
}

void BrowserSidebarHostView::OnRuntimeTabHoverChanged(
    base::WeakPtr<tabs::TabInterface> tab,
    views::View* anchor,
    bool hovered) {
  if (!tab_preview_controller_ || !tab || !tab_strip_model_) {
    return;
  }
  if (hovered && runtime_refresh_.restoring_row_hover &&
      tab.get() == tab_strip_model_->GetActiveTab()) {
    return;  // The tab was just opened; a rebuild is no reason to preview it.
  }
  if (hovered) {
    InvalidateAndCloseGroupRecentBubble();
    thumbnails_.release_timer.Stop();
    const split_tabs::SplitTabData* const split_data =
        tab->GetSplit().has_value()
            ? tab_strip_model_->GetSplitData(*tab->GetSplit())
            : nullptr;
    const std::vector<tabs::TabInterface*> preview_tabs =
        split_data
            ? split_data->ListTabs()
            : std::vector<tabs::TabInterface*>{tab.get()};
    std::set<int> hover_handles;
    for (tabs::TabInterface* preview_tab : preview_tabs) {
      if (!preview_tab || !preview_tab->GetContents()) {
        continue;
      }
      EnsureTabThumbnailSubscription(preview_tab, &hover_handles);
      const auto cached = thumbnails_.tab_cache.find(
          preview_tab->GetHandle().raw_value());
      // A pane image from before a split or resize is stale, not missing.
      if (cached != thumbnails_.tab_cache.end() && cached->second &&
          !cached->second->NeedsFreshCapture(preview_tab)) {
        continue;
      }
      if (ThumbnailTabHelper* helper =
              ThumbnailTabHelper::From(preview_tab)) {
        // Capture the already-visible renderer surface on demand. This does
        // not activate, navigate or materialize a closed saved tab.
        helper->CaptureThumbnailOnTabBackgrounded();
      }
    }
    KeepOnlyThumbnailSubscriptions(hover_handles);
  } else {
    ScheduleIdleThumbnailSubscriptionRelease();
  }
  tab_preview_controller_->OnRuntimeTabHover(tab->GetHandle().raw_value(),
                                             anchor, hovered);
}

void BrowserSidebarHostView::OnSavedPageHoverChanged(const base::Uuid& node_id,
                                                     views::View* anchor,
                                                     bool hovered) {
  if (!tab_preview_controller_) {
    return;
  }
  if (hovered) {
    InvalidateAndCloseGroupRecentBubble();
    thumbnails_.release_timer.Stop();
    std::set<int> hover_handles;
    // Match the panes GetSavedPageDragThumbnails() shows for this node.
    for (const base::Uuid& pane_id : GetMoveGroupNodeIds(node_id)) {
      tabs::TabInterface* const live_tab =
          session_bridge_->FindTabByTreeNodeId(pane_id);
      if (!live_tab || !live_tab->GetContents()) {
        continue;
      }
      EnsureTabThumbnailSubscription(live_tab, &hover_handles);
      const auto cached =
          thumbnails_.tab_cache.find(live_tab->GetHandle().raw_value());
      const bool needs_thumbnail =
          cached == thumbnails_.tab_cache.end() || !cached->second ||
          cached->second->NeedsFreshCapture(live_tab);
      if (needs_thumbnail) {
        if (ThumbnailTabHelper* helper = ThumbnailTabHelper::From(live_tab)) {
          helper->CaptureThumbnailOnTabBackgrounded();
        }
      }
    }
    KeepOnlyThumbnailSubscriptions(hover_handles);
  } else {
    ScheduleIdleThumbnailSubscriptionRelease();
  }
  tab_preview_controller_->OnSavedPageHover(node_id, anchor, hovered);
}

std::optional<SidebarTabPreviewData>
BrowserSidebarHostView::ResolveTabPreviewData(
    const SidebarTabPreviewTarget& target) {
  const bool opens_left_of_row =
      appearance::GetSidebarPosition(*browser_->GetProfile()->GetPrefs()) ==
      appearance::SidebarPosition::kRight;
  // The card offers only what the sidebar's own actions accept right now. A
  // saved page that is not open has no tab and therefore no actions.
  const auto card_actions = [this](tabs::TabInterface* tab) {
    std::vector<SidebarTabCardButton> buttons;
    if (!tab || !tab_strip_model_ ||
        session_bridge_->FindTabStripModelForTab(tab) != tab_strip_model_) {
      return buttons;
    }
    const std::optional<base::Uuid> node_id =
        session_bridge_->FindTreeNodeIdForTab(tab);
    tabs::TabInterface* const active = tab_strip_model_->GetActiveTab();
    SidebarTabCardState state{
        .is_temporary = !node_id.has_value(),
        .is_split_pane = tab->IsSplit(),
        .can_split_with_active_tab =
            active && active != tab &&
            CanDropOnRuntimeTab(
                node_id,
                node_id.has_value()
                    ? std::nullopt
                    : std::optional(tab->GetHandle().raw_value()),
                active->GetWeakPtr(), OpenTabDropPosition::kSplit)};
    if (mini_player_service_) {
      const MediaMiniPlayerSourceId source_id = GetMiniPlayerSourceId(tab);
      const auto source = std::ranges::find_if(
          mini_player_service_->state().sources,
          [&source_id](const MediaMiniPlayerSource& candidate) {
            return candidate.id == source_id;
          });
      if (source != mini_player_service_->state().sources.end()) {
        state.can_picture_in_picture =
            source->capabilities.can_picture_in_picture;
        state.is_in_picture_in_picture = source->is_in_picture_in_picture;
      }
    }
    for (const SidebarTabCardAction action : SidebarTabCardActionsFor(state)) {
      std::u16string label;
      switch (action) {
        case SidebarTabCardAction::kPin:
          label = StructureText(u"Anheften", u"Pin");
          break;
        case SidebarTabCardAction::kSplit:
          label = StructureText(u"In Split öffnen", u"Open in split");
          break;
        case SidebarTabCardAction::kEnterPictureInPicture:
          label = l10n_util::GetStringUTF16(
              IDS_AHOI_MEDIA_ENTER_PICTURE_IN_PICTURE);
          break;
        case SidebarTabCardAction::kExitPictureInPicture:
          label =
              l10n_util::GetStringUTF16(IDS_AHOI_MEDIA_EXIT_PICTURE_IN_PICTURE);
          break;
      }
      buttons.push_back({.action = action, .label = std::move(label)});
    }
    return buttons;
  };

  if (target.kind == SidebarTabPreviewTarget::Kind::kSavedPage) {
    const tab_tree::TreeNode* const node =
        controller_->view_model().GetNode(target.saved_node_id);
    if (!node || node->type != tab_tree::TreeNodeType::kSavedPage) {
      return std::nullopt;
    }
    const ui::ImageModel icon = GetSavedPageIcon(*node);
    std::u16string title;
    // Match the membership and order used by GetSavedPageDragThumbnails().
    for (const base::Uuid& pane_id : GetMoveGroupNodeIds(node->id)) {
      tab_tree::TreeNode uncached_pane;
      const tab_tree::TreeNode* pane =
          controller_->view_model().GetNode(pane_id);
      if (!pane) {
        // Collapsed folders may not be materialized after a workspace switch.
        // Resolve their metadata without expanding or loading the page.
        if (session_bridge_->tab_tree_store()->GetNode(pane_id, &uncached_pane) !=
            tab_tree::TabTreeStore::Result::kOk) {
          return std::nullopt;
        }
        pane = &uncached_pane;
      }
      if (!title.empty()) {
        title.append(u" | ");
      }
      title.append(pane->title.empty() ? base::UTF8ToUTF16(pane->url.spec())
                                       : pane->title);
    }
    tabs::TabInterface* const open_tab =
        session_bridge_->FindTabByTreeNodeId(node->id);
    return SidebarTabPreviewData{
        .title = std::move(title),
        .favicon = RasterizePreviewIcon(icon, GetColorProvider()),
        .thumbnails = GetSavedPageDragThumbnails(node->id),
        .actions = card_actions(open_tab),
        .opens_left_of_row = opens_left_of_row};
  }

  tabs::TabInterface* const tab = FindRuntimeTab(target.runtime_tab_handle);
  if (!tab ||
      session_bridge_->FindTabStripModelForTab(tab) != tab_strip_model_) {
    return std::nullopt;
  }
  const ui::ImageModel icon = GetLiveTabFavicon(tab);
  std::u16string title;
  const split_tabs::SplitTabData* const split_data =
      tab->GetSplit().has_value()
          ? tab_strip_model_->GetSplitData(*tab->GetSplit())
          : nullptr;
  for (tabs::TabInterface* pane :
       split_data ? split_data->ListTabs()
                  : std::vector<tabs::TabInterface*>{tab}) {
    if (!title.empty()) {
      title.append(u" | ");
    }
    // The menu string carries a mnemonic ("Neuer &Tab").
    title.append(pane->GetTitle().empty()
                     ? gfx::RemoveAccelerator(
                           l10n_util::GetStringUTF16(IDS_NEW_TAB))
                     : pane->GetTitle());
  }
  return SidebarTabPreviewData{
      .title = std::move(title),
      .favicon = RasterizePreviewIcon(icon, GetColorProvider()),
      .thumbnails = GetRuntimeTabPreviewThumbnails(tab->GetWeakPtr()),
      .actions = card_actions(tab),
      .opens_left_of_row = opens_left_of_row};
}

void BrowserSidebarHostView::RunTabCardAction(
    const SidebarTabPreviewTarget& target,
    SidebarTabCardAction action) {
  // The card may have stayed open under the pointer while the tab changed, so
  // an action only runs if the card would still offer it.
  const std::optional<SidebarTabPreviewData> data =
      ResolveTabPreviewData(target);
  tabs::TabInterface* const tab =
      target.kind == SidebarTabPreviewTarget::Kind::kSavedPage
          ? session_bridge_->FindTabByTreeNodeId(target.saved_node_id)
          : FindRuntimeTab(target.runtime_tab_handle);
  if (!tab || !data.has_value() ||
      !std::ranges::any_of(data->actions,
                           [action](const SidebarTabCardButton& button) {
                             return button.action == action;
                           })) {
    return;
  }
  const int handle = tab->GetHandle().raw_value();
  switch (action) {
    case SidebarTabCardAction::kPin:
      std::ignore = SaveTemporaryTabAtWorkspaceRoot(handle, nullptr);
      return;
    case SidebarTabCardAction::kSplit: {
      const std::optional<base::Uuid> node_id =
          session_bridge_->FindTreeNodeIdForTab(tab);
      tabs::TabInterface* const active = tab_strip_model_->GetActiveTab();
      if (active) {
        std::ignore = DropOnRuntimeTab(
            node_id, node_id.has_value() ? std::nullopt : std::optional(handle),
            active->GetWeakPtr(), OpenTabDropPosition::kSplit);
      }
      return;
    }
    case SidebarTabCardAction::kEnterPictureInPicture:
    case SidebarTabCardAction::kExitPictureInPicture:
      if (mini_player_service_) {
        std::ignore = mini_player_service_->DispatchPictureInPicture(
            GetMiniPlayerSourceId(tab));
      }
      return;
  }
}

bool BrowserSidebarHostView::ValidateTabPreviewAnchor(
    const SidebarTabPreviewTarget& target,
    const views::View* anchor) const {
  if (!anchor || anchor->GetWidget() != GetWidget()) {
    return false;
  }
  if (target.kind == SidebarTabPreviewTarget::Kind::kSavedPage) {
    const auto* const row = views::AsViewClass<SidebarTreeRowView>(anchor);
    return row && row->is_bound() && row->node_id() == target.saved_node_id;
  }
  base::WeakPtr<tabs::TabInterface> tab =
      GetOpenTabForView(const_cast<views::View*>(anchor));
  return tab && tab->GetHandle().raw_value() == target.runtime_tab_handle &&
         session_bridge_->FindTabStripModelForTab(tab.get()) ==
             tab_strip_model_;
}

void BrowserSidebarHostView::StoreSavedTabThumbnailSnapshot(
    const base::Uuid& node_id,
    const GURL& url,
    const gfx::ImageSkia& image) {
  if (!node_id.is_valid() || !url.is_valid() || url.is_empty() ||
      image.isNull() || image.size().IsEmpty() ||
      browser_->GetProfile()->IsOffTheRecord()) {
    return;
  }
  thumbnails_.saved_snapshots[node_id] = {
      .url = url, .image = image, .recency = ++thumbnails_.saved_recency};
  if (thumbnails_.saved_snapshots.size() <= kMaximumSavedThumbnailSnapshots) {
    return;
  }
  const auto oldest = std::ranges::min_element(
      thumbnails_.saved_snapshots, {},
      [](const auto& entry) { return entry.second.recency; });
  if (oldest != thumbnails_.saved_snapshots.end()) {
    thumbnails_.saved_snapshots.erase(oldest);
  }
}

}  // namespace ahoi::sidebar
