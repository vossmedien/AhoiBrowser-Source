// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <optional>

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"

namespace ahoi::sidebar {

OpenTabDropPosition OpenTabDropPositionForY(int y, int row_height) {
  const int edge_zone = GetSidebarEdgeDropTargetExtent(row_height);
  if (y < edge_zone) {
    return OpenTabDropPosition::kBefore;
  }
  if (y >= row_height - edge_zone) {
    return OpenTabDropPosition::kAfter;
  }
  return OpenTabDropPosition::kSplit;
}

gfx::RectF GetOpenTabInsertionIndicatorBounds(const gfx::Rect& row_bounds,
                                              bool after) {
  constexpr int kBand = SidebarTreeView::kInsertionRingDiameter;
  gfx::Rect band(row_bounds);
  band.Inset(gfx::Insets::VH(0, visual_style::kSidebarTabRowHorizontalInset));
  const int band_height = std::min(kBand, row_bounds.height());
  band.set_height(band_height);
  band.set_y(after ? row_bounds.bottom() - band_height : row_bounds.y());
  return gfx::RectF(band);
}

OpenTabDropPosition NearestOpenTabDropEdge(int y, int row_height) {
  return y < row_height / 2 ? OpenTabDropPosition::kBefore
                            : OpenTabDropPosition::kAfter;
}

std::optional<split_drop::DropZone> PaneDropZoneForPosition(
    OpenTabDropPosition position) {
  switch (position) {
    case OpenTabDropPosition::kPaneLeft:
      return split_drop::DropZone::kLeft;
    case OpenTabDropPosition::kPaneRight:
      return split_drop::DropZone::kRight;
    case OpenTabDropPosition::kPaneTop:
      return split_drop::DropZone::kTop;
    case OpenTabDropPosition::kPaneBottom:
      return split_drop::DropZone::kBottom;
    case OpenTabDropPosition::kBefore:
    case OpenTabDropPosition::kSplit:
    case OpenTabDropPosition::kAfter:
      return std::nullopt;
  }
  return std::nullopt;
}

OpenTabDropPosition OpenTabDropPositionForPaneZone(
    split_drop::DropZone zone) {
  switch (zone) {
    case split_drop::DropZone::kLeft:
      return OpenTabDropPosition::kPaneLeft;
    case split_drop::DropZone::kRight:
      return OpenTabDropPosition::kPaneRight;
    case split_drop::DropZone::kTop:
      return OpenTabDropPosition::kPaneTop;
    case split_drop::DropZone::kBottom:
      return OpenTabDropPosition::kPaneBottom;
  }
  return OpenTabDropPosition::kSplit;
}

bool IsPaneDropPosition(OpenTabDropPosition position) {
  return PaneDropZoneForPosition(position).has_value();
}

std::optional<split_drop::DropZone> OpenTabPaneDropZone(
    const gfx::Point& point,
    const gfx::Rect& segment_bounds,
    std::optional<split_drop::DropZone> retained_zone) {
  return split_drop::ClassifyDropZone(point, segment_bounds, retained_zone);
}

bool KeepsOpenTabDropPosition(OpenTabDropPosition current,
                              std::optional<OpenTabDropPosition> next,
                              int y,
                              int row_height) {
  // Pane-directed positions latch through the shared zone retention in
  // OpenTabPaneDropZone(); the vertical row hysteresis must not reinterpret
  // them.
  if (IsPaneDropPosition(current) ||
      (next.has_value() && IsPaneDropPosition(*next))) {
    return false;
  }
  constexpr int kDropZoneHysteresis = 4;
  const int edge_extent = GetSidebarEdgeDropTargetExtent(row_height);
  const int before_boundary = edge_extent;
  const int after_boundary = row_height - edge_extent;
  const int center_boundary = row_height / 2;
  return (current == OpenTabDropPosition::kBefore &&
          next == OpenTabDropPosition::kSplit &&
          y < before_boundary + kDropZoneHysteresis) ||
         (current == OpenTabDropPosition::kSplit &&
          next == OpenTabDropPosition::kBefore &&
          y >= before_boundary - kDropZoneHysteresis) ||
         (current == OpenTabDropPosition::kAfter &&
          next == OpenTabDropPosition::kSplit &&
          y >= after_boundary - kDropZoneHysteresis) ||
         (current == OpenTabDropPosition::kSplit &&
          next == OpenTabDropPosition::kAfter &&
          y < after_boundary + kDropZoneHysteresis) ||
         (current == OpenTabDropPosition::kBefore &&
          next == OpenTabDropPosition::kAfter &&
          y < center_boundary + kDropZoneHysteresis) ||
         (current == OpenTabDropPosition::kAfter &&
          next == OpenTabDropPosition::kBefore &&
          y >= center_boundary - kDropZoneHysteresis);
}

}  // namespace ahoi::sidebar
