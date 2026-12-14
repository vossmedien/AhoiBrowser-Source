// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_sidebar_mirror.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "ahoi/browser/sync/sync_record_limits.h"
#include "ahoi/browser/tab_tree/shared_tab_target_policy.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/strings/utf_string_conversions.h"

namespace ahoi::importer::arc {

namespace {

bool ValidateSnapshot(const tab_tree::TabTreeSnapshot& snapshot) {
  tab_tree::TabTreeStore validator;
  return validator.InitializeInMemory() &&
         validator.ReplaceWithSnapshot(snapshot) ==
             tab_tree::TabTreeStore::Result::kOk;
}

bool SamePresentation(const tab_tree::Workspace& first,
                      const tab_tree::Workspace& second) {
  return first.name == second.name && first.icon == second.icon &&
         first.sort_key == second.sort_key &&
         first.accent_argb == second.accent_argb &&
         first.tombstone == second.tombstone &&
         first.merged_into == second.merged_into;
}

bool SameMirroredNode(const tab_tree::TreeNode& first,
                      const tab_tree::TreeNode& second) {
  return first == second;
}

bool HasOpenPage(const tab_tree::TabTreeSnapshot& snapshot,
                 const base::Uuid& workspace_id,
                 const std::set<base::Uuid>& ignored_nodes) {
  return std::ranges::any_of(snapshot.nodes, [&](const auto& node) {
    return node.workspace_id == workspace_id && !node.tombstone &&
           node.is_temporary && !ignored_nodes.contains(node.id);
  });
}

// Sync stores a Workspace name cut to what every reader accepts and applies the
// cut name here. Comparing it with Arc's longer name would rewrite the Workspace
// on every pass, and each rewrite is another upload.
std::u16string SyncableWorkspaceName(const std::u16string& name) {
  return base::UTF8ToUTF16(sync::FitSyncText(
      base::UTF16ToUTF8(name), sync::kMaxSyncWorkspaceNameBytes));
}

// Whether the descriptors of `existing` only restate `url`, the way sync does
// for every page it applies. A local-only target or another home is a real
// difference, and Arc stays authoritative for those.
bool DescriptorsRestateUrl(const tab_tree::TreeNode& existing,
                           const GURL& url) {
  const std::optional<sync::SharedTabTarget> target =
      tab_tree::DescribeNativeSharedTabTarget(
          url, tab_tree::NativeSharedTabParticipation::kNormal);
  const std::optional<sync::SharedTabTarget> home =
      tab_tree::GetSharedHomeTarget(existing);
  return tab_tree::GetSharedPageTarget(existing) == target &&
         (!home || home == target);
}

tab_tree::TreeNode MirroredNode(const tab_tree::TreeNode& source,
                                const tab_tree::TreeNode* existing,
                                base::Time now,
                                bool* changed) {
  tab_tree::TreeNode candidate = source;
  candidate.created_at = existing ? existing->created_at : now;
  candidate.modified_at = existing ? existing->modified_at : now;
  // The Plan always carries Arc's web target. A page the user currently has
  // open stays temporary; its saved/temporary classification is local state,
  // exactly like the native tab binding.
  candidate.is_temporary =
      existing && existing->type == tab_tree::TreeNodeType::kSavedPage &&
      existing->is_temporary;
  candidate.target_kind.reset();
  candidate.local_scheme.reset();
  candidate.home_url = GURL();
  candidate.home_target_kind.reset();
  candidate.home_local_scheme.reset();
  if (candidate.type == tab_tree::TreeNodeType::kFolder) {
    candidate.url = GURL();
    candidate.icon = source.icon;
  } else if (existing && existing->type == candidate.type &&
             existing->url == candidate.url &&
             DescriptorsRestateUrl(*existing, candidate.url)) {
    // Clearing these would count as a change on each pass and send the whole
    // sidebar back through sync, which adds them again.
    candidate.target_kind = existing->target_kind;
    candidate.local_scheme = existing->local_scheme;
    candidate.home_url = existing->home_url;
    candidate.home_target_kind = existing->home_target_kind;
    candidate.home_local_scheme = existing->home_local_scheme;
  }
  *changed = !existing || !SameMirroredNode(candidate, *existing);
  if (*changed) {
    candidate.modified_at = now;
  }
  return candidate;
}

}  // namespace

ArcSidebarMirrorResult BuildArcSidebarMirrorSnapshot(
    const tab_tree::TabTreeSnapshot& current,
    const ArcImportPlan& plan,
    const std::vector<base::Uuid>& owned_workspace_ids,
    base::Time now) {
  ArcSidebarMirrorResult result;
  if (now.is_null() || plan.schema_version != kArcImportPlanSchemaVersion ||
      plan.tree.workspaces.empty() || !ValidateSnapshot(current) ||
      !ValidateSnapshot(plan.tree)) {
    return result;
  }

  std::set<base::Uuid> plan_workspace_ids;
  for (const tab_tree::Workspace& workspace : plan.tree.workspaces) {
    if (!plan_workspace_ids.insert(workspace.id).second) {
      return result;
    }
  }
  std::map<base::Uuid, std::vector<const tab_tree::TreeNode*>>
      plan_nodes_by_workspace;
  std::set<base::Uuid> plan_node_ids;
  for (const tab_tree::TreeNode& node : plan.tree.nodes) {
    if (!plan_workspace_ids.contains(node.workspace_id) ||
        !plan_node_ids.insert(node.id).second) {
      return result;
    }
    plan_nodes_by_workspace[node.workspace_id].push_back(&node);
  }

  tab_tree::TabTreeSnapshot snapshot = current;
  std::map<base::Uuid, size_t> workspace_indexes;
  for (size_t index = 0; index < snapshot.workspaces.size(); ++index) {
    workspace_indexes.emplace(snapshot.workspaces[index].id, index);
  }
  std::map<base::Uuid, size_t> node_indexes;
  for (size_t index = 0; index < snapshot.nodes.size(); ++index) {
    node_indexes.emplace(snapshot.nodes[index].id, index);
  }

  for (const tab_tree::Workspace& plan_workspace : plan.tree.workspaces) {
    const auto workspace_it = workspace_indexes.find(plan_workspace.id);
    if (workspace_it == workspace_indexes.end()) {
      tab_tree::Workspace workspace = plan_workspace;
      workspace.name = SyncableWorkspaceName(plan_workspace.name);
      workspace.created_at = now;
      workspace.modified_at = now;
      workspace.tombstone = false;
      workspace.merged_into.reset();
      workspace_indexes.emplace(workspace.id, snapshot.workspaces.size());
      snapshot.workspaces.push_back(std::move(workspace));
      ++result.added_workspaces;
      result.changed = true;
    } else {
      tab_tree::Workspace& existing =
          snapshot.workspaces[workspace_it->second];
      tab_tree::Workspace candidate = existing;
      candidate.name = SyncableWorkspaceName(plan_workspace.name);
      candidate.icon = plan_workspace.icon;
      candidate.sort_key = plan_workspace.sort_key;
      candidate.accent_argb = plan_workspace.accent_argb;
      candidate.tombstone = false;
      candidate.merged_into.reset();
      if (!SamePresentation(candidate, existing)) {
        existing = std::move(candidate);
        existing.modified_at = now;
        ++result.updated_workspaces;
        result.changed = true;
      }
    }

    const auto nodes_it = plan_nodes_by_workspace.find(plan_workspace.id);
    if (nodes_it == plan_nodes_by_workspace.end()) {
      continue;
    }
    for (const tab_tree::TreeNode* plan_node : nodes_it->second) {
      const auto node_it = node_indexes.find(plan_node->id);
      bool changed = false;
      tab_tree::TreeNode candidate =
          MirroredNode(*plan_node,
                       node_it == node_indexes.end()
                           ? nullptr
                           : &snapshot.nodes[node_it->second],
                       now, &changed);
      if (node_it == node_indexes.end()) {
        node_indexes.emplace(candidate.id, snapshot.nodes.size());
        snapshot.nodes.push_back(std::move(candidate));
        ++result.added_nodes;
        result.changed = true;
        continue;
      }
      if (changed) {
        snapshot.nodes[node_it->second] = std::move(candidate);
        ++result.updated_nodes;
        result.changed = true;
      }
    }
  }

  // Saved rows the user added inside a shared Workspace are not merged: Arc
  // is authoritative until the mirror is disabled. Open temporary pages stay.
  for (const tab_tree::TreeNode& original : current.nodes) {
    if (original.tombstone || original.is_temporary ||
        !plan_workspace_ids.contains(original.workspace_id) ||
        plan_node_ids.contains(original.id)) {
      continue;
    }
    const auto node_it = node_indexes.find(original.id);
    if (node_it == node_indexes.end()) {
      continue;
    }
    tab_tree::TreeNode& node = snapshot.nodes[node_it->second];
    if (!node.tombstone) {
      node.tombstone = true;
      node.modified_at = now;
      ++result.removed_nodes;
      result.changed = true;
    }
  }

  std::set<base::Uuid> owned(owned_workspace_ids.begin(),
                             owned_workspace_ids.end());
  std::vector<base::Uuid> next_owned(plan.tree.workspaces.size());
  for (size_t index = 0; index < plan.tree.workspaces.size(); ++index) {
    next_owned[index] = plan.tree.workspaces[index].id;
  }
  for (const base::Uuid& owned_id : owned) {
    if (!owned_id.is_valid() || plan_workspace_ids.contains(owned_id)) {
      continue;
    }
    const auto workspace_it = workspace_indexes.find(owned_id);
    if (workspace_it == workspace_indexes.end() ||
        snapshot.workspaces[workspace_it->second].tombstone) {
      continue;
    }
    // Removing a Workspace must never discard a page that is currently open.
    // Keep it managed and retry once its tabs are closed.
    if (HasOpenPage(current, owned_id, plan_node_ids)) {      next_owned.push_back(owned_id);
      ++result.deferred_workspaces;
      continue;
    }
    tab_tree::Workspace& workspace = snapshot.workspaces[workspace_it->second];
    workspace.tombstone = true;
    workspace.modified_at = now;
    workspace.merged_into.reset();
    for (const tab_tree::TreeNode& original : current.nodes) {
      if (original.workspace_id != owned_id ||
          plan_node_ids.contains(original.id)) {
        continue;
      }
      const auto node_it = node_indexes.find(original.id);
      if (node_it == node_indexes.end()) {
        continue;
      }
      tab_tree::TreeNode& node = snapshot.nodes[node_it->second];
      if (!node.tombstone) {
        node.tombstone = true;
        node.modified_at = now;
        ++result.removed_nodes;
      }
    }
    ++result.removed_workspaces;
    result.changed = true;
  }

  snapshot.undo_operations = current.undo_operations;
  if (!ValidateSnapshot(snapshot)) {
    return result;
  }
  result.snapshot = std::move(snapshot);
  result.owned_workspace_ids = std::move(next_owned);
  result.status = result.changed ? ArcImportStatus::kOk
                                 : ArcImportStatus::kNoChanges;
  return result;
}

}  // namespace ahoi::importer::arc
