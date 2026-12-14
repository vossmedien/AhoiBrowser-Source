// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_import.h"
#include "base/strings/stringprintf.h"

namespace ahoi::sidebar {

SidebarImportedNode::SidebarImportedNode() = default;
SidebarImportedNode::SidebarImportedNode(std::u16string title, GURL url)
    : title(std::move(title)), url(std::move(url)) {}
SidebarImportedNode::SidebarImportedNode(const SidebarImportedNode&) = default;
SidebarImportedNode& SidebarImportedNode::operator=(
    const SidebarImportedNode&) = default;
SidebarImportedNode::SidebarImportedNode(SidebarImportedNode&&) = default;
SidebarImportedNode& SidebarImportedNode::operator=(SidebarImportedNode&&) =
    default;
SidebarImportedNode::~SidebarImportedNode() = default;

namespace {

// Deeper imports are refused as a whole; the drop reader already trims
// bookmark folders well below this.
constexpr size_t kMaxImportDepth = 16;

bool IsValidImport(const SidebarImportedNode& node, size_t depth) {
  if (node.title.empty() || depth > kMaxImportDepth) {
    return false;
  }
  if (!node.is_folder()) {
    return node.url.is_valid() && node.children.empty();
  }
  for (const SidebarImportedNode& child : node.children) {
    if (!IsValidImport(child, depth + 1)) {
      return false;
    }
  }
  return true;
}

tab_tree::TreeNode NewImportedNode(const SidebarImportedNode& source,
                                   const base::Uuid& workspace_id,
                                   std::optional<base::Uuid> parent_id,
                                   std::string sort_key,
                                   base::Time modified_at) {
  tab_tree::TreeNode node;
  node.id = base::Uuid::GenerateRandomV4();
  node.workspace_id = workspace_id;
  node.parent_id = std::move(parent_id);
  node.type = source.is_folder() ? tab_tree::TreeNodeType::kFolder
                                 : tab_tree::TreeNodeType::kSavedPage;
  node.title = source.title;
  if (!source.is_folder()) {
    node.url = source.url;
  }
  node.sort_key = std::move(sort_key);
  node.created_at = modified_at;
  node.modified_at = modified_at;
  return node;
}

}  // namespace

tab_tree::TabTreeStore::Result SidebarTreeController::CreateImportedNodeAtDrop(
    const DropTarget& target,
    const SidebarImportedNode& root,
    base::Time modified_at,
    base::Uuid* created_root_id) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (view_model_.is_search_projection_active() || modified_at.is_null() ||
      !created_root_id || !IsValidImport(root, /*depth=*/0)) {
    return tab_tree::TabTreeStore::Result::kInvalidArgument;
  }
  tab_tree::TreeNode root_node = NewImportedNode(
      root, target.workspace_id, std::nullopt, "pending", modified_at);
  // The root takes the same slot a single dropped page would take there.
  DropPlan plan;
  const DropValidationResult validation =
      ResolveDropDestination(root_node, target, DropOperation::kCopy, &plan);
  switch (validation) {
    case DropValidationResult::kAllowed:
      break;
    case DropValidationResult::kTargetNotFound:
    case DropValidationResult::kSourceNotFound:
      return tab_tree::TabTreeStore::Result::kNotFound;
    case DropValidationResult::kStoreError:
      return tab_tree::TabTreeStore::Result::kDatabaseError;
    default:
      return tab_tree::TabTreeStore::Result::kInvalidArgument;
  }
  root_node.workspace_id = plan.workspace_id;
  root_node.parent_id = plan.parent_id;
  root_node.sort_key = std::move(plan.sort_key);

  // Every node below the root is new, so its siblings need no keys between
  // existing rows: fixed-width ascending keys keep their order and stay short.
  std::vector<tab_tree::TreeNode> nodes = {root_node};
  std::vector<std::pair<const SidebarImportedNode*, base::Uuid>> pending = {
      {&root, root_node.id}};
  while (!pending.empty()) {
    const auto [source, parent_id] = pending.back();
    pending.pop_back();
    for (size_t index = 0; index < source->children.size(); ++index) {
      const SidebarImportedNode& child = source->children[index];
      tab_tree::TreeNode child_node =
          NewImportedNode(child, plan.workspace_id, parent_id,
                          base::StringPrintf("@%06zu", index), modified_at);
      if (child.is_folder()) {
        pending.emplace_back(&child, child_node.id);
      }
      nodes.push_back(std::move(child_node));
    }
  }

  // One durable undo operation for the whole subtree: ⌘Z removes it at once.
  const tab_tree::TabTreeStore::Result result =
      store_->CreateNodesAtomically(nodes);
  if (result == tab_tree::TabTreeStore::Result::kOk) {
    *created_root_id = root_node.id;
  }
  return result;
}

}  // namespace ahoi::sidebar
