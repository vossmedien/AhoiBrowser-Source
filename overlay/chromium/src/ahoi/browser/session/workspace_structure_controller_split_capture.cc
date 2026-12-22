// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/workspace_structure_controller.h"

#include <algorithm>

#include "ahoi/browser/session/native_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/sync/sync_merge.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"

namespace ahoi::session {
namespace {

sync::SharedSplitMetadata Metadata(const sync::SplitGroupRecord& record) {
  return {record.id, record.workspace_id, record.topology, record.ratios};
}

}  // namespace

SplitCaptureAdoption ClassifySplitCapture(
    bool native_change,
    bool record_tombstone,
    const std::optional<sync::SharedSplitMetadata>& observed,
    const sync::SharedSplitMetadata& current,
    const base::Uuid& record_workspace_id) {
  if (record_tombstone || !observed || *observed == current) {
    return SplitCaptureAdoption::kNone;
  }
  if (native_change) {
    return SplitCaptureAdoption::kNativeChange;
  }
  if (current.workspace_id != record_workspace_id &&
      current.topology == observed->topology &&
      current.ratios == observed->ratios) {
    return SplitCaptureAdoption::kWorkspaceOnly;
  }
  return SplitCaptureAdoption::kNone;
}

void WorkspaceStructureController::TombstoneRemovedSplits() {
  if (pending_removed_native_splits_.empty()) {
    return;
  }
  for (auto& [id, entry] : state_.entries) {
    if (!pending_removed_native_splits_.contains(entry.native_split_token)) {
      continue;
    }
    auto* split = std::get_if<sync::SplitGroupRecord>(&entry.record);
    if (!split || split->tombstone) {
      continue;
    }
    const auto old = entry.record;
    split->tombstone = true;
    if (!Stamp(&entry.record, &old)) {
      entry.record = old;
      continue;
    }
    local_changes_.insert(id);
    blocked_publications_.erase(id);
    remote_authorities_.erase(id);
    entry.pending.clear();
    entry.pending_expected.clear();
    dirty_ = true;
  }
  for (const auto& token : pending_removed_native_splits_) {
    changed_native_splits_.erase(token);
  }
  pending_removed_native_splits_.clear();
}

void WorkspaceStructureController::CaptureSplits() {
  for (const auto& browser : Windows()) {
    if (!browser) {
      continue;
    }
    auto* model = browser->GetTabStripModel();
    for (const auto native_id : model->ListSplits()) {
      const std::string token = native_id.ToString();
      // A pane extraction can restore the remainder with the same token.
      pending_removed_native_splits_.erase(token);
      auto found = std::ranges::find_if(state_.entries, [&](const auto& item) {
        return item.second.native_split_token == token &&
               std::holds_alternative<sync::SplitGroupRecord>(
                   item.second.record);
      });
      if (found == state_.entries.end()) {
        // Chromium may allocate a new runtime token on SessionRestore. Match
        // the complete stable member set once, never individual pane URLs.
        const auto captured = CaptureNativeSplit(
            *bridge_, *model, native_id, base::Uuid::GenerateRandomV4(), nullptr);
        if (!captured) {
          continue;
        }
        auto match = state_.entries.end();
        bool ambiguous = false;
        for (auto it = state_.entries.begin(); it != state_.entries.end();
             ++it) {
          const auto* split =
              std::get_if<sync::SplitGroupRecord>(&it->second.record);
          if (!split || split->tombstone ||
              split->workspace_id != captured->workspace_id ||
              split->topology.member_ids != captured->topology.member_ids) {
            continue;
          }
          if (match != state_.entries.end()) {
            ambiguous = true;
            break;
          }
          match = it;
        }
        if (ambiguous) {
          continue;
        }
        if (match != state_.entries.end()) {
          found = match;
          found->second.native_split_token = token;
          dirty_ = true;
        }
      }
      const auto id = found == state_.entries.end()
                          ? base::Uuid::GenerateRandomV4()
                          : found->first;
      const auto previous =
          found == state_.entries.end()
              ? std::optional<sync::SharedSplitMetadata>()
              : std::make_optional(
                    Metadata(std::get<sync::SplitGroupRecord>(
                        found->second.record)));
      const auto current = CaptureNativeSplit(*bridge_, *model, native_id, id,
                                              previous ? &*previous : nullptr);
      if (!current) {
        continue;
      }
      if (found == state_.entries.end()) {
        WorkspaceStructureEntry entry;
        entry.record = sync::SplitGroupRecord{
            .id = id,
            .workspace_id = current->workspace_id,
            .topology = current->topology,
            .ratios = current->ratios};
        if (!Stamp(&entry.record, nullptr)) {
          continue;
        }
        local_changes_.insert(id);
        entry.native_split_token = token;
        entry.observed_split = current;
        state_.entries.emplace(id, std::move(entry));
        continue;
      }
      auto& entry = found->second;
      auto& record = std::get<sync::SplitGroupRecord>(entry.record);
      const SplitCaptureAdoption adoption = ClassifySplitCapture(
          changed_native_splits_.contains(token), record.tombstone,
          entry.observed_split, *current, record.workspace_id);
      if (adoption == SplitCaptureAdoption::kNone) {
        continue;
      }
      const auto old = entry.record;
      if (adoption == SplitCaptureAdoption::kWorkspaceOnly ||
          current->workspace_id != entry.observed_split->workspace_id) {
        record.workspace_id = current->workspace_id;
      }
      if (current->topology != entry.observed_split->topology) {
        record.topology = current->topology;
      }
      if (current->ratios != entry.observed_split->ratios) {
        record.ratios = current->ratios;
      }
      if (!Stamp(&entry.record, &old)) {
        entry.record = old;
        continue;
      }
      local_changes_.insert(id);
      remote_authorities_.erase(id);
      entry.observed_split = current;
      entry.pending.clear();
      entry.pending_expected.clear();
      blocked_publications_.erase(id);
      changed_native_splits_.erase(token);
    }
  }
}

}  // namespace ahoi::session
