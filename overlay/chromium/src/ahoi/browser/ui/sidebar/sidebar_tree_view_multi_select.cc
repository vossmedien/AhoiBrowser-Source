// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"

#include <algorithm>
#include <tuple>
#include <unordered_set>

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "base/time/time.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"

namespace ahoi::sidebar {

std::vector<base::Uuid> SidebarTreeView::visible_node_order() const {
  std::vector<base::Uuid> order;
  for (const VisualRow& visual : BuildVisualRows()) {
    for (size_t index : visual.model_indices) {
      order.push_back(model().rows()[index].node_id);
    }
  }
  return order;
}

std::vector<base::Uuid> SidebarTreeView::multi_selection() const {
  // Row order, so actions keep the visual order; rows hidden by a collapsed
  // folder or removed by another device drop out.
  std::vector<base::Uuid> ordered;
  const std::vector<base::Uuid> order =
      delegate_ ? delegate_->GetMultiSelectionRowOrder() : std::vector<base::Uuid>();
  for (const base::Uuid& id : order.empty() ? visible_node_order() : order) {
    if (std::ranges::contains(multi_selected_, id) &&
        !std::ranges::contains(ordered, id)) {
      ordered.push_back(id);
    }
  }
  return ordered;
}

bool SidebarTreeView::IsMultiSelected(const base::Uuid& node_id) const {
  return std::ranges::contains(multi_selected_, node_id);
}

void SidebarTreeView::PruneMultiSelectionToVisibleRows() {
  const auto order = delegate_ ? delegate_->GetMultiSelectionRowOrder()
                               : visible_node_order();
  std::erase_if(multi_selected_, [&order](const base::Uuid& id) {
    return !std::ranges::contains(order, id);
  });
  if (multi_anchor_ && !std::ranges::contains(order, *multi_anchor_)) {
    multi_anchor_.reset();
  }
  RefreshMultiSelectedRows();
}

void SidebarTreeView::ClearMultiSelection() {
  if (multi_selected_.empty() && !multi_anchor_.has_value()) {
    return;
  }
  multi_selected_.clear();
  multi_anchor_.reset();
  ++multi_selection_revision_;
  RefreshMultiSelectedRows();
}

void SidebarTreeView::ClearMultiSelectionIfUnchanged(uint64_t revision) {
  if (revision == multi_selection_revision_) {
    ClearMultiSelection();
  }
}

bool SidebarTreeView::HandleMultiSelectClick(const base::Uuid& node_id,
                                             const ui::MouseEvent& event) {
  const bool toggle = event.IsCommandDown();
  const bool extend = event.IsShiftDown();
  if (!toggle && !extend) {
    ClearMultiSelection();
    return false;
  }
  if (model().is_search_projection_active()) {
    return false;
  }
  auto order = delegate_ ? delegate_->GetMultiSelectionRowOrder()
                         : std::vector<base::Uuid>();
  if (order.empty()) {
    order = visible_node_order();
  }
  if (!std::ranges::contains(order, node_id)) {
    return false;
  }
  const auto active = delegate_ ? delegate_->GetMultiSelectionActiveNode()
                                 : std::nullopt;
  const auto selected = active.has_value() ? active : model().selected_node_id();
  // As in Finder, the first ⌘-/⇧-click adds to the row that is already
  // selected.
  if (multi_selected_.empty() && selected.has_value() && *selected != node_id &&
      std::ranges::contains(order, *selected)) {
    multi_selected_.push_back(*selected);
  }
  const std::optional<base::Uuid> anchor =
      multi_anchor_.has_value() ? multi_anchor_ : selected;
  const auto from = extend && anchor.has_value()
                        ? std::ranges::find(order, *anchor) : order.end();
  const auto to = std::ranges::find(order, node_id);
  if (from != order.end()) {
    if (!toggle) {
      multi_selected_.clear();
    }
    for (auto it = std::min(from, to); it <= std::max(from, to); ++it) {
      if (!std::ranges::contains(multi_selected_, *it)) {
        multi_selected_.push_back(*it);
      }
    }
  } else if (auto it = std::ranges::find(multi_selected_, node_id);
             it != multi_selected_.end()) {
    multi_selected_.erase(it);
    multi_anchor_ = node_id;
  } else {
    multi_selected_.push_back(node_id);
    multi_anchor_ = node_id;
  }
  ++multi_selection_revision_;
  RefreshMultiSelectedRows();
  return true;
}

void SidebarTreeView::RefreshMultiSelectedRows() {
  for (const SidebarTreeViewModel::Row& row : model().rows()) {
    if (SidebarTreeRowView* view = GetMaterializedRowForTesting(row.node_id)) {
      view->SetMultiSelected(IsMultiSelected(row.node_id));
    }
  }
  if (delegate_) {
    delegate_->OnMultiSelectionChanged();
  }
}

bool SidebarTreeView::HandleDeleteKeyPressed(bool selected_node_suppressed) {
  if (editing_node_id_.has_value()) {
    return false;
  }
  if (model().is_search_projection_active()) {
    return true;
  }
  if (!has_multi_selection()) {
    if (model().selected_node_id().has_value() && !selected_node_suppressed) {
      const base::Uuid node_id = *model().selected_node_id();
      if (delegate_ && delegate_->CloseTemporaryPageForDeletion(node_id)) {
        return true;
      }
      const auto result = controller_->DeleteNode(node_id, base::Time::Now());
      if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
        delegate_->OnMutationFailed(result);
      }
    }
    return true;
  }
  const std::vector<base::Uuid> ids = multi_selection();
  if (ids.empty()) {
    ClearMultiSelection();
    return true;
  }
  if (delegate_ &&
      delegate_->DeleteMultiSelectedNodes(ids, multi_selection_revision_)) {
    return true;
  }
  std::vector<base::Uuid> persistent_candidates;
  bool any_temporary_closed = false;
  for (const base::Uuid& id : ids) {
    if (delegate_ && delegate_->CloseTemporaryPageForDeletion(id)) {
      any_temporary_closed = true;
      continue;
    }
    persistent_candidates.push_back(id);
  }
  const std::vector<base::Uuid> roots =
      FilterTopmostSelectedNodes(model(), persistent_candidates);
  if (!roots.empty()) {
    const auto result = controller_->DeleteNodes(roots, base::Time::Now());
    if (result != tab_tree::TabTreeStore::Result::kOk) {
      if (delegate_) {
        delegate_->OnMutationFailed(result);
      }
      if (any_temporary_closed) {
        PruneMultiSelectionToVisibleRows();
      }
      return true;
    }
  }
  ClearMultiSelection();
  return true;
}

