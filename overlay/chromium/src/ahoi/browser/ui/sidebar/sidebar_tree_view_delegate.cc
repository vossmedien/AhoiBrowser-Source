// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"

namespace ahoi::sidebar {

std::vector<base::Uuid> SidebarTreeViewDelegate::GetMultiSelectionRowOrder()
    const {
  return {};
}

std::optional<base::Uuid> SidebarTreeViewDelegate::GetMultiSelectionActiveNode()
    const {
  return std::nullopt;
}

bool SidebarTreeViewDelegate::DeleteMultiSelectedNodes(
    std::vector<base::Uuid>,
    uint64_t) {
  return false;
}

bool SidebarTreeViewDelegate::IsRemoteTabSelected(const base::Uuid&) const {
  return false;
}

bool SidebarTreeViewDelegate::IsSavedPageBookmarked(
    const tab_tree::TreeNode&) const {
  return false;
}

}  // namespace ahoi::sidebar
