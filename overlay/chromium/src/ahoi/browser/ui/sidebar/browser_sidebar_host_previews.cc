// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"

#include <algorithm>
#include <optional>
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
#include "base/strings/utf_string_conversions.h"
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

gfx::ImageSkia RasterizePreviewIcon(const ui::ImageModel& icon,
                                    const ui::ColorProvider* colors) {
  return !icon.IsEmpty() && (colors || icon.IsImage()) ? icon.Rasterize(colors)
                                                       : gfx::ImageSkia();
}

}  // namespace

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
  if (hovered) {
    InvalidateAndCloseGroupRecentBubble();
    const split_tabs::SplitTabData* const split_data =
        tab->GetSplit().has_value()
            ? tab_strip_model_->GetSplitData(*tab->GetSplit())
            : nullptr;
    const std::vector<tabs::TabInterface*> preview_tabs =
        split_data
            ? split_data->ListTabs()
            : std::vector<tabs::TabInterface*>{tab.get()};
    for (tabs::TabInterface* preview_tab : preview_tabs) {
      if (!preview_tab || !preview_tab->GetContents()) {
        continue;
      }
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
    // Match the panes GetSavedPageDragThumbnails() shows for this node.
    for (const base::Uuid& pane_id : GetMoveGroupNodeIds(node_id)) {
      tabs::TabInterface* const live_tab =
          session_bridge_->FindTabByTreeNodeId(pane_id);
      if (!live_tab || !live_tab->GetContents()) {
        continue;
      }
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
