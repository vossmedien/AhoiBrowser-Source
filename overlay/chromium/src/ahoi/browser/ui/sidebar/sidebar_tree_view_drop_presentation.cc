// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_resize_area.h"
#include "base/containers/adapters.h"
#include "base/uuid.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/controls/label.h"

namespace ahoi::sidebar {

bool SidebarTreeView::UsesDropGhostPresentation() const {
  return drop_indicator_.has_value() &&
         drop_indicator_->source_node_id.is_valid() &&
         drop_indicator_->target_node_id.has_value() &&
         drop_indicator_->target_bounds.has_value() &&
         drop_indicator_->action == DropIndicator::Action::kMoveOrCopy &&
         drop_indicator_->position != SidebarTreeController::DropPosition::kInside;
}

int SidebarTreeView::DropGhostHeight() const {
  return appearance::GetSidebarDensityMetricsForView(this).row_height;
}

int SidebarTreeView::DropGhostOffsetForRow(
    const gfx::Rect& unshifted_bounds) const {
  if (!UsesDropGhostPresentation()) {
    return 0;
  }
  // Shift every row at or below the insertion slot, including the source row
  // when dragging upward, so shifted neighbors never overlap the source slot
  // or tear a split row apart (#101).
  const std::optional<int> slot_y = InsertionSlotY(*drop_indicator_);
  return slot_y.has_value() && unshifted_bounds.y() >= *slot_y
             ? DropGhostHeight()
             : 0;
}

void SidebarTreeView::SetDropIndicator(std::optional<DropIndicator> indicator) {
  if (drop_indicator_ == indicator) {
    return;
  }
  const bool had_drop_ghost = UsesDropGhostPresentation();
  const std::optional<base::Uuid> old_target =
      drop_indicator_.has_value() ? drop_indicator_->target_node_id
                                  : std::nullopt;
  drop_indicator_ = std::move(indicator);
  drag_target_accepting_ = drop_indicator_.has_value();
  if (old_target.has_value()) {
    if (SidebarTreeRowView* row = GetMaterializedRowForTesting(*old_target)) {
      row->SetDropPosition(std::nullopt);
      row->SetSplitDropTarget(false);
    }
  }
  if (drop_indicator_.has_value() &&
      drop_indicator_->target_node_id.has_value()) {
    if (SidebarTreeRowView* row =
            GetMaterializedRowForTesting(*drop_indicator_->target_node_id)) {
      row->SetDropPosition(drop_indicator_->position);
      row->SetSplitDropTarget(drop_indicator_->action ==
                              DropIndicator::Action::kSplit);
    }
  }
  UpdateInsertionMarker();
  UpdateDropGhostPresentation();
  const bool has_drop_ghost = UsesDropGhostPresentation();
  if (had_drop_ghost || has_drop_ghost) {
    // The gap opens, moves and closes by sliding the rows that follow the
    // slot (#101). The rows only re-read their offset in a synchronization;
    // without one, moving the slot between two rows left the old gap in place.
    // With reduced motion the rows jump to the new offset instead of sliding.
    row_bounds_animation_pending_ = gfx::Animation::ShouldRenderRichAnimation();
    ScheduleSynchronization(had_drop_ghost != has_drop_ghost);
  }
  UpdateFolderAutoExpand(drop_indicator_);
  SchedulePaint();
}

void SidebarTreeView::UpdateDropGhostPresentation() {
  if (!drop_ghost_) {
    return;
  }
  if (!UsesDropGhostPresentation()) {
    drop_ghost_->SetVisible(false);
    return;
  }
  const std::optional<int> slot_y = InsertionSlotY(*drop_indicator_);
  const tab_tree::TreeNode* source =
      model().GetNode(drop_indicator_->source_node_id);
  if (!slot_y.has_value() || !source) {
    drop_ghost_->SetVisible(false);
    return;
  }
  const gfx::Rect& target = *drop_indicator_->target_bounds;
  // Before and after keep the target's parent, so the ghost stands on the
  // target row's level (#99).
  const int left = std::clamp(std::max(target.x(), DropTargetLevelX()) +
                                  visual_style::kSidebarTabRowHorizontalInset,
                              0, width());
  const int right = std::clamp(
      target.right() - visual_style::kSidebarTabRowHorizontalInset, left, width());
  drop_ghost_->SetSubpixelRenderingEnabled(false);
  drop_ghost_->SetHorizontalAlignment(gfx::ALIGN_TO_HEAD);
  drop_ghost_->SetElideBehavior(gfx::ELIDE_TAIL);
  appearance::ApplySidebarDensityFont(drop_ghost_);
  drop_ghost_->SetText(source->title);
  drop_ghost_->SetEnabledColor(visual_style::kMutedText);
  drop_ghost_->SetBackground(views::CreateRoundedRectBackground(
      visual_style::kDropTargetSurface, visual_style::kSidebarTabCornerRadius));
  drop_ghost_->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::VH(0, visual_style::kSidebarTabRowHorizontalInset)));
  drop_ghost_->SetBounds(left, *slot_y, right - left, DropGhostHeight());
  drop_ghost_->SetPaintToLayer();
  drop_ghost_->layer()->SetOpacity(0.58f);
  drop_ghost_->SetVisible(true);
  KeepOverlaysOnTop();
}

void SidebarTreeView::KeepOverlaysOnTop() {
  // Every move invalidates the layout and this runs inside Layout(). Overlays
  // that each claim the last slot swap places forever and keep the browser
  // process busy with one layout per frame, so assign fixed slots, last first.
  std::vector<views::View*> overlays;
  for (const auto& [key, area] : split_resize_areas_) {
    overlays.push_back(area);
  }
  for (views::View* overlay : {static_cast<views::View*>(drop_ghost_.get()),
                               static_cast<views::View*>(
                                   insertion_marker_.get())}) {
    if (overlay) {
      overlays.push_back(overlay);
    }
  }
  size_t slot = children().size();
  for (views::View* overlay : base::Reversed(overlays)) {
    ReorderChildView(overlay, --slot);
  }
}

}  // namespace ahoi::sidebar