std::optional<base::Uuid> SidebarTreeView::ResolveContextMenuNode(
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (source_type == ui::mojom::MenuSourceType::kKeyboard) {
    const std::vector<base::Uuid> selected = multi_selection();
    return selected.empty() ? model().selected_node_id()
                            : std::optional<base::Uuid>(selected.front());
  }
  gfx::Point local_point = screen_point;
  views::View::ConvertPointFromScreen(this, &local_point);
  const std::optional<base::Uuid> node_id = NodeAtPoint(local_point);
  if (node_id.has_value() &&
      !(has_multi_selection() && IsMultiSelected(*node_id))) {
    std::ignore = controller_->SelectNode(*node_id);
  }
  return node_id;
}

std::vector<base::Uuid> FilterTopmostSelectedNodes(
    const SidebarTreeViewModel& model,
    const std::vector<base::Uuid>& node_ids) {
  std::unordered_set<base::Uuid, base::UuidHash> selected;
  for (const base::Uuid& id : node_ids) {
    if (id.is_valid() && model.GetNode(id)) {
      selected.insert(id);
    }
  }
  std::vector<base::Uuid> roots;
  std::unordered_set<base::Uuid, base::UuidHash> emitted;
  for (const base::Uuid& id : node_ids) {
    if (!selected.contains(id) || emitted.contains(id)) {
      continue;
    }
    bool has_selected_ancestor = false;
    std::unordered_set<base::Uuid, base::UuidHash> visited;
    const tab_tree::TreeNode* cursor = model.GetNode(id);
    while (cursor && cursor->parent_id.has_value() &&
           visited.insert(*cursor->parent_id).second) {
      if (selected.contains(*cursor->parent_id)) {
        has_selected_ancestor = true;
        break;
      }
      cursor = model.GetNode(*cursor->parent_id);
    }
    if (!has_selected_ancestor) {
      emitted.insert(id);
      roots.push_back(id);
    }
  }
  return roots;
}

}  // namespace ahoi::sidebar
