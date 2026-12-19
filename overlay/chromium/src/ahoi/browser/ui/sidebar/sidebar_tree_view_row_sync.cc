// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_resize_area.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/numerics/safe_conversions.h"
#include "base/time/time.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/drag_utils.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

void SidebarTreeView::SynchronizeRows(const gfx::Rect& visible_bounds) {
  if (in_batch_update_ ||
      (pending_folder_reveal_ && !pending_folder_reveal_->splice_ready)) {
    // A folder changes its own expanded flag before the child splice. Do not
    // recycle completed exit rows against that intermediate model: reopening
    // must get the chance to reclaim those same UUIDs in OnRowsInserted.
    synchronization_pending_ = true;
    return;
  }
  if (visible_bounds.IsEmpty()) {
    // A presentation animation can temporarily clip the effective viewport to
    // zero even though the persistent model and the tree's own bounds are
    // unchanged. Treat that as deferred materialization. Recycling here makes
    // the saved section stay blank after reveal because the final compositor
    // frame need not change any descendant's numerical bounds. The retained
    // set is already bounded to the previous viewport plus overscan. The frame
    // host explicitly schedules a stable non-empty synchronization after a
    // completed reveal so hidden mutations are still reconciled.
    return;
  }
  // A search result is a transient navigation surface. If filtering begins
  // while a rename field is open, end that edit without stealing focus back
  // from the search field or committing text against a projected row.
  if (model().is_search_projection_active() && editing_node_id_.has_value()) {
    if (SidebarTreeRowView* editing_row =
            GetMaterializedRowForTesting(*editing_node_id_)) {
      editing_row->StopEditing(/*restore_model_title=*/true);
    }
    editing_node_id_.reset();
  }
  const bool native_drag_in_progress =
      std::ranges::any_of(materialized_rows_, [](const auto& entry) {
        return entry.second && entry.second->is_native_drag_in_progress();
      });
  const bool rich_motion =
      CanAnimateRows() && !native_drag_in_progress;
  if (!rich_motion && row_bounds_animator_.IsAnimating()) {
    row_bounds_animator_.Cancel();
  }
  if (!rich_motion && preferred_height_animation_active_) {
    preferred_height_animation_.Reset(1.0);
    preferred_height_animation_active_ = false;
  }
  const std::vector<SidebarTreeViewModel::Row>& rows = model().rows();
  const std::vector<VisualRow> visual_rows = BuildVisualRows();
  const std::vector<VisualPosition> visual_positions =
      BuildVisualPositions(visual_rows);
  const VisibleRange range =
      CalculateVisibleRange(visual_rows, visible_bounds, kOverscanRows);

  std::vector<size_t> desired_indices;
  desired_indices.reserve((range.past_last - range.first) * 3U +
                          (editing_node_id_.has_value() ? 3U : 0U));
  std::unordered_set<base::Uuid, base::UuidHash> desired;
  desired.reserve(desired_indices.capacity());
  for (size_t visual_index = range.first; visual_index < range.past_last;
       ++visual_index) {
    for (const size_t model_index : visual_rows[visual_index].model_indices) {
      desired_indices.push_back(model_index);
      desired.insert(rows[model_index].node_id);
    }
  }
  if (editing_node_id_.has_value()) {
    const std::optional<size_t> editing_index =
        model().GetRowForNode(*editing_node_id_);
    if (editing_index.has_value() && visual_positions[*editing_index].present) {
      const VisualRow& editing_visual_row =
          visual_rows[visual_positions[*editing_index].visual_row];
      for (const size_t model_index : editing_visual_row.model_indices) {
        if (desired.insert(rows[model_index].node_id).second) {
          desired_indices.push_back(model_index);
        }
      }
    }
  }
  // Scrolling can change the virtualized viewport while AppKit owns the
  // pointer. Keep the source visual row materialized so Widget::dragged_view()
  // remains valid through OnDragDone(), even when the source would otherwise
  // move outside the overscan range.
  for (const auto& entry : materialized_rows_) {
    if (!entry.second) {
      continue;
    }
    const bool moving_through_viewport =
        rich_motion &&
        (row_bounds_animation_pending_ ||
         row_bounds_animator_.IsAnimating(entry.second)) &&
        entry.second->bounds().Intersects(visible_bounds);
    if (!entry.second->is_dragging_for_presentation() &&
        !moving_through_viewport) {
      continue;
    }
    const std::optional<size_t> dragged_index =
        model().GetRowForNode(entry.first);
    if (!dragged_index.has_value() ||
        !visual_positions[*dragged_index].present) {
      continue;
    }
    const VisualRow& dragged_visual_row =
        visual_rows[visual_positions[*dragged_index].visual_row];
    for (const size_t model_index : dragged_visual_row.model_indices) {
      if (desired.insert(rows[model_index].node_id).second) {
        desired_indices.push_back(model_index);
      }
    }
  }
  std::ranges::sort(desired_indices, {}, [&](size_t model_index) {
    const VisualPosition& position = visual_positions[model_index];
    return std::pair(position.visual_row, position.segment);
  });

  std::vector<base::Uuid> stale;
  stale.reserve(materialized_rows_.size());
  for (const auto& entry : materialized_rows_) {
    if (!desired.contains(entry.first)) {
      stale.push_back(entry.first);
    }
  }
  for (const base::Uuid& node_id : stale) {
    auto* row = GetMaterializedRowForTesting(node_id);
    if (exiting_rows_.contains(node_id) && rich_motion && row &&
        row_bounds_animator_.IsAnimating(row)) {
      continue;
    }
    RecycleRow(node_id);
  }

  // ScrollView can momentarily keep the contents view at its previous width
  // while reporting the already-resized viewport through `visible_bounds`.
  // Rows must follow that live viewport immediately; using the larger stale
  // contents width clips titles and trailing actions during sidebar resize.
  const int row_width = visible_bounds.width() > 0 ? visible_bounds.width()
                                                   : std::max(width(), 1);
  materialized_split_clip_groups_.clear();
  size_t child_order = 0;
  for (const size_t index : desired_indices) {
    CHECK_LT(index, rows.size());
    const base::Uuid& node_id = rows[index].node_id;
    const tab_tree::TreeNode* node = model().GetNode(node_id);
    CHECK(node);
    SidebarTreeRowView* row = GetMaterializedRowForTesting(node_id);
    const bool was_materialized = row != nullptr;
    if (!row) {
      row = AcquireRow();
      materialized_rows_.emplace(node_id, row);
    }
    // Reopening during collapse restores the very same row/UUID and retargets
    // from its current bounds; a queued old cleanup cannot recycle it.
    exiting_rows_.erase(node_id);
    row->SetExiting(false);
    // Search rows preserve activation and keyboard navigation, but cannot be
    // a reorder source. Clearing the projection restores the same recycled
    // row's controller on the next synchronization.
    row->set_drag_controller(model().is_search_projection_active() ? nullptr
                                                                   : this);
    const VisualPosition& position = visual_positions[index];
    if (position.segment == 0 && position.segment_count > 1) {
      auto& group = materialized_split_clip_groups_.emplace_back();
      for (size_t member : visual_rows[position.visual_row].model_indices) {
        group.push_back(rows[member].node_id);
      }
    }
    row->Bind(
        index, rows[index], *node,
        model().selected_node_id() == node_id,
        position.segment, position.segment_count,
        delegate_ ? delegate_->GetSavedPageIcon(*node) : ui::ImageModel(),
        delegate_ ? delegate_->GetSavedPageMediaIndicator(*node)
                  : ui::ImageModel(),
        delegate_ ? delegate_->GetSavedPageStatusText(*node) : std::u16string(),
        delegate_ ? delegate_->GetSavedPageDragThumbnails(node_id)
                  : std::vector<gfx::ImageSkia>(),
        delegate_ && delegate_->IsSavedPageRunning(node_id),
        delegate_ && delegate_->IsSavedPageSleeping(node_id),
        delegate_ && delegate_->IsSavedPageBookmarked(*node));
    // A materialized row may have been recycled from another page. Only a
    // changed marker may repaint the row: other rows stay unpainted (#138).
    const bool remote_selected =
        delegate_ && delegate_->IsRemoteTabSelected(node_id);
    if (remote_selected != (row->GetBorder() != nullptr)) {
      row->SetBorder(remote_selected ? CreateRemoteSelectionDot() : nullptr);
    }
    row->SetMultiSelected(IsMultiSelected(node_id));
    const bool is_drop_target = drop_indicator_.has_value() &&
                                drop_indicator_->target_node_id == node_id;
    row->SetDropPosition(is_drop_target
                             ? std::make_optional(drop_indicator_->position)
                             : std::nullopt);
    row->SetSplitDropTarget(is_drop_target &&
                            drop_indicator_->action ==
                                DropIndicator::Action::kSplit);
    gfx::Rect target_bounds = GetSegmentBounds(
        visual_rows[position.visual_row], position.segment, row_width);
    target_bounds.Offset(0, DropGhostOffsetForRow(target_bounds));
    PositionRow(row, target_bounds, row_bounds_animation_pending_ && rich_motion,
                was_materialized, FolderEntryOrigin(index));
    if (position.segment_count == 1) {
      row->SetSplitGroupClipBounds(std::nullopt);
    }
    ReorderChildView(row, child_order++);
  }
  row_bounds_animation_pending_ = false;
  if (pending_folder_reveal_ && pending_folder_reveal_->splice_ready) {
    pending_folder_reveal_.reset();
  }
  std::erase_if(exiting_split_clip_groups_, [this](const auto& group) {
    return std::ranges::none_of(group, [this](const base::Uuid& id) {
      return exiting_rows_.contains(id);
    });
  });
  UpdateAnimatedSplitClips();
  SynchronizeSplitResizeAreas(visual_rows, range, row_width,
                              native_drag_in_progress);
  UpdateInsertionMarker();
  UpdateDropGhostPresentation();
  ReorderChildView(insertion_marker_, children().size() - 1u);
  UpdateActiveDescendant();
}

}  // namespace ahoi::sidebar
