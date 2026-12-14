// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/split_drop/split_drop_intent.h"

#include <algorithm>
#include <utility>

namespace ahoi::split_drop {

namespace {

constexpr size_t kMaximumPaneCount = 4;
// Stands in for a source that is not part of the target split yet; the plan
// only needs a stable slot for it, and ToEntries() turns it into the source
// entry.
constexpr int kSourcePlaceholder = -1;
constexpr int kOuterEdgeTolerance = 2;

int DetachDropZoneExtent(int pane_extent) {
  constexpr double kEdgeFraction = 0.36;
  constexpr int kMinimumExtent = 72;
  constexpr int kMaximumExtent = 160;
  const int scaled = static_cast<int>(pane_extent * kEdgeFraction);
  return std::min(std::max(1, pane_extent / 2),
                  std::clamp(scaled, kMinimumExtent, kMaximumExtent));
}

gfx::Rect HighlightForZone(const gfx::Rect& pane, DropZone zone) {
  gfx::Rect highlight = pane;
  const double activation_fraction = DropZoneActivationFraction();
  if (zone == DropZone::kLeft || zone == DropZone::kRight) {
    const int width = std::max(
        1, static_cast<int>(pane.width() * activation_fraction));
    highlight.set_width(width);
    if (zone == DropZone::kRight) {
      highlight.set_x(pane.right() - width);
    }
  } else {
    const int height = std::max(
        1, static_cast<int>(pane.height() * activation_fraction));
    highlight.set_height(height);
    if (zone == DropZone::kBottom) {
      highlight.set_y(pane.bottom() - height);
    }
  }
  highlight.Inset(4);
  return highlight;
}

gfx::Rect HighlightForDetachZone(const gfx::Rect& pane, DropZone zone) {
  gfx::Rect highlight = pane;
  if (zone == DropZone::kLeft || zone == DropZone::kRight) {
    const int width = DetachDropZoneExtent(pane.width());
    highlight.set_width(width);
    if (zone == DropZone::kRight) {
      highlight.set_x(pane.right() - width);
    }
  } else {
    const int height = DetachDropZoneExtent(pane.height());
    highlight.set_height(height);
    if (zone == DropZone::kBottom) {
      highlight.set_y(pane.bottom() - height);
    }
  }
  highlight.Inset(4);
  return highlight;
}

gfx::Rect VisiblePaneBounds(const std::vector<SplitDropPane>& visible_panes) {
  gfx::Rect bounds;
  for (const SplitDropPane& pane : visible_panes) {
    if (!pane.bounds.IsEmpty()) {
      bounds.Union(pane.bounds);
    }
  }
  return bounds;
}

std::optional<DropZone> DetachZoneForPoint(
    const gfx::Point& point,
    const gfx::Rect& source_pane,
    const gfx::Rect& all_panes,
    split_tabs::SplitTabLayout layout,
    std::optional<DropZone> retained_zone) {
  if (source_pane.IsEmpty() || all_panes.IsEmpty() ||
      !source_pane.Contains(point)) {
    return std::nullopt;
  }

  std::optional<std::pair<int, DropZone>> nearest;
  const auto consider = [&nearest](bool eligible, int distance, DropZone zone) {
    if (eligible && distance >= 0 &&
        (!nearest.has_value() || distance < nearest->first)) {
      nearest = std::pair(distance, zone);
    }
  };

  if (layout == split_tabs::SplitTabLayout::kSideBySide) {
    // Hit and preview derive from the same semantic extent (the preview keeps
    // its four-DIP chrome inset). This makes leading and trailing panes equally
    // easy to pull out and avoids a tinted-but-rejected edge band.
    const int hit_extent = DetachDropZoneExtent(source_pane.width());
    consider(source_pane.x() <= all_panes.x() + kOuterEdgeTolerance &&
                 point.x() - source_pane.x() <= hit_extent,
             point.x() - source_pane.x(), DropZone::kLeft);
    consider(source_pane.right() >= all_panes.right() - kOuterEdgeTolerance &&
                 source_pane.right() - point.x() <= hit_extent,
             source_pane.right() - point.x(), DropZone::kRight);
  } else {
    const int hit_extent = DetachDropZoneExtent(source_pane.height());
    consider(source_pane.y() <= all_panes.y() + kOuterEdgeTolerance &&
                 point.y() - source_pane.y() <= hit_extent,
             point.y() - source_pane.y(), DropZone::kTop);
    consider(source_pane.bottom() >= all_panes.bottom() - kOuterEdgeTolerance &&
                 source_pane.bottom() - point.y() <= hit_extent,
             source_pane.bottom() - point.y(), DropZone::kBottom);
  }
  if (nearest.has_value()) {
    return nearest->second;
  }

  // Once a detach preview is visible, allow a small retreat from its active
  // edge without making the target flash. Never retain across the split axis,
  // an interior pane edge or more than half of the source pane.
  if (!retained_zone.has_value()) {
    return std::nullopt;
  }
  constexpr int kDetachHysteresis = 16;
  if (layout == split_tabs::SplitTabLayout::kSideBySide) {
    const int retained_extent =
        std::min(source_pane.width() / 2,
                 DetachDropZoneExtent(source_pane.width()) + kDetachHysteresis);
    if (*retained_zone == DropZone::kLeft &&
        source_pane.x() <= all_panes.x() + kOuterEdgeTolerance &&
        point.x() - source_pane.x() <= retained_extent) {
      return retained_zone;
    }
    if (*retained_zone == DropZone::kRight &&
        source_pane.right() >= all_panes.right() - kOuterEdgeTolerance &&
        source_pane.right() - point.x() <= retained_extent) {
      return retained_zone;
    }
  } else {
    const int retained_extent = std::min(
        source_pane.height() / 2,
        DetachDropZoneExtent(source_pane.height()) + kDetachHysteresis);
    if (*retained_zone == DropZone::kTop &&
        source_pane.y() <= all_panes.y() + kOuterEdgeTolerance &&
        point.y() - source_pane.y() <= retained_extent) {
      return retained_zone;
    }
    if (*retained_zone == DropZone::kBottom &&
        source_pane.bottom() >= all_panes.bottom() - kOuterEdgeTolerance &&
        source_pane.bottom() - point.y() <= retained_extent) {
      return retained_zone;
    }
  }
  return std::nullopt;
}

std::vector<int> NormalizedTargetOrder(const SplitDropTabState& target) {
  if (!target.split_order.empty()) {
    return target.split_order;
  }
  return target.tab_handle >= 0 ? std::vector<int>{target.tab_handle}
                                : std::vector<int>();
}

std::vector<DropOrderEntry> ToEntries(const std::vector<int>& handles,
                                      int source_handle,
                                      bool source_is_member) {
  std::vector<DropOrderEntry> entries;
  entries.reserve(handles.size());
  for (int handle : handles) {
    // A source that is already a member of this split stays an existing
    // handle in the desired order. Only a new/unsplit source is represented
    // by the source placeholder.
    const bool is_new_source = !source_is_member && handle == source_handle;
    entries.push_back(is_new_source ? DropOrderEntry::Source()
                                    : DropOrderEntry::Existing(handle));
  }
  return entries;
}

}  // namespace

DropOrderEntry DropOrderEntry::Source() {
  return {.is_source = true};
}

DropOrderEntry DropOrderEntry::Existing(int tab_handle) {
  return {.is_source = false, .existing_tab_handle = tab_handle};
}

std::optional<size_t> HitTestVisiblePane(
    const gfx::Point& point,
    const std::vector<SplitDropPane>& visible_panes) {
  for (size_t index = 0; index < visible_panes.size(); ++index) {
    if (!visible_panes[index].bounds.IsEmpty() &&
        visible_panes[index].bounds.Contains(point)) {
      return index;
    }
  }
  return std::nullopt;
}

std::optional<DropIntent> CalculateDropIntent(
    const drag::SidebarTabDragPayload& payload,
    const std::optional<SplitDropTabState>& source_state,
    const SplitDropTabState& target_state,
    size_t target_pane_index,
    const gfx::Point& point,
    const std::vector<SplitDropPane>& visible_panes,
    std::optional<DropZone> retained_zone) {
  if (!payload.is_valid() || target_state.tab_handle < 0 ||
      (!source_state.has_value() && !payload.is_saved_tab())) {
    return std::nullopt;
  }
  auto pane_it = std::ranges::find(visible_panes, target_pane_index,
                                   &SplitDropPane::pane_index);
  if (pane_it == visible_panes.end() || !pane_it->bounds.Contains(point)) {
    return std::nullopt;
  }

  const std::vector<int> target_order = NormalizedTargetOrder(target_state);
  auto target_position =
      std::ranges::find(target_order, target_state.tab_handle);
  if (target_order.empty() || target_order.size() > kMaximumPaneCount ||
      target_position == target_order.end()) {
    return std::nullopt;
  }

  // Dragging a visible split pane onto its own physical outer edge means
  // detaching that pane, not reordering it before/after itself. The split's
  // orientation selects the valid axis, while the pane/group geometry selects
  // the actual leading or trailing outside edge. Interior edges deliberately
  // keep their existing split/reorder semantics.
  if (source_state.has_value() && source_state->split_id.has_value() &&
      source_state->tab_handle == target_state.tab_handle &&
      source_state->split_id == target_state.split_id &&
      source_state->split_order == target_order &&
      source_state->split_order.size() >= 2u &&
      source_state->split_order.size() == visible_panes.size()) {
    const std::optional<DropZone> detach_zone = DetachZoneForPoint(
        point, pane_it->bounds, VisiblePaneBounds(visible_panes),
        source_state->split_layout, retained_zone);
    if (!detach_zone.has_value()) {
      return std::nullopt;
    }
    return DropIntent{.source = payload,
                      .action = DropAction::kDetachFromSplit,
                      .zone = *detach_zone,
                      .target_tab_handle = target_state.tab_handle,
                      .target_pane_index = target_pane_index,
                      .layout = source_state->split_layout,
                      .highlight_bounds = HighlightForDetachZone(
                          pane_it->bounds, *detach_zone)};
  }

  const std::optional<DropZone> classified_zone =
      ClassifyDropZone(point, pane_it->bounds, retained_zone);
  if (!classified_zone.has_value()) {
    return std::nullopt;
  }
  const DropZone zone = *classified_zone;
  DropIntent intent{
      .source = payload,
      .zone = zone,
      .target_tab_handle = target_state.tab_handle,
      .target_pane_index = target_pane_index,
      .layout = LayoutForZone(zone),
      .highlight_bounds = HighlightForZone(pane_it->bounds, zone)};

  if (source_state.has_value()) {
    if (source_state->tab_handle < 0 ||
        source_state->tab_handle == target_state.tab_handle) {
      return std::nullopt;
    }
    if (source_state->split_id.has_value()) {
      if (!target_state.split_id.has_value() ||
          source_state->split_id != target_state.split_id) {
        return std::nullopt;
      }
      const std::optional<PaneDropPlan> plan = PlanPaneDrop(
          target_order, source_state->tab_handle, target_state.tab_handle,
          zone, target_state.split_layout, /*source_is_member=*/true);
      if (!plan.has_value()) {
        return std::nullopt;
      }
      intent.action = DropAction::kReorderInSplit;
      intent.layout = plan->layout;
      intent.arrangement = plan->arrangement;
      intent.desired_order =
          ToEntries(plan->order, source_state->tab_handle, true);
      return intent;
    }
  }

  const std::optional<PaneDropPlan> plan =
      PlanPaneDrop(target_order, kSourcePlaceholder, target_state.tab_handle,
                   zone, target_state.split_layout,
                   /*source_is_member=*/false);
  if (!plan.has_value()) {
    return std::nullopt;
  }
  intent.action = DropAction::kCreateOrAddToSplit;
  intent.layout = plan->layout;
  intent.arrangement = plan->arrangement;
  intent.desired_order = ToEntries(plan->order, kSourcePlaceholder, false);
  return intent;
}

}  // namespace ahoi::split_drop
