// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/numerics/safe_conversions.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::sidebar {

// static
SidebarTreeView::VisibleRange SidebarTreeView::CalculateVisibleRange(
    const std::vector<VisualRow>& visual_rows,
    const gfx::Rect& visible_bounds,
    size_t overscan_rows) {
  if (visual_rows.empty() || visible_bounds.height() <= 0) {
    return {};
  }
  const int top = std::max(visible_bounds.y(), 0);
  const int bottom = std::max(visible_bounds.bottom(), top);
  auto first =
      std::lower_bound(visual_rows.begin(), visual_rows.end(), top,
                       [](const VisualRow& row, int y) {
                         return static_cast<int64_t>(row.y) + row.height <= y;
                       });
  auto past_last =
      std::lower_bound(first, visual_rows.end(), bottom,
                       [](const VisualRow& row, int y) { return row.y < y; });
  size_t first_index =
      static_cast<size_t>(std::distance(visual_rows.begin(), first));
  size_t past_last_index =
      static_cast<size_t>(std::distance(visual_rows.begin(), past_last));
  first_index = first_index > overscan_rows ? first_index - overscan_rows : 0;
  past_last_index =
      std::min(visual_rows.size(), past_last_index + overscan_rows);
  return {.first = first_index, .past_last = past_last_index};
}

// static
int SidebarTreeView::GetVisualRowsHeight(
    const std::vector<VisualRow>& visual_rows) {
  if (visual_rows.empty()) {
    return 0;
  }
  const VisualRow& last = visual_rows.back();
  return base::saturated_cast<int>(static_cast<int64_t>(last.y) + last.height);
}

// static
std::optional<size_t> SidebarTreeView::FindVisualRowAtY(
    const std::vector<VisualRow>& visual_rows,
    int y) {
  if (y < 0) {
    return std::nullopt;
  }
  auto found = std::lower_bound(
      visual_rows.begin(), visual_rows.end(), y,
      [](const VisualRow& row, int point_y) {
        return static_cast<int64_t>(row.y) + row.height <= point_y;
      });
  if (found == visual_rows.end() || y < found->y) {
    return std::nullopt;
  }
  return static_cast<size_t>(std::distance(visual_rows.begin(), found));
}

// static
SidebarTreeView::VisibleRange SidebarTreeView::CalculateVisibleRange(
    size_t row_count,
    const gfx::Rect& visible_bounds,
    size_t overscan_rows) {
  if (row_count == 0 || visible_bounds.height() <= 0) {
    return {};
  }
  const int top = std::max(0, visible_bounds.y());
  const int bottom = std::max(top, visible_bounds.bottom());
  size_t first = static_cast<size_t>(top / SidebarTreeRowView::kRowHeight);
  size_t past_last = static_cast<size_t>(
      (static_cast<int64_t>(bottom) + SidebarTreeRowView::kRowHeight - 1) /
      SidebarTreeRowView::kRowHeight);
  first = std::min(first, row_count);
  past_last = std::min(std::max(past_last, first), row_count);
  first = first > overscan_rows ? first - overscan_rows : 0;
  past_last = std::min(row_count, past_last + overscan_rows);
  return {.first = first, .past_last = past_last};
}

}  // namespace ahoi::sidebar
