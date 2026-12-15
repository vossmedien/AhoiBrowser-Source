// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/arc/arc_import_plan_builder.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"

namespace ahoi::importer::arc::internal {

namespace {

class ArcPlanBuilder {
 public:
  ArcPlanBuilder(const std::map<std::string, SourceSpace>& spaces,
                 const std::map<std::string, SourceItem>& items,
                 const std::vector<std::string>& ordered_space_ids,
                 const ArcImportPlanOptions& options)
      : spaces_(spaces),
        items_(items),
        ordered_space_ids_(ordered_space_ids),
        options_(options),
        workspace_domain_(options.folders_as_workspaces
                              ? kFolderLayoutWorkspaceIdDomain
                              : kWorkspaceIdDomain),
        item_domain_(options.folders_as_workspaces ? kFolderLayoutItemIdDomain
                                                   : kItemIdDomain) {}

  ArcPlanBuilder(const ArcPlanBuilder&) = delete;
  ArcPlanBuilder& operator=(const ArcPlanBuilder&) = delete;

  ArcImportStatus Run(ArcImportPlan* plan) {
    // The parser already recorded the source counts in `plan`'s stats.
    plan_ = std::move(*plan);
    plan_.options = *options_;
    if (!BuildPlan()) {
      return status_;
    }
    *plan = std::move(plan_);
    return ArcImportStatus::kOk;
  }

 private:
  bool Fail(ArcImportStatus status) {
    status_ = status;
    return false;
  }

  std::optional<ArcSplitDescriptor> BuildSplitDescriptor(
      const SourceItem& item,
      const base::Uuid& split_id) const {
    if (!item.split_metadata_valid || item.children.size() < 2 ||
        item.children.size() > kMaxSplitMembers ||
        !item.split_focus_item_id.has_value() ||
        std::find(item.children.begin(), item.children.end(),
                  *item.split_focus_item_id) == item.children.end()) {
      return std::nullopt;
    }

    std::set<std::string> child_ids(item.children.begin(), item.children.end());
    for (const auto& [factor_id, factor] : item.split_width_factors) {
      if (!child_ids.contains(factor_id) || !std::isfinite(factor) ||
          factor <= 0.0) {
        return std::nullopt;
      }
    }

    ArcSplitDescriptor descriptor{
        .split_id = split_id,
        .orientation = item.split_orientation,
        .focused_member_node_id =
            MakeDeterministicArcId(item_domain_, *item.split_focus_item_id),
    };
    std::vector<double> weights(item.children.size(), 0.0);
    double known_total = 0.0;
    size_t missing_count = 0;
    for (size_t index = 0; index < item.children.size(); ++index) {
      const auto child_it = items_->find(item.children[index]);
      if (child_it == items_->end() ||
          child_it->second.kind != SourceItemKind::kTab ||
          !child_it->second.children.empty() ||
          !IsSafeImportUrl(child_it->second.url)) {
        return std::nullopt;
      }
      descriptor.member_node_ids.push_back(
          MakeDeterministicArcId(item_domain_, child_it->second.id));
      const auto factor_it = item.split_width_factors.find(child_it->second.id);
      if (factor_it == item.split_width_factors.end()) {
        ++missing_count;
      } else {
        weights[index] = factor_it->second;
        known_total += factor_it->second;
      }
    }
    if (missing_count > 0) {
      const double inferred =
          known_total > 0.0 && known_total < 1.0
              ? (1.0 - known_total) / static_cast<double>(missing_count)
              : (known_total > 0.0
                     ? known_total / static_cast<double>(item.children.size() -
                                                         missing_count)
                     : 1.0);
      for (double& weight : weights) {
        if (weight == 0.0) {
          weight = inferred;
        }
      }
    }
    const double total = std::accumulate(weights.begin(), weights.end(), 0.0);
    if (!std::isfinite(total) || total <= 0.0) {
      return std::nullopt;
    }
    for (double weight : weights) {
      descriptor.normalized_ratios.push_back(weight / total);
    }
    return descriptor;
  }

