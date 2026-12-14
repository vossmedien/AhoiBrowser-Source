// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_transaction.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_split_receipt.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace ahoi::importer::arc {

namespace {

std::u16string UniqueWorkspaceName(
    std::u16string base_name,
    const std::set<std::u16string>& existing_names) {
  if (!existing_names.contains(base_name)) {
    return base_name;
  }
  const std::u16string stem = base_name + u" (Arc)";
  if (!existing_names.contains(stem)) {
    return stem;
  }
  for (size_t suffix = 2; suffix <= kMaxWorkspaceCount + 1; ++suffix) {
    const std::u16string candidate =
        stem + u" " + base::NumberToString16(suffix);
    if (!existing_names.contains(candidate)) {
      return candidate;
    }
  }
  return std::u16string();
}

bool NodesEquivalentForIdempotence(const tab_tree::TreeNode& first,
                                   const tab_tree::TreeNode& second) {
  return first.id == second.id && first.workspace_id == second.workspace_id &&
         first.parent_id == second.parent_id && first.type == second.type &&
         first.title == second.title && first.icon == second.icon &&
         first.accent_argb == second.accent_argb && first.url == second.url &&
         first.sort_key == second.sort_key &&
         first.tombstone == second.tombstone;
}

bool WorkspacesEquivalentExceptName(const tab_tree::Workspace& first,
                                    const tab_tree::Workspace& second) {
  return first.id == second.id && first.icon == second.icon &&
         first.sort_key == second.sort_key &&
         first.accent_argb == second.accent_argb &&
         first.tombstone == second.tombstone;
}

bool WorkspacesEquivalentForIdempotence(const tab_tree::Workspace& first,
                                        const tab_tree::Workspace& second) {
  return first.name == second.name &&
         WorkspacesEquivalentExceptName(first, second);
}

std::string MergeRootSortPrefix(const base::Uuid& source_workspace_id) {
  return "arc@" + source_workspace_id.AsLowercaseString() + "@";
}

bool ValidateSnapshot(
    const tab_tree::TabTreeSnapshot& snapshot,
    tab_tree::TabTreeSnapshot* canonical_snapshot = nullptr) {
  tab_tree::TabTreeStore validator;
  return validator.InitializeInMemory() &&
         validator.ReplaceWithSnapshot(snapshot) ==
             tab_tree::TabTreeStore::Result::kOk &&
         (!canonical_snapshot ||
          validator.ExportSnapshot(canonical_snapshot) ==
              tab_tree::TabTreeStore::Result::kOk);
}

std::set<std::u16string> ActiveWorkspaceNames(
    const std::vector<tab_tree::Workspace>& workspaces,
    const std::optional<base::Uuid>& except = std::nullopt) {
  std::set<std::u16string> names;
  for (const tab_tree::Workspace& workspace : workspaces) {
    if (!workspace.tombstone && workspace.id != except) {
      names.insert(workspace.name);
    }
  }
  return names;
}

// A confirmed replacement must win ordinary last-writer-wins propagation, so
// it is strictly newer than the local row it overwrites.
base::Time ReplacementModifiedAt(base::Time local, base::Time source) {
  return std::max(local + base::Microseconds(1), source);
}

// Placement after the row merge (#132). Kept local rows may have been moved,
// deleted or (for a workspace) removed. New Arc rows follow their parent's
// workspace; a new row whose parent or workspace is gone or deleted stays out
// (`dropped`), and a replaced row in that position keeps its local values.
// Local rows below a replaced folder follow it. Both outcomes count as
// preserved. Each round only drops, reverts or moves rows towards a fixed
// point, so the round bound is a safety net; false means no fixed point.
bool PlaceMergedNodes(
    const std::set<base::Uuid>& added_node_ids,
    tab_tree::TabTreeSnapshot* merged,
    const std::map<base::Uuid, size_t>& node_index,
    const std::map<base::Uuid, size_t>& workspace_index,
    std::map<base::Uuid, tab_tree::TreeNode>* replaced_originals,
    std::set<base::Uuid>* preserved_node_ids,
    std::set<base::Uuid>* dropped_node_ids) {
  const auto live_workspace = [&](const base::Uuid& id) {
    const auto it = workspace_index.find(id);
    return it != workspace_index.end() &&
           !merged->workspaces[it->second].tombstone;
  };
  bool settled = false;
  for (size_t round = 0; !settled; ++round) {
    if (round > merged->nodes.size() + 1) {
      return false;
    }
    settled = true;
    for (tab_tree::TreeNode& node : merged->nodes) {
      if (dropped_node_ids->contains(node.id)) {
        continue;
      }
      const bool added = added_node_ids.contains(node.id);
      const bool replaced = replaced_originals->contains(node.id);
      const tab_tree::TreeNode* parent = nullptr;
      if (node.parent_id) {
        const auto parent_it = node_index.find(*node.parent_id);
        if (parent_it != node_index.end() &&
            !dropped_node_ids->contains(*node.parent_id)) {
          parent = &merged->nodes[parent_it->second];
        }
      }
      if (added || replaced) {
        const bool placeable =
            node.parent_id
                ? parent && parent->type == tab_tree::TreeNodeType::kFolder &&
                      (!parent->tombstone || node.tombstone) &&
                      live_workspace(parent->workspace_id)
                : live_workspace(node.workspace_id);
        if (!placeable) {
          if (added) {
            dropped_node_ids->insert(node.id);
          } else {
            auto original = replaced_originals->extract(node.id);
            node = std::move(original.mapped());
          }
          preserved_node_ids->insert(node.id);
          settled = false;
          continue;
        }
      }
      if (parent && node.workspace_id != parent->workspace_id) {
        node.workspace_id = parent->workspace_id;
        settled = false;
      }
    }
  }
  return true;
}

}  // namespace

