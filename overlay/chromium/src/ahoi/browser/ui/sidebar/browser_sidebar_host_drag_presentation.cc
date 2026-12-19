// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/memory/tab_sleeping.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_preview_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/uuid.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/gfx/image/image_skia.h"

namespace ahoi::sidebar {

void BrowserSidebarHostView::BeginSplitPaneDrag(
    const drag::SidebarTabDragPayload& payload) {
  if (!discovery_state_.query.empty() || !payload.is_valid()) {
    ResetDragPresentation();
    return;
  }
  if (payload.saved_node_id.has_value()) {
    OnSidebarDragStateChanged(*payload.saved_node_id);
    return;
  }
  OnTemporaryTabDragStateChanged(*payload.runtime_tab_handle);
}

void BrowserSidebarHostView::CancelSplitDropDrag() {
  ResetDragPresentation();
}

void BrowserSidebarHostView::OnSidebarDragStateChanged(
    std::optional<base::Uuid> dragged_node_id) {
  if (dragged_node_id.has_value() && tab_preview_controller_) {
    tab_preview_controller_->Hide();
  }
  const bool source_already_current =
      dragged_node_id_ == dragged_node_id &&
      (!dragged_node_id.has_value() ||
       !dragged_runtime_tab_handle_.has_value());
  if (source_already_current) {
    return;
  }
  ClearDropTargetPresentation();
  dragged_node_id_ = std::move(dragged_node_id);
  if (dragged_node_id_.has_value()) {
    // Exactly one source owns a native drag. Making that invariant explicit
    // prevents a missed completion from the preceding drag from influencing
    // which target rows appear for the new source.
    dragged_runtime_tab_handle_.reset();
  }
  SetBrowserSidebarDragRoutingActive(this, IsSidebarDragActive());
  tree_view_->SetDragTargetVisible(IsSidebarDragActive());
  SetOpenTabsDropTargetAcceptingTab(
      open_tabs_container_,
      dragged_node_id_.has_value() ||
          (dragged_runtime_tab_handle_.has_value() &&
           CanDropOpenTabToTemporary(
               {.saved_node_id = std::nullopt,
                .runtime_tab_handle = dragged_runtime_tab_handle_})));
  const bool has_open_tabs = !open_tabs_container_->children().empty();
  open_tabs_header_->SetVisible(has_open_tabs);
  // The empty flex surface stays mounted before, during and after a drag.
  // Only its background/drop acceptance changes, so saved rows cannot jump.
  open_tabs_container_->SetVisible(true);
  UpdateNewGroupDropTargetVisibility();
  if (dragged_node_id_.has_value()) {
    RetainDragThumbnailSubscriptions();
  } else {
    ScheduleIdleThumbnailSubscriptionRelease();
  }
  MaybeScheduleDeferredRuntimePresentationRefresh();
}

void BrowserSidebarHostView::OnTemporaryTabDragStateChanged(
    std::optional<int> runtime_tab_handle) {
  if (runtime_tab_handle.has_value() && tab_preview_controller_) {
    tab_preview_controller_->Hide();
  }
  const bool source_already_current =
      dragged_runtime_tab_handle_ == runtime_tab_handle &&
      (!runtime_tab_handle.has_value() || !dragged_node_id_.has_value());
  if (source_already_current) {
    return;
  }
  ClearDropTargetPresentation();
  dragged_runtime_tab_handle_ = runtime_tab_handle;
  if (dragged_runtime_tab_handle_.has_value()) {
    dragged_node_id_.reset();
  }
  SetOpenTabsDropTargetAcceptingTab(
      open_tabs_container_,
      dragged_node_id_.has_value() ||
          (dragged_runtime_tab_handle_.has_value() &&
           CanDropOpenTabToTemporary(
               {.saved_node_id = std::nullopt,
                .runtime_tab_handle = dragged_runtime_tab_handle_})));
  SetBrowserSidebarDragRoutingActive(this, IsSidebarDragActive());
  tree_view_->SetDragTargetVisible(IsSidebarDragActive());
  UpdateNewGroupDropTargetVisibility();
  if (dragged_runtime_tab_handle_.has_value()) {
    RetainDragThumbnailSubscriptions();
  } else {
    ScheduleIdleThumbnailSubscriptionRelease();
  }
  MaybeScheduleDeferredRuntimePresentationRefresh();
}

void BrowserSidebarHostView::UpdateNewGroupDropTargetVisibility() {
  const bool visible =
      discovery_state_.query.empty() &&
      (dragged_node_id_.has_value() || dragged_runtime_tab_handle_.has_value());
  SetNewGroupDropTargetVisible(new_group_drop_target_, visible);
  new_group_drop_target_->SchedulePaint();
  SchedulePaint();
}

void BrowserSidebarHostView::ClearDropTargetPresentation() {
  ClaimDropTargetPresentation(nullptr);
}

void BrowserSidebarHostView::ClaimDropTargetPresentation(
    views::View* claimant) {
  if (tree_view_ && claimant != tree_view_) {
    tree_view_->ClearDropTargetPresentation();
  }
  if (new_group_drop_target_ && claimant != new_group_drop_target_) {
    ClearNewGroupDropTargetHighlight(new_group_drop_target_);
  }
  if (open_tabs_container_ && claimant != open_tabs_container_) {
    ClearOpenTabsDropTargetHighlight(open_tabs_container_);
  }
  ClearOpenTabRowDropTargetPresentation(open_tabs_container_, claimant);
}

void BrowserSidebarHostView::OnSidebarDropTargetClaimed() {
  // The pointer is owned by the tree surface even when its current row/zone
  // rejects the payload. Keep the tree's raw validation cache intact while
  // clearing every sibling; SetDropIndicator() immediately decides whether
  // the tree itself paints a strong target.
  ClaimDropTargetPresentation(tree_view_);
}

void BrowserSidebarHostView::ResetDragPresentation() {
  const bool had_drag_presentation =
      dragged_node_id_.has_value() || dragged_runtime_tab_handle_.has_value();
  dragged_node_id_.reset();
  dragged_runtime_tab_handle_.reset();
  ClearDropTargetPresentation();
  SetBrowserSidebarDragRoutingActive(this, false);
  tree_view_->SetDragTargetVisible(false);
  SetOpenTabsDropTargetAcceptingTab(open_tabs_container_, false);

  const bool has_open_tabs = !open_tabs_container_->children().empty();
  open_tabs_header_->SetVisible(has_open_tabs);
  open_tabs_container_->SetVisible(true);
  SetNewGroupDropTargetVisible(new_group_drop_target_, false);
  ScheduleIdleThumbnailSubscriptionRelease();
  MaybeScheduleDeferredRuntimePresentationRefresh();

  if (!had_drag_presentation) {
    return;
  }
  new_group_drop_target_->SchedulePaint();
  SchedulePaint();
}

std::vector<gfx::ImageSkia> BrowserSidebarHostView::GetSavedPageDragThumbnails(
    const base::Uuid& node_id) const {
  std::vector<gfx::ImageSkia> thumbnails;
  for (const base::Uuid& grouped_node_id : GetMoveGroupNodeIds(node_id)) {
    tabs::TabInterface* const tab =
        session_bridge_->FindTabByTreeNodeId(grouped_node_id);
    std::vector<gfx::ImageSkia> live = GetCachedDragThumbnails({tab});
    if (!live.empty() && !live.front().isNull() &&
        !live.front().size().IsEmpty()) {
      thumbnails.push_back(std::move(live.front()));
      continue;
    }
    if (tab) {
      const auto cached =
          thumbnails_.tab_cache.find(tab->GetHandle().raw_value());
      if (cached != thumbnails_.tab_cache.end() && cached->second &&
          cached->second->IsStaleWhilePaused()) {
        thumbnails.emplace_back();
        continue;
      }
      if (!ahoi::memory::IsTabSleeping(tab)) {
        ThumbnailTabHelper* const helper =
            tab->GetContents() ? ThumbnailTabHelper::From(tab) : nullptr;
        if (helper && helper->thumbnail() && !helper->thumbnail()->has_data()) {
          thumbnails.emplace_back();
          continue;
        }
      }
    }
    const auto snapshot = thumbnails_.saved_snapshots.find(grouped_node_id);
    const tab_tree::TreeNode* const grouped_node =
        controller_->view_model().GetNode(grouped_node_id);
    thumbnails.push_back(snapshot != thumbnails_.saved_snapshots.end() &&
                                 grouped_node &&
                                 snapshot->second.url == grouped_node->url &&
                                 !snapshot->second.image.isNull() &&
                                 !snapshot->second.image.size().IsEmpty()
                             ? snapshot->second.image
                             : gfx::ImageSkia());
  }
  if (thumbnails.empty()) {
    thumbnails.emplace_back();
  }
  return thumbnails;
}

}  // namespace ahoi::sidebar