  bool VisitItem(const std::string& item_id,
                 const std::string& expected_parent_id,
                 const base::Uuid& workspace_id,
                 std::optional<base::Uuid> destination_parent_id,
                 std::string sort_key,
                 size_t depth,
                 bool emit) {
    if (depth > kMaxTreeDepth) {
      return Fail(ArcImportStatus::kLimitExceeded);
    }
    const auto item_it = items_->find(item_id);
    if (item_it == items_->end() || !item_it->second.parent_id.has_value() ||
        *item_it->second.parent_id != expected_parent_id ||
        !claimed_item_ids_.insert(item_id).second) {
      return Fail(ArcImportStatus::kGraphViolation);
    }
    const SourceItem& item = item_it->second;
    if (item.kind == SourceItemKind::kContainer) {
      return Fail(ArcImportStatus::kGraphViolation);
    }

    if (!emit || item.kind == SourceItemKind::kUnsupported) {
      ++plan_.stats.skipped_unsupported_item_count;
      size_t ignored_position = 0;
      for (const std::string& child_id : item.children) {
        if (!VisitItem(child_id, item.id, workspace_id, destination_parent_id,
                       SortKey(ignored_position++), depth + 1,
                       /*emit=*/false)) {
          return false;
        }
      }
      return true;
    }

    if (item.kind == SourceItemKind::kTab) {
      if (!item.children.empty()) {
        return Fail(ArcImportStatus::kGraphViolation);
      }
      const GURL url(item.url);
      if (!IsSafeImportUrl(item.url)) {
        ++plan_.stats.skipped_unsafe_url_count;
        return true;
      }
      std::string title = item.title.empty() ? item.saved_title : item.title;
      if (title.empty()) {
        title = std::string(url.host());
        if (title.empty()) {
          title = "Imported Page";
        }
      }
      plan_.tree.nodes.push_back(tab_tree::TreeNode{
          .id = MakeDeterministicArcId(item_domain_, item.id),
          .workspace_id = workspace_id,
          .parent_id = destination_parent_id,
          .type = tab_tree::TreeNodeType::kSavedPage,
          .title = base::UTF8ToUTF16(title),
          .url = url,
          .sort_key = std::move(sort_key),
          .created_at = base::Time::UnixEpoch(),
          .modified_at = base::Time::UnixEpoch(),
      });
      ++plan_.stats.imported_page_count;
      return true;
    }

    const base::Uuid folder_id = MakeDeterministicArcId(item_domain_, item.id);
    const std::optional<ArcSplitDescriptor> split_descriptor =
        item.kind == SourceItemKind::kSplit
            ? BuildSplitDescriptor(item, folder_id)
            : std::nullopt;
    if (split_descriptor.has_value()) {
      // A split is never a folder: its members become adjacent siblings at
      // the split's own position under its Arc parent (folder or root), and
      // the runtime joins them into one native split.
      size_t member_position = 0;
      for (const std::string& child_id : item.children) {
        if (!VisitItem(child_id, item.id, workspace_id, destination_parent_id,
                       base::StrCat({sort_key, SortKey(member_position++)}),
                       depth + 1, /*emit=*/true)) {
          return false;
        }
      }
      plan_.splits.push_back(*split_descriptor);
      ++plan_.stats.imported_split_count;
      return true;
    }

    // Folders, and Arc splits whose metadata cannot become a native split.
    std::string title = item.title;
    if (title.empty()) {
      title = item.kind == SourceItemKind::kSplit ? "Split View"
                                                  : "Untitled Folder";
    }
    plan_.tree.nodes.push_back(tab_tree::TreeNode{
        .id = folder_id,
        .workspace_id = workspace_id,
        .parent_id = destination_parent_id,
        .type = tab_tree::TreeNodeType::kFolder,
        .title = base::UTF8ToUTF16(title),
        .icon = u"folder",
        .sort_key = std::move(sort_key),
        .created_at = base::Time::UnixEpoch(),
        .modified_at = base::Time::UnixEpoch(),
    });
    ++plan_.stats.imported_folder_count;

    size_t child_position = 0;
    for (const std::string& child_id : item.children) {
      if (!VisitItem(child_id, item.id, workspace_id, folder_id,
                     SortKey(child_position++), depth + 1, /*emit=*/true)) {
        return false;
      }
    }
    if (item.kind == SourceItemKind::kSplit) {
      plan_.degraded_split_folder_node_ids.push_back(folder_id);
      ++plan_.stats.degraded_split_count;
    }
    return true;
  }

