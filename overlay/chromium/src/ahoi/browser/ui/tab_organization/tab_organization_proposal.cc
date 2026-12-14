// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/tab_organization/tab_organization_proposal.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace ahoi::tab_organization {

namespace {

using Node = tab_tree::TreeNode;
using NodeIndex = std::unordered_map<base::Uuid, const Node*, base::UuidHash>;
using IdSet = std::unordered_set<base::Uuid, base::UuidHash>;

std::string Website(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return {};
  }
  std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return domain.empty() ? std::string(url.host()) : domain;
}

}  // namespace

Proposal::Proposal() = default;
Proposal::Proposal(const Proposal&) = default;
Proposal::Proposal(Proposal&&) noexcept = default;
Proposal::~Proposal() = default;

Result BuildProposal(const Snapshot& snapshot, const Request& request) {
  if (!snapshot.context.workspace_id.is_valid() ||
      snapshot.context.profile_token.empty() ||
      snapshot.context.window_token.empty()) {
    return {.status = Status::kInvalidSnapshot};
  }
  if (!snapshot.splits_complete) {
    return {.status = Status::kIncompleteSplits};
  }
  std::u16string folder_name;
  if (request.rule == Rule::kNamedFolder) {
    base::TrimWhitespace(request.folder_name, base::TRIM_ALL, &folder_name);
    if (folder_name.empty()) {
      return {.status = Status::kInvalidFolderName};
    }
  } else if (request.rule != Rule::kWebsite) {
    return {.status = Status::kInvalidSelection};
  }

  Proposal proposal;
  proposal.context_ = snapshot.context;
  proposal.request_ = request;
  NodeIndex nodes;
  nodes.reserve(snapshot.nodes.size());
  std::unordered_map<base::Uuid, std::vector<const Node*>, base::UuidHash>
      children;
  size_t workspace_node_count = 0;
  for (const Node& node : snapshot.nodes) {
    ++proposal.work_.indexed_nodes;
    if (!node.id.is_valid() || !nodes.emplace(node.id, &node).second) {
      return {.status = Status::kInvalidSnapshot};
    }
    if (node.tombstone || node.workspace_id != snapshot.context.workspace_id) {
      continue;
    }
    if (node.model_version != tab_tree::kCurrentModelVersion ||
        node.sort_key.empty() ||
        (node.parent_id && !node.parent_id->is_valid()) ||
        (node.type != tab_tree::TreeNodeType::kFolder &&
         node.type != tab_tree::TreeNodeType::kSavedPage)) {
      return {.status = Status::kInvalidSnapshot};
    }
    ++workspace_node_count;
    children[node.parent_id.value_or(base::Uuid())].push_back(&node);
  }
  // Validate the existing forest once; iterative traversal handles arbitrary
  // supported nesting without recursion or per-page ancestor walks.
  for (const auto& [parent_id, siblings] : children) {
    if (!parent_id.is_valid()) {
      continue;
    }
    auto parent = nodes.find(parent_id);
    if (parent == nodes.end() || parent->second->tombstone ||
        parent->second->workspace_id != snapshot.context.workspace_id ||
        parent->second->type != tab_tree::TreeNodeType::kFolder) {
      return {.status = Status::kInvalidSnapshot};
    }
  }
  for (auto& [parent_id, siblings] : children) {
    if (siblings.size() > 1) {
      ++proposal.work_.sorted_sibling_lists;
      std::ranges::sort(siblings, [](const Node* lhs, const Node* rhs) {
        return lhs->sort_key == rhs->sort_key ? lhs->id < rhs->id
                                             : lhs->sort_key < rhs->sort_key;
      });
    }
  }
  std::vector<const Node*> pending;
  auto append_children = [&](const base::Uuid& parent_id) {
    auto it = children.find(parent_id);
    if (it != children.end()) {
      pending.insert(pending.end(), it->second.rbegin(), it->second.rend());
    }
  };
  append_children(base::Uuid());
  std::vector<const Node*> ordered_pages;
  ordered_pages.reserve(workspace_node_count);
  while (!pending.empty()) {
    const Node* node = pending.back();
    pending.pop_back();
    ++proposal.work_.ordered_nodes;
    if (node->type == tab_tree::TreeNodeType::kFolder) {
      append_children(node->id);
    } else {
      ordered_pages.push_back(node);
    }
  }
  // A cycle cannot be reached from a root in this single-parent forest.
  if (proposal.work_.ordered_nodes != workspace_node_count) {
    return {.status = Status::kInvalidSnapshot};
  }

  IdSet selected;
  selected.reserve(request.selected_ids.empty() ? ordered_pages.size()
                                               : request.selected_ids.size());
  if (request.selected_ids.empty()) {
    for (const Node* node : ordered_pages) {
      selected.insert(node->id);
    }
  } else {
    for (const base::Uuid& id : request.selected_ids) {
      auto node = nodes.find(id);
      if (!id.is_valid() || !selected.insert(id).second ||
          node == nodes.end() ||
          node->second->tombstone ||
          node->second->workspace_id != snapshot.context.workspace_id ||
          node->second->type != tab_tree::TreeNodeType::kSavedPage) {
        return {.status = Status::kInvalidSelection};
      }
    }
  }
  if (selected.empty()) {
    return {.status = Status::kNoPages};
  }
  proposal.work_.selected_pages = selected.size();

  using SplitIndex =
      std::unordered_map<base::Uuid, const sync::SharedSplitMetadata*,
                         base::UuidHash>;
  SplitIndex split_by_page;
  IdSet split_ids;
  for (const auto& split : snapshot.splits) {
    if (split.workspace_id != snapshot.context.workspace_id) {
      continue;
    }
    if (!split.id.is_valid() || !split_ids.insert(split.id).second ||
        split.topology.member_ids.size() < 2 ||
        split.topology.member_ids.size() > 4) {
      return {.status = Status::kInvalidSnapshot};
    }
    size_t selected_members = 0;
    for (const base::Uuid& id : split.topology.member_ids) {
      auto node = nodes.find(id);
      if (node == nodes.end() || node->second->tombstone ||
          node->second->workspace_id != split.workspace_id ||
          node->second->type != tab_tree::TreeNodeType::kSavedPage ||
          !split_by_page.emplace(id, &split).second) {
        return {.status = Status::kInvalidSnapshot};
      }
      selected_members += selected.contains(id);
    }
    if (selected_members &&
        selected_members != split.topology.member_ids.size()) {
      return {.status = Status::kPartialSplit};
    }
  }

  std::unordered_map<std::string, size_t> url_counts;
  for (const Node* node : ordered_pages) {
    if (selected.contains(node->id) && node->url.is_valid()) {
      ++url_counts[node->url.spec()];
    }
  }
  IdSet emitted;
  emitted.reserve(selected.size());
  std::unordered_map<std::string, size_t> folder_by_key;
  for (const Node* node : ordered_pages) {
    if (!selected.contains(node->id) || emitted.contains(node->id)) {
      continue;
    }
    Unit unit;
    auto split = split_by_page.find(node->id);
    std::vector<base::Uuid> member_ids{node->id};
    if (split != split_by_page.end()) {
      unit.split_id = split->second->id;
      member_ids = split->second->topology.member_ids;
      proposal.selected_splits_.push_back(*split->second);
    }
    std::vector<std::string> websites;
    for (const base::Uuid& id : member_ids) {
      const Node& member = *nodes.at(id);
      emitted.insert(id);
      unit.pages.push_back({.original = member,
                            .exact_url_duplicate =
                                member.url.is_valid() &&
                                url_counts.at(member.url.spec()) > 1});
      if (request.rule == Rule::kWebsite) {
        ++proposal.work_.domain_lookups;
        std::string website = Website(member.url);
        if (website.empty()) {
          return {.status = Status::kWebsiteUnavailable};
        }
        if (std::ranges::find(websites, website) == websites.end()) {
          websites.push_back(std::move(website));
        }
      }
    }
    std::string key;
    std::u16string title = folder_name;
    if (request.rule == Rule::kWebsite) {
      key = "site:" + websites.front();
      title = base::UTF8ToUTF16(websites.front());
      if (websites.size() > 1) {
        // A mixed-site split stays an explicitly labelled, separate unit.
        // Its members must never get silently assigned to different folders.
        key = "split:" + unit.split_id->AsLowercaseString();
        for (size_t i = 1; i < websites.size(); ++i) {
          title += u" + " + base::UTF8ToUTF16(websites[i]);
        }
      }
    }
    auto [group, inserted] =
        folder_by_key.emplace(key, proposal.folders_.size());
    if (inserted) {
      proposal.folders_.push_back({.anchor_id = node->id,
                                   .title = std::move(title),
                                   .parent_id = node->parent_id,
                                   .sort_key = node->sort_key,
                                   .units = {}});
    }
    proposal.folders_[group->second].units.push_back(std::move(unit));
  }
  return {.status = Status::kOk, .proposal = std::move(proposal)};
}

Status Proposal::Revalidate(const Snapshot& current) const {
  if (context_ != current.context) {
    return Status::kStale;
  }
  Result rebuilt = BuildProposal(current, request_);
  if (rebuilt.status != Status::kOk ||
      folders_ != rebuilt.proposal->folders_ ||
      selected_splits_ != rebuilt.proposal->selected_splits_) {
    return Status::kStale;
  }
  return Status::kOk;
}

}  // namespace ahoi::tab_organization
