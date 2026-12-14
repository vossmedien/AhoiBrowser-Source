// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_profile_mapping.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "ahoi/browser/importer/arc/arc_import_source_model.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"

namespace ahoi::importer::arc {

namespace {

// Moves the nodes of `workspace_ids` (in this order) into `separated`. The
// first source becomes the founding Workspace; with more than one source each
// further one becomes a linked Workspace of the same Profile (#67).
void BuildSeparatedTree(const ArcImportPlan& plan,
                        const std::vector<base::Uuid>& workspace_ids,
                        ArcSeparatedWorkspacePlan* separated) {
  const bool linked = workspace_ids.size() > 1;
  for (size_t index = 0; index < workspace_ids.size(); ++index) {
    const base::Uuid& source_id = workspace_ids[index];
    const auto source_it = std::ranges::find(plan.tree.workspaces, source_id,
                                             &tab_tree::Workspace::id);
    base::Uuid target_id = separated->workspace_id;
    if (index == 0) {
      // The founding Workspace is named after its space once it shares the
      // Profile with others; the Profile keeps the "Arc – <profile>" name.
      if (linked && source_it != plan.tree.workspaces.end()) {
        separated->tree.workspaces.front().name = source_it->name;
      }
    } else {
      target_id = MakeDeterministicArcId(
          kArcLinkedWorkspaceIdDomain,
          separated->arc_profile + "/" + source_id.AsLowercaseString());
      separated->tree.workspaces.push_back(tab_tree::Workspace{
          .id = target_id,
          .name = source_it != plan.tree.workspaces.end()
                      ? source_it->name
                      : std::u16string(u"Imported Workspace"),
          .icon = source_it != plan.tree.workspaces.end() ? source_it->icon
                                                          : std::u16string(),
          .sort_key = internal::SortKey(index),
          .created_at = base::Time::UnixEpoch(),
          .modified_at = base::Time::UnixEpoch(),
      });
    }
    for (const tab_tree::TreeNode& node : plan.tree.nodes) {
      if (node.workspace_id != source_id) {
        continue;
      }
      // No native split exists in the new Profile; split members stay
      // ordinary sibling pages at the split's position.
      tab_tree::TreeNode moved = node;
      moved.workspace_id = target_id;
      if (moved.type == tab_tree::TreeNodeType::kSavedPage) {
        ++separated->page_count;
      } else {
        ++separated->folder_count;
      }
      separated->tree.nodes.push_back(std::move(moved));
    }
  }
}

}  // namespace

base::Uuid ArcSeparatedWorkspaceId(std::string_view arc_profile) {
  return MakeDeterministicArcId(kArcSeparatedWorkspaceIdDomain, arc_profile);
}

std::u16string ArcSeparatedWorkspaceName(
    const ArcImportProfileSpaces& profile) {
  if (profile.space_titles.size() == 1 &&
      !profile.space_titles.front().empty()) {
    return base::UTF8ToUTF16(profile.space_titles.front());
  }
  return u"Arc – " + base::UTF8ToUTF16(profile.directory_name);
}

bool IsValidArcSeparatedProfiles(const ArcImportPlan& plan,
                                 const std::vector<std::string>& separated) {
  std::set<std::string> seen;
  for (const std::string& name : separated) {
    const bool known = std::ranges::any_of(
        plan.arc_profiles, [&name](const ArcImportProfileSpaces& profile) {
          return profile.directory_name == name &&
                 !profile.space_titles.empty();
        });
    if (!known || !seen.insert(name).second ||
        !ArcSeparatedWorkspaceId(name).is_valid()) {
      return false;
    }
  }
  return true;
}

ArcProfileMapping MapArcImportPlanByProfile(
    const ArcImportPlan& plan,
    const std::vector<std::string>& separated) {
  ArcProfileMapping mapping;
  mapping.main_plan = plan;
  if (separated.empty()) {
    return mapping;
  }
  const std::set<std::string> separated_names(separated.begin(),
                                              separated.end());
  // Source Workspace IDs per separated profile, in plan order.
  std::map<std::string, std::vector<base::Uuid>> moved_workspaces;
  std::set<base::Uuid> moved_ids;
  for (const tab_tree::Workspace& workspace : plan.tree.workspaces) {
    const auto owner = plan.workspace_arc_profiles.find(workspace.id);
    const std::string arc_profile = owner != plan.workspace_arc_profiles.end()
                                        ? owner->second
                                        : std::string(kArcDefaultProfileName);
    if (separated_names.contains(arc_profile)) {
      moved_workspaces[arc_profile].push_back(workspace.id);
      moved_ids.insert(workspace.id);
    }
  }

  for (const ArcImportProfileSpaces& profile : plan.arc_profiles) {
    if (!separated_names.contains(profile.directory_name)) {
      continue;
    }
    ArcSeparatedWorkspacePlan entry{
        .arc_profile = profile.directory_name,
        .workspace_id = ArcSeparatedWorkspaceId(profile.directory_name),
        .name = ArcSeparatedWorkspaceName(profile),
        .space_count = profile.space_titles.size(),
    };
    entry.tree.workspaces.push_back(tab_tree::Workspace{
        .id = entry.workspace_id,
        .name = entry.name,
        .sort_key = "0",
        .created_at = base::Time::UnixEpoch(),
        .modified_at = base::Time::UnixEpoch(),
    });
    BuildSeparatedTree(plan, moved_workspaces[profile.directory_name],
                       &entry);
    mapping.separated.push_back(std::move(entry));
  }

  // The main plan keeps everything else unchanged, including its IDs.
  ArcImportPlan& main = mapping.main_plan;
  std::set<base::Uuid> moved_nodes;
  for (const tab_tree::TreeNode& node : plan.tree.nodes) {
    if (moved_ids.contains(node.workspace_id)) {
      moved_nodes.insert(node.id);
    }
  }
  std::erase_if(main.tree.workspaces,
                [&moved_ids](const tab_tree::Workspace& workspace) {
                  return moved_ids.contains(workspace.id);
                });
  std::erase_if(main.tree.nodes,
                [&moved_nodes](const tab_tree::TreeNode& node) {
                  return moved_nodes.contains(node.id);
                });
  std::erase_if(main.splits, [&moved_nodes](const ArcSplitDescriptor& split) {
    return split.member_node_ids.empty() ||
           moved_nodes.contains(split.member_node_ids.front());
  });
  std::erase_if(main.degraded_split_folder_node_ids,
                [&moved_nodes](const base::Uuid& id) {
                  return moved_nodes.contains(id);
                });
  std::erase_if(main.global_top_app_page_node_ids,
                [&moved_nodes](const base::Uuid& id) {
                  return moved_nodes.contains(id);
                });
  for (const base::Uuid& id : moved_ids) {
    main.workspace_arc_profiles.erase(id);
  }
  return mapping;
}

std::optional<tab_tree::PortableWorkspaceSelection>
SelectArcSeparatedPortableTree(const ArcSeparatedWorkspacePlan& plan) {
  if (!plan.workspace_id.is_valid() || plan.tree.workspaces.empty() ||
      plan.tree.workspaces.front().id != plan.workspace_id) {
    return std::nullopt;
  }
  std::vector<base::Uuid> ids;
  for (const tab_tree::Workspace& workspace : plan.tree.workspaces) {
    ids.push_back(workspace.id);
  }
  return tab_tree::SelectPortableWorkspaceStructure(
      plan.tree, ids, /*include_temporary_pages=*/false);
}

}  // namespace ahoi::importer::arc