  // Arc keeps one Favorites (top-apps) container per browser profile. Every
  // container is claimed up front, also an empty one.
  bool CollectTopApps() {
    for (const auto& [id, item] : *items_) {
      if (!item.is_top_apps_container) {
        continue;
      }
      if (item.parent_id.has_value() || !claimed_item_ids_.insert(id).second) {
        return Fail(ArcImportStatus::kGraphViolation);
      }
      top_apps_.push_back(&item);
    }
    return true;
  }

  // The Favorites of a profile land in the first workspace of that profile.
  // Favorites of a profile without any space land in the first workspace, so
  // nothing is dropped; a second folder there names its profile.
  std::vector<const SourceItem*> TopAppsForSpace(
      size_t space_index,
      const SourceSpace& space,
      const std::set<std::string>& space_profiles) {
    std::vector<const SourceItem*> result;
    const bool first_of_profile =
        served_top_app_profiles_.insert(space.arc_profile).second;
    for (const SourceItem* top_apps : top_apps_) {
      if ((first_of_profile && top_apps->top_apps_profile == space.arc_profile) ||
          (space_index == 0 &&
           !space_profiles.contains(top_apps->top_apps_profile))) {
        result.push_back(top_apps);
      }
    }
    return result;
  }

  bool BuildTopApps(const SourceItem& top_apps,
                    const base::Uuid& workspace_id,
                    bool name_profile,
                    size_t* top_level_position) {
    if (top_apps.children.empty()) {
      return true;
    }

    const base::Uuid folder_id =
        MakeDeterministicArcId(item_domain_, top_apps.id);
    plan_.tree.nodes.push_back(tab_tree::TreeNode{
        .id = folder_id,
        .workspace_id = workspace_id,
        .type = tab_tree::TreeNodeType::kFolder,
        .title = name_profile ? base::StrCat({u"Arc Favorites (",
                                              base::UTF8ToUTF16(
                                                  top_apps.top_apps_profile),
                                              u")"})
                              : u"Arc Favorites",
        .icon = u"star",
        .sort_key = SortKey((*top_level_position)++),
        .created_at = base::Time::UnixEpoch(),
        .modified_at = base::Time::UnixEpoch(),
    });
    ++plan_.stats.imported_folder_count;
    const size_t nodes_before = plan_.tree.nodes.size();
    const size_t pages_before = plan_.stats.imported_page_count;
    size_t child_position = 0;
    for (const std::string& child_id : top_apps.children) {
      if (!VisitItem(child_id, top_apps.id, workspace_id, folder_id,
                     SortKey(child_position++), /*depth=*/1,
                     /*emit=*/true)) {
        return false;
      }
    }
    plan_.stats.imported_global_top_app_count +=
        plan_.stats.imported_page_count - pages_before;
    for (size_t index = nodes_before; index < plan_.tree.nodes.size();
         ++index) {
      if (plan_.tree.nodes[index].type == tab_tree::TreeNodeType::kSavedPage) {
        plan_.global_top_app_page_node_ids.push_back(
            plan_.tree.nodes[index].id);
      }
    }
    return true;
  }

