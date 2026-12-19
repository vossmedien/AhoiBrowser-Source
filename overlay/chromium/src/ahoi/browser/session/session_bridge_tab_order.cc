// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/session_bridge.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/stringprintf.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"

namespace ahoi {
namespace {

bool IsRootTemporaryPage(const tab_tree::TreeNode& node,
                         const base::Uuid& workspace_id) {
  return !node.tombstone && node.type == tab_tree::TreeNodeType::kSavedPage &&
         node.is_temporary && !node.parent_id.has_value() &&
         node.workspace_id == workspace_id;
}

}  // namespace

void SessionBridge::ScheduleTemporaryTabOrderSync(
    TabStripModel* tab_strip_model,
    tabs::TabInterface* moved_tab,
    std::optional<base::Uuid> target_node_id,
    bool before_target) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto browser = model_windows_.find(tab_strip_model);
  if (!tab_strip_model || shutting_down_ || applying_synced_tree_snapshot_ ||
      !is_ready() || SessionRestore::IsRestoring(profile_) ||
      browser == model_windows_.end()) {
    return;
  }
  // Chromium reports a pin as a move to index zero. This local prefix
  // must not replace the shared page order with the native strip order.
  if (!moved_tab || moved_tab->IsPinned()) {
    return;
  }
  const auto runtime = runtime_tabs_.find(moved_tab);
  if (runtime == runtime_tabs_.end() || !runtime->second.is_temporary ||
      !runtime->second.node_id || !runtime->second.workspace_id ||
      runtime->second.shared_binding_invalidated) {
    return;
  }
  const auto window = windows_.find(browser->second);
  if (window == windows_.end()) {
    return;
  }
  const uint64_t generation = ++next_temporary_tab_order_sync_generation_;
  const base::Uuid window_id = window->second.window_id;
  const base::Uuid workspace_id = *runtime->second.workspace_id;
  const std::pair<base::Uuid, base::Uuid> pending_key(window_id, workspace_id);
  if (!target_node_id &&
      pending_temporary_tab_order_sync_.contains(pending_key)) {
    return;
  }
  pending_temporary_tab_order_sync_.insert_or_assign(pending_key, generation);
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&SessionBridge::SyncTemporaryTabOrder,
                     weak_ptr_factory_.GetWeakPtr(), window_id, workspace_id,
                     *runtime->second.node_id, target_node_id, before_target,
                     generation));
}

