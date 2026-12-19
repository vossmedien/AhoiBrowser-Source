// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace ahoi::sidebar {

void SidebarTreeView::BeginRenameSelectedNode() {
  if (model().is_search_projection_active() ||
      !model().selected_node_id().has_value()) {
    return;
  }
  const base::Uuid node_id = *model().selected_node_id();
  const std::optional<size_t> row_index = model().GetRowForNode(node_id);
  if (!row_index.has_value()) {
    return;
  }
  if (editing_node_id_.has_value() && editing_node_id_ != node_id) {
    CancelRename();
  }
  editing_node_id_ = node_id;
  EnsureRowVisible(*row_index);
  SynchronizeRows(GetVisibleBounds());
  if (SidebarTreeRowView* row = GetMaterializedRowForTesting(node_id)) {
    row->StartEditing();
  }
}

void SidebarTreeView::CancelRename() {
  if (!editing_node_id_.has_value()) {
    return;
  }
  CancelRename(*editing_node_id_);
}

void SidebarTreeView::CommitRename(const base::Uuid& node_id,
                                   std::u16string title) {
  if (!editing_node_id_.has_value() || *editing_node_id_ != node_id) {
    return;
  }
  if (model().is_search_projection_active()) {
    DismissRename();
    return;
  }
  if (title.empty()) {
    if (delegate_) {
      delegate_->OnMutationFailed(
          tab_tree::TabTreeStore::Result::kInvalidArgument);
    }
    return;
  }
  if (SidebarTreeRowView* row = GetMaterializedRowForTesting(node_id)) {
    row->StopEditing(/*restore_model_title=*/false);
  }
  editing_node_id_.reset();
  RequestFocus();
  const auto result =
      controller_->RenameNode(node_id, std::move(title), base::Time::Now());
  if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
    delegate_->OnMutationFailed(result);
  }
}

void SidebarTreeView::CancelRename(const base::Uuid& node_id) {
  if (!editing_node_id_.has_value() || *editing_node_id_ != node_id) {
    return;
  }
  DismissRename();
  RequestFocus();
}

void SidebarTreeView::DismissRename() {
  // Clear the identity before hiding the field, which may change focus.
  if (auto id = std::exchange(editing_node_id_, std::nullopt)) {
    if (SidebarTreeRowView* row = GetMaterializedRowForTesting(*id)) {
      row->StopEditing(/*restore_model_title=*/true);
    }
  }
}

}  // namespace ahoi::sidebar