  bool AddWorkspace(const base::Uuid& id, const std::string& title) {
    if (!id.is_valid()) {
      return Fail(ArcImportStatus::kInvalidText);
    }
    if (plan_.tree.workspaces.size() >= kMaxWorkspaceCount) {
      return Fail(ArcImportStatus::kLimitExceeded);
    }
    plan_.tree.workspaces.push_back(tab_tree::Workspace{
        .id = id,
        .name = base::UTF8ToUTF16(title),
        .sort_key = SortKey(workspace_position_++),
        .created_at = base::Time::UnixEpoch(),
        .modified_at = base::Time::UnixEpoch(),
    });
    ++plan_.stats.imported_workspace_count;
    return true;
  }

  // Only a list directly inside a pinned root can become a workspace. Splits,
  // tabs and unsupported items never do.
  bool IsFolder(const std::string& item_id) const {
    const auto item_it = items_->find(item_id);
    return item_it != items_->end() &&
           item_it->second.kind == SourceItemKind::kFolder;
  }

  // Emits `folder_id` as a workspace named after the folder. Its children
  // become the workspace's top-level nodes in source order; deeper content
  // keeps its structure, so split members stay adjacent at their split's
  // position and therefore in the same workspace.
  bool BuildFolderWorkspace(const std::string& folder_id,
                            const std::string& expected_parent_id,
                            const std::string& arc_profile) {
    const auto item_it = items_->find(folder_id);
    if (item_it == items_->end() || !item_it->second.parent_id.has_value() ||
        *item_it->second.parent_id != expected_parent_id ||
        item_it->second.kind != SourceItemKind::kFolder ||
        !claimed_item_ids_.insert(folder_id).second) {
      return Fail(ArcImportStatus::kGraphViolation);
    }
    const SourceItem& folder = item_it->second;
    const base::Uuid workspace_id =
        MakeDeterministicArcId(kFolderWorkspaceIdDomain, folder.id);
    if (!AddWorkspace(workspace_id, folder.title.empty() ? "Untitled Folder"
                                                         : folder.title)) {
      return false;
    }
    plan_.workspace_arc_profiles[workspace_id] = arc_profile;
    ++plan_.stats.folder_workspace_count;
    size_t position = 0;
    for (const std::string& child_id : folder.children) {
      if (!VisitItem(child_id, folder.id, workspace_id, std::nullopt,
                     SortKey(position++), /*depth=*/2, /*emit=*/true)) {
        return false;
      }
    }
    return true;
  }

  static std::string SpaceTitle(const SourceSpace& space) {
    return space.title.empty() ? "Imported Workspace" : space.title;
  }

  // WS-ISO-10: the Arc profiles owning spaces, in sidebar order.
  void RecordArcProfileSpace(const SourceSpace& space) {
    auto profile_it =
        std::ranges::find(plan_.arc_profiles, space.arc_profile,
                          &ArcImportProfileSpaces::directory_name);
    if (profile_it == plan_.arc_profiles.end()) {
      plan_.arc_profiles.push_back({.directory_name = space.arc_profile});
      profile_it = std::prev(plan_.arc_profiles.end());
    }
    profile_it->space_titles.push_back(SpaceTitle(space));
  }