ArcImportMergeResult MergeArcImportPlan(
    const tab_tree::TabTreeSnapshot& current,
    const ArcImportPlan& import_plan,
    ArcConflictResolution conflict_resolution) {
  ArcImportMergeResult result;
  if (import_plan.schema_version != kArcImportPlanSchemaVersion ||
      !ValidateSnapshot(current) || !ValidateSnapshot(import_plan.tree) ||
      !IsValidArcSplitStructure(import_plan)) {
    result.status = ArcImportStatus::kTransactionFailed;
    return result;
  }
  const bool replace = conflict_resolution == ArcConflictResolution::kReplace;

  tab_tree::TabTreeSnapshot merged = current;
  ArcImportPlan applied = import_plan;
  applied.tree = {};
  applied.splits.clear();
  applied.degraded_split_folder_node_ids.clear();
  applied.global_top_app_page_node_ids.clear();
  // Parser statistics describe the source plan. Commit/preview result
  // statistics must instead describe exactly what this merge would add.
  applied.stats.imported_workspace_count = 0;
  applied.stats.imported_folder_count = 0;
  applied.stats.imported_page_count = 0;
  applied.stats.imported_split_count = 0;
  applied.stats.degraded_split_count = 0;
  applied.stats.imported_global_top_app_count = 0;
  applied.stats.deduplicated_workspace_count = 0;
  applied.stats.deduplicated_item_count = 0;
  applied.stats.deduplicated_split_count = 0;
  applied.stats.preserved_item_count = 0;
  applied.stats.replaced_item_count = 0;

  std::map<base::Uuid, size_t> workspace_index;
  std::map<base::Uuid, size_t> node_index;
  for (size_t index = 0; index < merged.workspaces.size(); ++index) {
    workspace_index.emplace(merged.workspaces[index].id, index);
  }
  for (size_t index = 0; index < merged.nodes.size(); ++index) {
    node_index.emplace(merged.nodes[index].id, index);
  }
  std::set<std::u16string> workspace_names =
      ActiveWorkspaceNames(merged.workspaces);

  // An earlier import with the merge policy put a space's rows into an
  // existing workspace and marked its root rows with the space's sort prefix.
  // Later imports continue there instead of creating a duplicate workspace.
  // Only that mark counts: a row Arc moved into a new space keeps the prefix
  // of its old space. When the user spread those rows, most of them win.
  std::map<base::Uuid, std::map<base::Uuid, size_t>> earlier_import_votes;
  std::set<base::Uuid> occupied_source_workspaces;
  for (const tab_tree::TreeNode& node : import_plan.tree.nodes) {
    occupied_source_workspaces.insert(node.workspace_id);
    const auto existing_it = node_index.find(node.id);
    if (workspace_index.contains(node.workspace_id) ||
        existing_it == node_index.end()) {
      continue;
    }
    const tab_tree::TreeNode& existing = merged.nodes[existing_it->second];
    const auto target_it = workspace_index.find(existing.workspace_id);
    if (!existing.parent_id &&
        existing.sort_key.starts_with(MergeRootSortPrefix(node.workspace_id)) &&
        target_it != workspace_index.end() &&
        !merged.workspaces[target_it->second].tombstone) {
      ++earlier_import_votes[node.workspace_id][existing.workspace_id];
    }
  }
  std::map<base::Uuid, base::Uuid> earlier_import_targets;
  for (const auto& [source, votes] : earlier_import_votes) {
    earlier_import_targets.emplace(
        source, std::ranges::max_element(votes, {}, [](const auto& vote) {
                  return vote.second;
                })->first);
  }

  std::map<base::Uuid, base::Uuid> workspace_remap;
  std::set<base::Uuid> skipped_source_workspaces;
  std::set<base::Uuid> replaced_workspace_ids;
  std::set<base::Uuid> added_workspace_ids;
  std::set<base::Uuid> renamed_workspace_ids;
  for (tab_tree::Workspace workspace : import_plan.tree.workspaces) {
    const auto existing_it = workspace_index.find(workspace.id);
    if (existing_it != workspace_index.end()) {
      tab_tree::Workspace& existing = merged.workspaces[existing_it->second];
      workspace_remap.emplace(workspace.id, workspace.id);
      const std::u16string own_name = UniqueWorkspaceName(
          workspace.name, ActiveWorkspaceNames(merged.workspaces, workspace.id));
      // An identical row, or the collision rename of the first import, is
      // already imported.
      if (WorkspacesEquivalentForIdempotence(existing, workspace) ||
          (WorkspacesEquivalentExceptName(existing, workspace) &&
           !own_name.empty() && own_name == existing.name)) {
        ++applied.stats.deduplicated_workspace_count;
        continue;
      }
      if (!replace) {
        ++applied.stats.preserved_item_count;
        continue;
      }
      if (own_name.empty()) {
        result.status = ArcImportStatus::kConflict;
        return result;
      }
      // Arc owns the compared presentation; local-only settings stay.
      existing.name = own_name;
      existing.icon = workspace.icon;
      existing.sort_key = workspace.sort_key;
      if (existing.accent_argb != workspace.accent_argb) {
        existing.accent_argb = workspace.accent_argb;
        existing.theme = workspace.theme;
      }
      existing.tombstone = workspace.tombstone;
      if (!existing.tombstone) {
        existing.merged_into.reset();
      }
      existing.modified_at =
          ReplacementModifiedAt(existing.modified_at, workspace.modified_at);
      replaced_workspace_ids.insert(workspace.id);
      workspace_names = ActiveWorkspaceNames(merged.workspaces);
      continue;
    }

    const auto earlier_it = earlier_import_targets.find(workspace.id);
    if (earlier_it != earlier_import_targets.end()) {
      workspace_remap.emplace(workspace.id, earlier_it->second);
      ++result.merged_workspace_count;
      ++applied.stats.deduplicated_workspace_count;
      continue;
    }

    const auto name_it = std::find_if(
        current.workspaces.begin(), current.workspaces.end(),
        [&](const tab_tree::Workspace& candidate) {
          return !candidate.tombstone && candidate.name == workspace.name;
        });
    if (name_it != current.workspaces.end()) {
      if (conflict_resolution == ArcConflictResolution::kSkip) {
        skipped_source_workspaces.insert(workspace.id);
        ++result.skipped_workspace_count;
        continue;
      }
      if (conflict_resolution == ArcConflictResolution::kMerge) {
        workspace_remap.emplace(workspace.id, name_it->id);
        ++result.merged_workspace_count;
        ++applied.stats.deduplicated_workspace_count;
        continue;
      }
      workspace.name = UniqueWorkspaceName(workspace.name, workspace_names);
      if (workspace.name.empty()) {
        result.status = ArcImportStatus::kConflict;
        return result;
      }
      ++result.renamed_workspace_count;
      renamed_workspace_ids.insert(workspace.id);
    }
    added_workspace_ids.insert(workspace.id);
    workspace_names.insert(workspace.name);
    workspace_remap.emplace(workspace.id, workspace.id);
    workspace_index.emplace(workspace.id, merged.workspaces.size());
    merged.workspaces.push_back(workspace);
    applied.tree.workspaces.push_back(std::move(workspace));
    ++applied.stats.imported_workspace_count;
  }

  const std::set<base::Uuid> global_top_app_page_ids(
      import_plan.global_top_app_page_node_ids.begin(),
      import_plan.global_top_app_page_node_ids.end());
  const std::set<base::Uuid> degraded_split_folder_ids(
      import_plan.degraded_split_folder_node_ids.begin(),
      import_plan.degraded_split_folder_node_ids.end());
  std::map<base::Uuid, base::Uuid> source_node_workspaces;
  for (const tab_tree::TreeNode& node : import_plan.tree.nodes) {
    source_node_workspaces.emplace(node.id, node.workspace_id);
    if ((global_top_app_page_ids.contains(node.id) &&
         node.type != tab_tree::TreeNodeType::kSavedPage) ||
        (degraded_split_folder_ids.contains(node.id) &&
         node.type != tab_tree::TreeNodeType::kFolder)) {
      result.status = ArcImportStatus::kTransactionFailed;
      return result;
    }
  }
  if (global_top_app_page_ids.size() !=
          import_plan.global_top_app_page_node_ids.size() ||
      degraded_split_folder_ids.size() !=
          import_plan.degraded_split_folder_node_ids.size() ||
      !std::ranges::all_of(global_top_app_page_ids,
                           [&](const base::Uuid& id) {
                             return source_node_workspaces.contains(id);
                           }) ||
      !std::ranges::all_of(degraded_split_folder_ids,
                           [&](const base::Uuid& id) {
                             return source_node_workspaces.contains(id);
                           })) {
    result.status = ArcImportStatus::kTransactionFailed;
    return result;
  }

  // Arc versions (remapped) of every selected plan row, for split runtime.
  std::map<base::Uuid, tab_tree::TreeNode> runtime_candidate_nodes;
  std::set<base::Uuid> added_node_ids;
  std::set<base::Uuid> preserved_node_ids;
  // Local rows a confirmed replacement overwrote, by ID.
  std::map<base::Uuid, tab_tree::TreeNode> replaced_originals;
  for (tab_tree::TreeNode node : import_plan.tree.nodes) {
    if (skipped_source_workspaces.contains(node.workspace_id)) {
      continue;
    }
    const auto workspace_it = workspace_remap.find(node.workspace_id);
    if (workspace_it == workspace_remap.end()) {
      result.status = ArcImportStatus::kTransactionFailed;
      return result;
    }
    const base::Uuid source_workspace_id = node.workspace_id;
    node.workspace_id = workspace_it->second;
    if (node.workspace_id != source_workspace_id &&
        !node.parent_id.has_value()) {
      node.sort_key = MergeRootSortPrefix(source_workspace_id) + node.sort_key;
    }
    if (!runtime_candidate_nodes.emplace(node.id, node).second) {
      result.status = ArcImportStatus::kTransactionFailed;
      return result;
    }

    const auto existing_it = node_index.find(node.id);
    if (existing_it != node_index.end()) {
      tab_tree::TreeNode& existing = merged.nodes[existing_it->second];
      if (NodesEquivalentForIdempotence(existing, node)) {
        ++applied.stats.deduplicated_item_count;
        continue;
      }
      // E6: without a confirmed replace the local row wins. A row that is no
      // longer of the same kind is never converted.
      if (!replace || existing.type != node.type) {
        preserved_node_ids.insert(node.id);
        continue;
      }
      replaced_originals.emplace(node.id, existing);
      // Arc owns exactly the compared fields; local-only page state such as
      // a saved Home or the temporary flag stays. The URL classification
      // follows a replaced URL.
      if (existing.url != node.url) {
        existing.url = node.url;
        existing.target_kind = node.target_kind;
        existing.local_scheme = node.local_scheme;
      }
      existing.workspace_id = node.workspace_id;
      existing.parent_id = node.parent_id;
      existing.title = node.title;
      existing.icon = node.icon;
      existing.accent_argb = node.accent_argb;
      existing.sort_key = node.sort_key;
      existing.tombstone = node.tombstone;
      existing.modified_at =
          ReplacementModifiedAt(existing.modified_at, node.modified_at);
      continue;
    }
    node_index.emplace(node.id, merged.nodes.size());
    added_node_ids.insert(node.id);
    merged.nodes.push_back(std::move(node));
  }

  std::set<base::Uuid> dropped_node_ids;
  if (!PlaceMergedNodes(added_node_ids, &merged, node_index, workspace_index,
                        &replaced_originals, &preserved_node_ids,
                        &dropped_node_ids)) {
    result.status = ArcImportStatus::kTransactionFailed;
    return result;
  }
  std::erase_if(merged.nodes, [&](const tab_tree::TreeNode& node) {
    return dropped_node_ids.contains(node.id);
  });
  // A new workspace whose rows all went elsewhere (below kept local folders)
  // or stayed out is not created empty.
  std::set<base::Uuid> occupied_workspaces;
  for (const tab_tree::TreeNode& node : merged.nodes) {
    occupied_workspaces.insert(node.workspace_id);
  }
  std::set<base::Uuid> emptied_workspaces;
  for (const base::Uuid& id : added_workspace_ids) {
    if (occupied_source_workspaces.contains(id) &&
        !occupied_workspaces.contains(id)) {
      emptied_workspaces.insert(id);
      --applied.stats.imported_workspace_count;
      if (renamed_workspace_ids.contains(id)) {
        --result.renamed_workspace_count;
      }
    }
  }
  const auto emptied = [&](const tab_tree::Workspace& workspace) {
    return emptied_workspaces.contains(workspace.id);
  };
  std::erase_if(merged.workspaces, emptied);
  std::erase_if(applied.tree.workspaces, emptied);
  // Placement may have dropped every new row or reverted every replacement.
  // `dropped_node_ids` is a subset of `added_node_ids`.
  result.changed = applied.stats.imported_workspace_count > 0 ||
                   !replaced_workspace_ids.empty() ||
                   added_node_ids.size() > dropped_node_ids.size() ||
                   !replaced_originals.empty();
  std::map<base::Uuid, const tab_tree::TreeNode*> final_nodes;
  for (const tab_tree::TreeNode& node : merged.nodes) {
    final_nodes.emplace(node.id, &node);
  }

  applied.stats.preserved_item_count += preserved_node_ids.size();
  applied.stats.replaced_item_count =
      replaced_workspace_ids.size() + replaced_originals.size();
  for (const tab_tree::TreeNode& source : import_plan.tree.nodes) {
    const bool added = added_node_ids.contains(source.id) &&
                       !dropped_node_ids.contains(source.id);
    if (!added && !replaced_originals.contains(source.id)) {
      continue;
    }
    const tab_tree::TreeNode& node = *final_nodes.at(source.id);
    if (added && node.type == tab_tree::TreeNodeType::kFolder) {
      ++applied.stats.imported_folder_count;
      if (degraded_split_folder_ids.contains(node.id)) {
        applied.degraded_split_folder_node_ids.push_back(node.id);
        ++applied.stats.degraded_split_count;
      }
    } else if (added) {
      ++applied.stats.imported_page_count;
      if (global_top_app_page_ids.contains(node.id)) {
        applied.global_top_app_page_node_ids.push_back(node.id);
        ++applied.stats.imported_global_top_app_count;
      }
    }
    applied.tree.nodes.push_back(node);
  }

  std::set<base::Uuid> runtime_node_ids;
  for (const tab_tree::TreeNode& node : applied.tree.nodes) {
    runtime_node_ids.insert(node.id);
  }
  for (const ArcSplitDescriptor& split : import_plan.splits) {
    // A split has no node of its own; its validated members share one
    // workspace.
    const auto source_workspace =
        source_node_workspaces.find(split.member_node_ids.front());
    if (source_workspace == source_node_workspaces.end()) {
      result.status = ArcImportStatus::kTransactionFailed;
      return result;
    }
    if (skipped_source_workspaces.contains(source_workspace->second)) {
      continue;
    }
    bool split_changed = false;
    bool member_kept_local = false;
    for (const base::Uuid& id : split.member_node_ids) {
      if (!runtime_candidate_nodes.contains(id)) {
        result.status = ArcImportStatus::kTransactionFailed;
        return result;
      }
      member_kept_local =
          member_kept_local || preserved_node_ids.contains(id);
      split_changed = split_changed || added_node_ids.contains(id) ||
                      replaced_originals.contains(id);
    }
    // A split is never rebuilt over rows that keep their local state.
    if (member_kept_local) {
      continue;
    }
    for (const base::Uuid& id : split.member_node_ids) {
      if (runtime_node_ids.insert(id).second) {
        applied.tree.nodes.push_back(runtime_candidate_nodes.at(id));
      }
    }
    applied.splits.push_back(split);
    if (split_changed) {
      ++applied.stats.imported_split_count;
    } else {
      ++applied.stats.deduplicated_split_count;
    }
  }

  std::set<base::Uuid> runtime_workspace_ids(replaced_workspace_ids);
  for (const tab_tree::TreeNode& node : applied.tree.nodes) {
    runtime_workspace_ids.insert(node.workspace_id);
  }
  std::set<base::Uuid> applied_workspace_ids;
  for (const tab_tree::Workspace& workspace : applied.tree.workspaces) {
    applied_workspace_ids.insert(workspace.id);
  }
  for (const tab_tree::Workspace& workspace : merged.workspaces) {
    if (runtime_workspace_ids.contains(workspace.id) &&
        applied_workspace_ids.insert(workspace.id).second) {
      applied.tree.workspaces.push_back(workspace);
    }
  }

  if (!result.changed) {
    result.status = ArcImportStatus::kNoChanges;
    result.merged_tree = current;
    result.applied_plan = std::move(applied);
    return result;
  }
  tab_tree::TabTreeSnapshot canonical_merged;
  if (!ValidateSnapshot(merged, &canonical_merged)) {
    result.status = ArcImportStatus::kTransactionFailed;
    return result;
  }
  result.status = ArcImportStatus::kOk;
  // The service compares this snapshot exactly with the real store readback.
  // Appending source rows preserves their fields, but not ExportSnapshot's
  // canonical workspace/node/undo ordering. Reuse the validation store's
  // export so a successful persistence write cannot look like a foreign edit.
  // The runtime plan keeps its independent source/member ordering unchanged.
  result.merged_tree = std::move(canonical_merged);
  result.applied_plan = std::move(applied);
  return result;
}

}  // namespace ahoi::importer::arc
