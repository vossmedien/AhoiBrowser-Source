// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <set>
#include <tuple>
#include <unordered_set>
#include <utility>

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/numerics/safe_conversions.h"
#include "base/task/single_thread_task_runner.h"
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
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/drag_utils.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

int SidebarTreeView::DropTargetLevelX() const {
  const std::optional<size_t> row_index =
      model().GetRowForNode(*drop_indicator_->target_node_id);
  return row_index.has_value() && *row_index < model().rows().size()
             ? base::saturated_cast<int>(model().rows()[*row_index].depth) *
                   SidebarTreeRowView::kIndentWidth
             : 0;
}

void SidebarTreeView::UpdateInsertionMarker() {
  if (!insertion_marker_) {
    return;
  }
  if (UsesDropGhostPresentation()) {
    insertion_marker_->SetVisible(false);
    return;
  }
  const std::optional<int> slot_y = drop_indicator_.has_value()
                                        ? InsertionSlotY(*drop_indicator_)
                                        : std::nullopt;
  if (!slot_y.has_value() || !drop_indicator_->target_bounds.has_value() ||
      width() <= 20 || height() <= 0) {
    insertion_marker_->SetVisible(false);
    return;
  }

  // The slot is derived solely from the validated, stabilized target bounds,
  // so it stays fixed while the pointer moves within an edge zone. Before and
  // after keep the target's parent, hence the stroke starts on the target
  // row's level (#99).
  const gfx::Rect& target_bounds = *drop_indicator_->target_bounds;
  constexpr int kMarkerHeight = kInsertionRingDiameter;
  constexpr int kMinimumStroke = 3 * kInsertionRingDiameter;
  // Extracting a pane lands it as an ordinary row next to its split group, so
  // the stroke spans the row level rather than the source segment.
  const bool extract =
      drop_indicator_->action == DropIndicator::Action::kExtractSplitPane;
  const int right = (extract ? width() : target_bounds.right()) -
                    visual_style::kSidebarTabRowHorizontalInset;
  // Other split segments already carry their anchor indentation in their x;
  // an ordinary row spans the full width and contributes its depth here.
  const int level_x = DropTargetLevelX();
  const int left = std::clamp(
      (extract ? level_x : std::max(target_bounds.x(), level_x)) +
          visual_style::kSidebarTabRowHorizontalInset,
      0, std::max(right - kMinimumStroke, 0));
  const int y = std::clamp(*slot_y - kMarkerHeight / 2, 0,
                           std::max(height() - kMarkerHeight, 0));
  insertion_marker_->SetBounds(left, y, std::max(right - left, 0),
                               kMarkerHeight);
  insertion_marker_->SetVisible(true);
  ReorderChildView(insertion_marker_, children().size() - 1);
}

}  // namespace ahoi::sidebar
