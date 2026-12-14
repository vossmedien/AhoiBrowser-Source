// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/pane_drop_zone.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace ahoi::split_drop {

namespace {

// Edge bands are slightly narrower than the retention surface below. The
// difference is the hysteresis that stops the preview from flickering while a
// native drag rests on a zone boundary.
constexpr double kActivationFraction = 0.34;
constexpr double kRetentionFraction = 0.42;
constexpr double kSwitchAdvantage = 0.07;

struct ZoneDistance {
  double distance = 1.0;
  DropZone zone = DropZone::kRight;
};

std::array<ZoneDistance, 4> DistancesToPaneEdges(const gfx::Point& point,
                                                 const gfx::Rect& pane_bounds) {
  const double width = std::max(1, pane_bounds.width());
  const double height = std::max(1, pane_bounds.height());
  return {{{static_cast<double>(point.x() - pane_bounds.x()) / width,
            DropZone::kLeft},
           {static_cast<double>(pane_bounds.right() - point.x()) / width,
            DropZone::kRight},
           {static_cast<double>(point.y() - pane_bounds.y()) / height,
            DropZone::kTop},
           {static_cast<double>(pane_bounds.bottom() - point.y()) / height,
            DropZone::kBottom}}};
}

}  // namespace

double DropZoneActivationFraction() {
  return kActivationFraction;
}

bool IsLeadingZone(DropZone zone) {
  return zone == DropZone::kLeft || zone == DropZone::kTop;
}

split_tabs::SplitTabLayout LayoutForZone(DropZone zone) {
  return zone == DropZone::kLeft || zone == DropZone::kRight
             ? split_tabs::SplitTabLayout::kSideBySide
             : split_tabs::SplitTabLayout::kStacked;
}

std::optional<DropZone> ClassifyDropZone(
    const gfx::Point& point,
    const gfx::Rect& pane_bounds,
    std::optional<DropZone> retained_zone) {
  if (pane_bounds.IsEmpty() || !pane_bounds.Contains(point)) {
    return std::nullopt;
  }
  const std::array<ZoneDistance, 4> distances =
      DistancesToPaneEdges(point, pane_bounds);
  const auto nearest =
      std::ranges::min_element(distances, {}, &ZoneDistance::distance);

  if (retained_zone.has_value()) {
    const auto retained =
        std::ranges::find(distances, *retained_zone, &ZoneDistance::zone);
    if (retained != distances.end() &&
        retained->distance <= kRetentionFraction &&
        (nearest->zone == retained->zone ||
         nearest->distance + kSwitchAdvantage >= retained->distance)) {
      return retained->zone;
    }
  }

  return nearest->distance <= kActivationFraction
             ? std::make_optional(nearest->zone)
             : std::nullopt;
}

std::optional<PaneDropPlan> PlanPaneDrop(
    const std::vector<int>& pane_order,
    int source_handle,
    int target_handle,
    DropZone zone,
    split_tabs::SplitTabLayout current_layout,
    bool source_is_member) {
  if (pane_order.empty() ||
      pane_order.size() > split_tabs::SplitTabVisualData::kMaxPanes ||
      source_handle == target_handle) {
    return std::nullopt;
  }
  const auto target_position = std::ranges::find(pane_order, target_handle);
  if (target_position == pane_order.end()) {
    return std::nullopt;
  }
  const size_t target_index =
      static_cast<size_t>(target_position - pane_order.begin());
  const bool leading = IsLeadingZone(zone);

  PaneDropPlan plan;
  if (source_is_member) {
    const auto source_position = std::ranges::find(pane_order, source_handle);
    if (source_position == pane_order.end() || pane_order.size() < 2u) {
      return std::nullopt;
    }
    const size_t source_index =
        static_cast<size_t>(source_position - pane_order.begin());
    if (pane_order.size() == 2u) {
      // Two panes: the pointed edge decides both order and axis.
      plan.order = leading ? std::vector<int>{source_handle, target_handle}
                           : std::vector<int>{target_handle, source_handle};
      plan.layout = LayoutForZone(zone);
      return plan;
    }
    if (pane_order.size() == 3u && LayoutForZone(zone) != current_layout) {
      // Cross-axis drops make the untouched pane the main pane and split the
      // target pane with the source. Pane zero is Chromium's logical main
      // pane; the arrangement places it at the correct physical edge.
      const auto other = std::ranges::find_if(pane_order, [&](int handle) {
        return handle != source_handle && handle != target_handle;
      });
      if (other == pane_order.end()) {
        return std::nullopt;
      }
      const size_t other_index =
          static_cast<size_t>(other - pane_order.begin());
      plan.layout = current_layout;
      plan.arrangement = other_index < target_index
                             ? split_tabs::SplitTabArrangement::kMainStart
                             : split_tabs::SplitTabArrangement::kMainEnd;
      plan.order = leading
                       ? std::vector<int>{*other, source_handle, target_handle}
                       : std::vector<int>{*other, target_handle, source_handle};
      return plan;
    }
    // Linear drops use the pointed edge as before/after. A four-pane split
    // stays a grid and moves the source into the target slot.
    const bool grid = pane_order.size() == 4u;
    const size_t destination =
        grid ? target_index : target_index + (leading ? 0u : 1u);
    std::vector<int> reordered = pane_order;
    reordered.erase(reordered.begin() + source_index);
    size_t adjusted_destination = destination;
    if (!grid && source_index < destination) {
      --adjusted_destination;
    }
    reordered.insert(
        reordered.begin() + std::min(adjusted_destination, reordered.size()),
        source_handle);
    plan.order = std::move(reordered);
    plan.layout = current_layout;
    return plan;
  }

  if (pane_order.size() > 3u) {
    return std::nullopt;
  }
  if (pane_order.size() == 1u) {
    plan.order = leading ? std::vector<int>{source_handle, target_handle}
                         : std::vector<int>{target_handle, source_handle};
    plan.layout = LayoutForZone(zone);
    return plan;
  }
  if (pane_order.size() == 2u && LayoutForZone(zone) != current_layout) {
    // See the member branch: the untouched pane becomes the main pane and the
    // pointed edge selects which physical side it takes.
    const size_t other_index = target_index == 0u ? 1u : 0u;
    const int other_handle = pane_order[other_index];
    plan.layout = current_layout;
    plan.arrangement = other_index == 0u
                           ? split_tabs::SplitTabArrangement::kMainStart
                           : split_tabs::SplitTabArrangement::kMainEnd;
    plan.order.push_back(other_handle);
    if (leading) {
      plan.order.push_back(source_handle);
      plan.order.push_back(target_handle);
    } else {
      plan.order.push_back(target_handle);
      plan.order.push_back(source_handle);
    }
    return plan;
  }
  const size_t insertion = target_index + (leading ? 0u : 1u);
  plan.order = pane_order;
  plan.order.insert(plan.order.begin() + insertion, source_handle);
  plan.layout = current_layout;
  return plan;
}

}  // namespace ahoi::split_drop
