// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"

#include <algorithm>

#include "ahoi/browser/ui/visual_style.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/insets.h"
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

int SidebarTreeView::DropGhostOffsetForRow(
    const base::Uuid& node_id,
    const gfx::Rect& unshifted_bounds) const {
  if (!UsesDropGhostPresentation() ||
      node_id == drop_indicator_->source_node_id) {
    return 0;
  }
  const std::optional<int> slot_y = InsertionSlotY(*drop_indicator_);
  return slot_y.has_value() && unshifted_bounds.y() >= *slot_y
             ? kDropGhostHeight
             : 0;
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
  const int left = std::clamp(
      target.x() + visual_style::kSidebarTabRowHorizontalInset, 0, width());
  const int right = std::clamp(
      target.right() - visual_style::kSidebarTabRowHorizontalInset, left, width());
  drop_ghost_->SetText(source->title);
  drop_ghost_->SetEnabledColor(visual_style::kMutedText);
  drop_ghost_->SetBackground(views::CreateRoundedRectBackground(
      visual_style::kDropTargetSurface, visual_style::kRowCornerRadius));
  drop_ghost_->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::VH(0, visual_style::kSidebarTabRowHorizontalInset)));
  drop_ghost_->SetBounds(left, *slot_y, right - left, kDropGhostHeight);
  drop_ghost_->SetPaintToLayer();
  drop_ghost_->layer()->SetOpacity(0.58f);
  drop_ghost_->SetVisible(true);
  ReorderChildView(drop_ghost_, children().size() - 1u);
}

}  // namespace ahoi::sidebar
