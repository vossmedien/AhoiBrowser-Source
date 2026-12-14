// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_PROPOSAL_H_
#define AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_PROPOSAL_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_model.h"

namespace ahoi::tab_organization {

enum class Rule { kNamedFolder, kWebsite };
enum class Status {
  kOk,
  kInvalidSnapshot,
  kInvalidSelection,
  kInvalidFolderName,
  kNoPages,
  kIncompleteSplits,
  kPartialSplit,
  kWebsiteUnavailable,
  kStale,
};

// Opaque identities of the actual browser context, not paths or display names.
// The owner renews generation for every tree/native split/context change and
// captures this context together with the nodes and complete split membership.
struct Context {
  base::Uuid workspace_id;
  std::string profile_token;
  std::string window_token;
  uint64_t generation = 0;
  // Window-local Workspace/active-tab transitions, independently of the
  // structure authority epoch. Preserve both counters without hashing.
  uint64_t owner_generation = 0;
  bool operator==(const Context&) const = default;
};

struct Snapshot {
  Context context;
  // Existing authoritative records. Input order need not be tree order;
  // tombstones and other workspaces may be present in the profile snapshot.
  std::vector<tab_tree::TreeNode> nodes;
  std::vector<sync::SharedSplitMetadata> splits;
  // Must cover native splits too. An uncaptured native split is a missing
  // dependency, never an ordinary page (same contract as Archive).
  bool splits_complete = false;
};

struct Request {
  Rule rule = Rule::kNamedFolder;
  std::u16string folder_name;
  // Empty means all active pages of this workspace, including nested pages.
  // Explicit selection accepts pages only and must contain whole splits.
  std::vector<base::Uuid> selected_ids;
};

struct Page {
  tab_tree::TreeNode original;
  bool exact_url_duplicate = false;
  bool operator==(const Page&) const = default;
};

struct Unit {
  std::optional<base::Uuid> split_id;
  // Native topology order for splits, otherwise exactly one page. All members
  // stay contiguous and move to the same folder without any status change.
  std::vector<Page> pages;
  bool operator==(const Unit&) const = default;
};

struct Folder {
  base::Uuid anchor_id;
  std::u16string title;
  // Place the new folder at its first selected tree position, as the
  // existing CreateStyledFolderAroundNodes does. Display this destination in
  // the preview, including when members currently have different parents.
  std::optional<base::Uuid> parent_id;
  std::string sort_key;
  std::vector<Unit> units;
  bool operator==(const Folder&) const = default;
};

// Actual work counts for the candidate-bound large-collection measurement.
// Ordering is O(n log n), subsequent indexing/grouping is expected O(n).
struct Work {
  size_t indexed_nodes = 0;
  size_t ordered_nodes = 0;
  size_t sorted_sibling_lists = 0;
  size_t selected_pages = 0;
  size_t domain_lookups = 0;
};

struct Result;

// Immutable, local preview data; no second tree, persistent state, ID creation,
// WebContents access, navigation, store calls or implicit Save/Close action.
class Proposal {
 public:
  Proposal(const Proposal&);
  Proposal(Proposal&&) noexcept;
  Proposal& operator=(const Proposal&) = default;
  Proposal& operator=(Proposal&&) = default;
  ~Proposal();

  const Context& context() const { return context_; }
  Rule rule() const { return request_.rule; }
  const std::vector<Folder>& folders() const { return folders_; }
  const Work& work() const { return work_; }

  // Immediately before the owner's one atomic store call, on its owning
  // sequence with no intervening async work. A stale preview needs rebuilding
  // and a fresh explicit confirmation; never silently apply the rebuilt plan.
  [[nodiscard]] Status Revalidate(const Snapshot& current) const;

 private:
  friend Result BuildProposal(const Snapshot&, const Request&);
  Proposal();

  Context context_;
  Request request_;
  std::vector<Folder> folders_;
  std::vector<sync::SharedSplitMetadata> selected_splits_;
  Work work_;
};

struct Result {
  Status status = Status::kInvalidSnapshot;
  std::optional<Proposal> proposal;
};

[[nodiscard]] Result BuildProposal(const Snapshot& snapshot,
                                   const Request& request);

}  // namespace ahoi::tab_organization

#endif  // AHOI_BROWSER_UI_TAB_ORGANIZATION_TAB_ORGANIZATION_PROPOSAL_H_