void SessionBridge::SyncTemporaryTabOrder(base::Uuid window_id,
                                          base::Uuid workspace_id,
                                          base::Uuid source_node_id,
                                          std::optional<base::Uuid> target_node_id,
                                          bool before_target,
                                          uint64_t generation) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::pair<base::Uuid, base::Uuid> pending_key(window_id, workspace_id);
  const auto pending = pending_temporary_tab_order_sync_.find(pending_key);
  if (pending == pending_temporary_tab_order_sync_.end() ||
      pending->second != generation) {
    return;
  }
  pending_temporary_tab_order_sync_.erase(pending);
  const auto browser = id_windows_.find(window_id);
  if (shutting_down_ || applying_synced_tree_snapshot_ || !is_ready() ||
      SessionRestore::IsRestoring(profile_) || browser == id_windows_.end() ||
      !tab_tree_store_) {
    return;
  }
  const auto window = windows_.find(browser->second);
  if (window == windows_.end() || !window->second.tab_strip_model) {
    return;
  }
  TabStripModel* tab_strip_model = window->second.tab_strip_model;

  // A move changes only the order of local root temporary pages. Pages from
  // another device retain their slots. Reuse existing keys when distinct.
  std::vector<base::Uuid> local_ids;
  for (tabs::TabInterface* tab : *tab_strip_model) {
    const auto runtime = runtime_tabs_.find(tab);
    if (tab->IsPinned() || runtime == runtime_tabs_.end() ||
        !runtime->second.node_id ||
        !runtime->second.workspace_id ||
        runtime->second.shared_binding_invalidated) {
      continue;
    }
    if (*runtime->second.workspace_id != workspace_id) {
      continue;
    }
    tab_tree::TreeNode node;
    if (tab_tree_store_->GetNode(*runtime->second.node_id, &node) !=
            tab_tree::TabTreeStore::Result::kOk ||
        !IsRootTemporaryPage(node, *runtime->second.workspace_id)) {
      continue;
    }
    if (!std::ranges::contains(local_ids, node.id)) {
      local_ids.push_back(node.id);
    }
  }

  if (local_ids.size() < 2u) {
    return;
  }
  const base::Time now = base::Time::Now();
  std::vector<tab_tree::TreeNode> roots;
  if (tab_tree_store_->GetChildren(workspace_id, std::nullopt, &roots) !=
      tab_tree::TabTreeStore::Result::kOk) {
    return;
  }
  std::vector<tab_tree::TreeNode> temporary_roots;
  temporary_roots.reserve(roots.size());
  for (const tab_tree::TreeNode& node : roots) {
    if (IsRootTemporaryPage(node, workspace_id)) {
      temporary_roots.push_back(node);
    }
  }
  std::vector<base::Uuid> reordered_ids;
  reordered_ids.reserve(temporary_roots.size());
  if (target_node_id && target_node_id->is_valid()) {
    for (const tab_tree::TreeNode& node : temporary_roots) {
      reordered_ids.push_back(node.id);
    }
    const auto source = std::ranges::find(reordered_ids, source_node_id);
    const auto target = std::ranges::find(reordered_ids, *target_node_id);
    if (source == reordered_ids.end() || target == reordered_ids.end() ||
        source_node_id == *target_node_id) {
      return;
    }
    reordered_ids.erase(source);
    auto insertion = std::ranges::find(reordered_ids, *target_node_id);
    if (!before_target) {
      ++insertion;
    }
    reordered_ids.insert(insertion, source_node_id);
  } else {
    std::set<base::Uuid> present_ids;
    for (const tab_tree::TreeNode& node : temporary_roots) {
      present_ids.insert(node.id);
    }
    if (!std::ranges::all_of(local_ids, [&](const base::Uuid& id) {
          return present_ids.contains(id);
        })) {
      return;
    }
    std::set<base::Uuid> local_set(local_ids.begin(), local_ids.end());
    size_t next_local = 0;
    for (const tab_tree::TreeNode& node : temporary_roots) {
      reordered_ids.push_back(local_set.contains(node.id)
                                  ? local_ids[next_local++] : node.id);
    }
  }
  bool changed = false;
  for (size_t index = 0; index < temporary_roots.size(); ++index) {
    changed |= temporary_roots[index].id != reordered_ids[index];
  }
  if (!changed) {
    return;
  }

  // Two devices can append to the same last key offline. In that case
  // swapping the keys would leave the UUID tie-break in charge. Give the
  // temporary slots distinct keys in one transaction on the first move.
  const bool tied =
      std::ranges::adjacent_find(temporary_roots, {},
                                 &tab_tree::TreeNode::sort_key) !=
      temporary_roots.end();
  std::vector<tab_tree::TabTreeStore::SavedPageMove> moves;
  moves.reserve(temporary_roots.size());
  for (size_t index = 0; index < temporary_roots.size(); ++index) {
    if (!tied && temporary_roots[index].id == reordered_ids[index]) {
      continue;
    }
    moves.push_back({.node_id = reordered_ids[index],
                     .workspace_id = workspace_id,
                     .parent_id = std::nullopt,
                     .sort_key = tied ? base::StringPrintf("@%016zx", index)
                                      : temporary_roots[index].sort_key,
                     .is_temporary = true});
  }
  if (!moves.empty()) {
    std::ignore = tab_tree_store_->MoveSavedPagesAtomically(moves, now);
  }
}

tab_tree::TabTreeStore::Result SessionBridge::MakeTabTemporary(
    tabs::TabInterface* tab) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto found = runtime_tabs_.find(tab);
  if (!is_ready() || found == runtime_tabs_.end() || !found->second.node_id) {
    return tab_tree::TabTreeStore::Result::kNotFound;
  }
  const tab_tree::TabTreeStore::Result result =
      tab_tree_store_->SetPageTemporary(*found->second.node_id, true,
                                        base::Time::Now());
  if (result == tab_tree::TabTreeStore::Result::kOk) {
    // Store observers may synchronously reconcile runtime bindings. Do not
    // retain the iterator from before SetPageTemporary across that callback.
    const auto updated = runtime_tabs_.find(tab);
    if (updated != runtime_tabs_.end()) {
      updated->second.is_temporary = true;
      ScheduleTemporaryTabOrderSync(updated->second.tab_strip_model, tab);
    }
  }
  return result;
}

void SessionBridge::RequestTemporaryTabOrderSync(
    tabs::TabInterface* tab,
    std::optional<base::Uuid> target_node_id,
    bool before_target) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const auto found = runtime_tabs_.find(tab);
  if (found != runtime_tabs_.end()) {
    ScheduleTemporaryTabOrderSync(found->second.tab_strip_model, tab,
                                  target_node_id, before_target);
  }
}

}  // namespace ahoi