  bool BuildWorkspace(const SourceSpace& space,
                      const std::vector<const SourceItem*>& top_apps) {
    const base::Uuid workspace_id =
        MakeDeterministicArcId(workspace_domain_, space.id);
    if (!AddWorkspace(workspace_id, SpaceTitle(space))) {
      return false;
    }
    plan_.workspace_arc_profiles[workspace_id] = space.arc_profile;
    const size_t nodes_before = plan_.tree.nodes.size();

    size_t top_level_position = 0;
    size_t emitted_top_apps = 0;
    for (const SourceItem* container : top_apps) {
      const size_t before = top_level_position;
      if (!BuildTopApps(*container, workspace_id,
                        /*name_profile=*/emitted_top_apps > 0,
                        &top_level_position)) {
        return false;
      }
      emitted_top_apps += top_level_position - before;
    }
    // (folder item ID, pinned root ID) in source order.
    std::vector<std::pair<std::string, std::string>> folder_workspaces;
    for (size_t root_index = 0; root_index < space.root_container_ids.size();
         ++root_index) {
      const std::string& root_id = space.root_container_ids[root_index];
      const auto root_it = items_->find(root_id);
      if (root_it == items_->end() ||
          root_it->second.kind != SourceItemKind::kContainer ||
          root_it->second.parent_id.has_value() ||
          !root_it->second.container_space_id.has_value() ||
          *root_it->second.container_space_id != space.id ||
          !claimed_item_ids_.insert(root_id).second) {
        return Fail(ArcImportStatus::kGraphViolation);
      }
      // SourceSpace guarantees {pinned, unpinned} root order.
      const bool pinned_root = root_index == 0;
      for (const std::string& child_id : root_it->second.children) {
        if (pinned_root && IsFolder(child_id)) {
          ++plan_.stats.source_top_level_folder_count;
          if (options_->folders_as_workspaces) {
            folder_workspaces.emplace_back(child_id, root_id);
            continue;
          }
        }
        if (!VisitItem(child_id, root_id, workspace_id, std::nullopt,
                       SortKey(top_level_position++), /*depth=*/1,
                       /*emit=*/true)) {
          return false;
        }
      }
    }
    const bool space_workspace_is_empty =
        plan_.tree.nodes.size() == nodes_before;
    for (const auto& [folder_id, root_id] : folder_workspaces) {
      if (!BuildFolderWorkspace(folder_id, root_id, space.arc_profile)) {
        return false;
      }
    }
    // When every item of a space moved into folder workspaces, an empty space
    // workspace would only be clutter. Without promotion it is always kept.
    if (!folder_workspaces.empty() && space_workspace_is_empty) {
      std::erase_if(plan_.tree.workspaces,
                    [&workspace_id](const tab_tree::Workspace& workspace) {
                      return workspace.id == workspace_id;
                    });
      plan_.workspace_arc_profiles.erase(workspace_id);
      --plan_.stats.imported_workspace_count;
    }
    return true;
  }

  bool BuildPlan() {
    if (!CollectTopApps()) {
      return false;
    }
    std::set<std::string> space_profiles;
    for (const auto& [id, space] : *spaces_) {
      space_profiles.insert(space.arc_profile);
    }
    for (size_t index = 0; index < ordered_space_ids_->size(); ++index) {
      const auto space_it = spaces_->find((*ordered_space_ids_)[index]);
      if (space_it == spaces_->end() ||
          !BuildWorkspace(space_it->second,
                          TopAppsForSpace(index, space_it->second,
                                          space_profiles))) {
        return false;
      }
      RecordArcProfileSpace(space_it->second);
    }
    if (claimed_item_ids_.size() != items_->size()) {
      return Fail(ArcImportStatus::kGraphViolation);
    }
    return true;
  }

  const base::raw_ref<const std::map<std::string, SourceSpace>> spaces_;
  const base::raw_ref<const std::map<std::string, SourceItem>> items_;
  const base::raw_ref<const std::vector<std::string>> ordered_space_ids_;
  const base::raw_ref<const ArcImportPlanOptions> options_;
  const std::string_view workspace_domain_;
  const std::string_view item_domain_;
  size_t workspace_position_ = 0;
  // Same default as ArcParser: a failure without Fail() reports it.
  ArcImportStatus status_ = ArcImportStatus::kInvalidJson;
  ArcImportPlan plan_;
  std::set<std::string> claimed_item_ids_;
  std::vector<raw_ptr<const SourceItem>> top_apps_;
  std::set<std::string> served_top_app_profiles_;
};

}  // namespace

ArcImportStatus BuildArcImportPlan(
    const std::map<std::string, SourceSpace>& spaces,
    const std::map<std::string, SourceItem>& items,
    const std::vector<std::string>& ordered_space_ids,
    const ArcImportPlanOptions& options,
    ArcImportPlan* plan) {
  return ArcPlanBuilder(spaces, items, ordered_space_ids, options).Run(plan);
}

}  // namespace ahoi::importer::arc::internal
