// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SPLIT_DROP_PANE_DROP_ZONE_H_
#define AHOI_BROWSER_UI_SPLIT_DROP_PANE_DROP_ZONE_H_

#include <optional>
#include <vector>

#include "components/split_tabs/split_tab_visual_data.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::split_drop {

// One of the four directed drop zones inside a visible pane. The same value is
// produced by a tab dropped on the pane's content surface and by a tab dropped
// on that pane's tab-strip segment in the sidebar. Keeping one enum (and one
// classifier below) is what prevents two drag models from disagreeing about
// the same pointer position.
enum class DropZone { kLeft, kRight, kTop, kBottom };

// Fraction of a pane edge that accepts a drop. Hit testing and the painted
// preview both derive their extent from this value, so a highlighted band is
// always a committable target.
double DropZoneActivationFraction();

// True for the physical leading half of the split axis (left or top). Pane
// order and layout both follow this single answer.
bool IsLeadingZone(DropZone zone);

// Left/right zones request columns, top/bottom zones request rows.
split_tabs::SplitTabLayout LayoutForZone(DropZone zone);

// Returns no zone for the neutral center. `retained_zone` is used only while
// the pointer remains inside that zone's slightly larger hysteresis surface;
// it prevents adjacent edge targets from flickering around their boundary.
std::optional<DropZone> ClassifyDropZone(
    const gfx::Point& point,
    const gfx::Rect& pane_bounds,
    std::optional<DropZone> retained_zone = std::nullopt);

// The complete, model-free outcome of one pane-directed drop: the absolute
// pane order (source included) plus the layout and arrangement it selects.
struct PaneDropPlan {
  std::vector<int> order;
  split_tabs::SplitTabLayout layout = split_tabs::SplitTabLayout::kSideBySide;
  split_tabs::SplitTabArrangement arrangement =
      split_tabs::SplitTabArrangement::kLinear;

  bool operator==(const PaneDropPlan&) const = default;
};

// Resolves a drop of `source_handle` on `target_handle`'s zone inside one
// split. `pane_order` is the current visual order of that split and contains
// `source_handle` exactly when `source_is_member`. This is the single decision
// used by content drops (CalculateDropIntent) and by tab-strip drops
// (PlacePaneAtDropZone), so a pointed edge can never mean two different things
// on the two surfaces. Returns nullopt when no bounded plan exists (unknown
// handle, five panes, a member that is not in the order, ...).
std::optional<PaneDropPlan> PlanPaneDrop(
    const std::vector<int>& pane_order,
    int source_handle,
    int target_handle,
    DropZone zone,
    split_tabs::SplitTabLayout current_layout,
    bool source_is_member);

}  // namespace ahoi::split_drop

#endif  // AHOI_BROWSER_UI_SPLIT_DROP_PANE_DROP_ZONE_H_
