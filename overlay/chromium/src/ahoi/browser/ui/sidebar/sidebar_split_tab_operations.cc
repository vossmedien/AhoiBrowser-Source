// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_split_tab_operations.h"

#include <algorithm>
#include <optional>
#include <tuple>
#include <vector>

#include "base/check.h"
#include "base/logging.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_collection.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"

namespace ahoi::sidebar {
namespace {

split_tabs::SplitTabVisualData VisualDataForRemainingPanes(
    size_t remaining_count,
    const split_tabs::SplitTabVisualData& previous) {
  if (remaining_count == 3u) {
    return split_tabs::SplitTabVisualData::ForThreePane(previous.split_layout(),
                                                        previous.arrangement());
  }
  return split_tabs::SplitTabVisualData(previous.split_layout());
}

std::vector<int> SplitPaneHandles(TabStripModel* tab_strip_model,
                                  split_tabs::SplitTabId split_id) {
  const split_tabs::SplitTabData* const split_data =
      tab_strip_model ? tab_strip_model->GetSplitData(split_id) : nullptr;
  if (!split_data) {
    return {};
  }
  std::vector<int> handles;
  for (tabs::TabInterface* pane : split_data->ListTabs()) {
    if (!pane) {
      return {};
    }
    handles.push_back(pane->GetHandle().raw_value());
  }
  return handles;
}

tabs::TabInterface* FindTabByHandle(TabStripModel* tab_strip_model,
                                    int handle) {
  if (!tab_strip_model || handle < 0) {
    return nullptr;
  }
  for (tabs::TabInterface* tab : *tab_strip_model) {
    if (tab && tab->GetHandle().raw_value() == handle) {
      return tab;
    }
  }
  return nullptr;
}

// Applies `desired_handles` by moving each desired pane into the slot of the
// pane that currently holds it. This is the same ordered `ReorderTabInSplit`
// sequence the content drop controller uses: no WebContents is recreated and
// no second ordering model exists.
bool ReorderSplitPanesTo(TabStripModel* tab_strip_model,
                         split_tabs::SplitTabId split_id,
                         const std::vector<int>& desired_handles) {
  if (!tab_strip_model->ContainsSplit(split_id) ||
      desired_handles.size() < 2u ||
      desired_handles.size() > tabs::SplitTabCollection::kMaxTabs) {
    return false;
  }
  std::vector<int> current_handles =
      SplitPaneHandles(tab_strip_model, split_id);
  std::vector<int> sorted_current = current_handles;
  std::vector<int> sorted_desired = desired_handles;
  std::ranges::sort(sorted_current);
  std::ranges::sort(sorted_desired);
  if (current_handles.size() != desired_handles.size() ||
      sorted_current != sorted_desired) {
    return false;
  }

  for (size_t index = 0; index < desired_handles.size(); ++index) {
    if (!tab_strip_model->ContainsSplit(split_id)) {
      return false;
    }
    const split_tabs::SplitTabData* const split_data =
        tab_strip_model->GetSplitData(split_id);
    if (!split_data) {
      return false;
    }
    const std::vector<tabs::TabInterface*> current = split_data->ListTabs();
    if (current.size() != desired_handles.size() || !current[index]) {
      return false;
    }
    if (current[index]->GetHandle().raw_value() == desired_handles[index]) {
      continue;
    }
    tabs::TabInterface* const desired =
        FindTabByHandle(tab_strip_model, desired_handles[index]);
    if (!desired ||
        !tab_strip_model->ReorderTabInSplit(desired, current[index])) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::optional<SplitTabExtractionSnapshot> CaptureSplitTabExtractionSnapshot(
    TabStripModel* tab_strip_model,
    tabs::TabInterface* source) {
  if (!CanExtractTabFromSplitPreservingRemainder(tab_strip_model, source)) {
    return std::nullopt;
  }
  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(*source->GetSplit());
  if (!split_data || !split_data->visual_data()) {
    return std::nullopt;
  }
  SplitTabExtractionSnapshot snapshot{
      .split_id = *source->GetSplit(),
      .visual_data = *split_data->visual_data()};
  for (tabs::TabInterface* pane : split_data->ListTabs()) {
    if (!pane || tab_strip_model->GetIndexOfTab(pane) < 0) {
      return std::nullopt;
    }
    snapshot.member_handles.push_back(pane->GetHandle().raw_value());
  }
  return snapshot;
}

bool RestoreSplitTabExtraction(TabStripModel* tab_strip_model,
                               const SplitTabExtractionSnapshot& snapshot) {
  if (!tab_strip_model || snapshot.member_handles.size() < 2u ||
      snapshot.member_handles.size() > tabs::SplitTabCollection::kMaxTabs) {
    return false;
  }

  const auto find_member = [tab_strip_model](int handle) {
    for (tabs::TabInterface* candidate : *tab_strip_model) {
      if (candidate && candidate->GetHandle().raw_value() == handle) {
        return candidate;
      }
    }
    return static_cast<tabs::TabInterface*>(nullptr);
  };

  // Fail before the first mutation if an original member disappeared, joined
  // another split, or an unrelated tab entered the remainder split. Removing
  // such a split would corrupt state outside this transaction.
  for (int handle : snapshot.member_handles) {
    tabs::TabInterface* const member = find_member(handle);
    if (!member || tab_strip_model->GetIndexOfTab(member) < 0 ||
        (member->GetSplit().has_value() &&
         member->GetSplit() != snapshot.split_id)) {
      return false;
    }
  }
  if (tab_strip_model->ContainsSplit(snapshot.split_id)) {
    const split_tabs::SplitTabData* const current_split =
        tab_strip_model->GetSplitData(snapshot.split_id);
    if (!current_split) {
      return false;
    }
    for (tabs::TabInterface* member : current_split->ListTabs()) {
      if (!member || std::ranges::find(snapshot.member_handles,
                                       member->GetHandle().raw_value()) ==
                         snapshot.member_handles.end()) {
        return false;
      }
    }
    tab_strip_model->RemoveSplit(snapshot.split_id);
  }

  // RemoveSplit completes a model transaction and may synchronously notify
  // observers. Never reuse pointers or indices captured before it.
  std::vector<int> indices;
  indices.reserve(snapshot.member_handles.size());
  for (int handle : snapshot.member_handles) {
    tabs::TabInterface* const member = find_member(handle);
    const int index = member ? tab_strip_model->GetIndexOfTab(member) : -1;
    if (!member || index < 0 || member->GetSplit().has_value()) {
      return false;
    }
    indices.push_back(index);
  }
  std::ranges::sort(indices);
  if (std::ranges::adjacent_find(indices) != indices.end()) {
    return false;
  }
  tab_strip_model->RestoreSplit(snapshot.split_id, indices,
                                snapshot.visual_data);
  if (!tab_strip_model->ContainsSplit(snapshot.split_id)) {
    return false;
  }
  for (size_t index = 0; index < snapshot.member_handles.size(); ++index) {
    const split_tabs::SplitTabData* const split_data =
        tab_strip_model->GetSplitData(snapshot.split_id);
    if (!split_data) {
      return false;
    }
    const std::vector<tabs::TabInterface*> current = split_data->ListTabs();
    if (current.size() != snapshot.member_handles.size() || !current[index]) {
      return false;
    }
    if (current[index]->GetHandle().raw_value() ==
        snapshot.member_handles[index]) {
      continue;
    }
    tabs::TabInterface* const desired =
        find_member(snapshot.member_handles[index]);
    if (!desired ||
        !tab_strip_model->ReorderTabInSplit(desired, current[index])) {
      return false;
    }
  }
  const split_tabs::SplitTabData* const restored =
      tab_strip_model->GetSplitData(snapshot.split_id);
  if (!restored || !restored->visual_data() ||
      *restored->visual_data() != snapshot.visual_data) {
    return false;
  }
  const std::vector<tabs::TabInterface*> restored_members =
      restored->ListTabs();
  if (restored_members.size() != snapshot.member_handles.size()) {
    return false;
  }
  for (size_t index = 0; index < restored_members.size(); ++index) {
    if (!restored_members[index] ||
        restored_members[index]->GetHandle().raw_value() !=
            snapshot.member_handles[index]) {
      return false;
    }
  }
  return true;
}

bool CanExtractTabFromSplitPreservingRemainder(TabStripModel* tab_strip_model,
                                               tabs::TabInterface* source) {
  if (!tab_strip_model || !source ||
      tab_strip_model->GetIndexOfTab(source) < 0 ||
      !source->GetSplit().has_value()) {
    return false;
  }
  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(*source->GetSplit());
  if (!split_data || !split_data->visual_data()) {
    return false;
  }
  const std::vector<tabs::TabInterface*> panes = split_data->ListTabs();
  if (panes.size() < 2u || panes.size() > tabs::SplitTabCollection::kMaxTabs ||
      std::ranges::find(panes, source) == panes.end()) {
    return false;
  }
  return std::ranges::all_of(
      panes, [tab_strip_model](tabs::TabInterface* pane) {
        return pane && tab_strip_model->GetIndexOfTab(pane) >= 0;
      });
}

bool ExtractTabFromSplitPreservingRemainder(TabStripModel* tab_strip_model,
                                            tabs::TabInterface* source) {
  if (!CanExtractTabFromSplitPreservingRemainder(tab_strip_model, source)) {
    return false;
  }

  const split_tabs::SplitTabId split_id = *source->GetSplit();
  const split_tabs::SplitTabData* split_data =
      tab_strip_model->GetSplitData(split_id);
  if (!split_data || !split_data->visual_data()) {
    return false;
  }
  const std::vector<tabs::TabInterface*> panes = split_data->ListTabs();
  if (panes.size() < 2u || panes.size() > tabs::SplitTabCollection::kMaxTabs ||
      std::ranges::find(panes, source) == panes.end()) {
    return false;
  }

  const split_tabs::SplitTabVisualData previous_visual_data =
      *split_data->visual_data();
  std::vector<tabs::TabInterface*> remaining;
  remaining.reserve(panes.size() - 1u);
  std::vector<int> remaining_indices;
  remaining_indices.reserve(panes.size() - 1u);
  for (tabs::TabInterface* pane : panes) {
    const int pane_index = pane ? tab_strip_model->GetIndexOfTab(pane) : -1;
    if (pane_index < 0) {
      return false;
    }
    if (pane != source) {
      remaining.push_back(pane);
      remaining_indices.push_back(pane_index);
    }
  }
  std::ranges::sort(remaining_indices);

  // Complete every fallible lookup before the first mutation. Both operations
  // below are synchronous TabStripModel membership mutations with hard input
  // contracts, so returning false can never expose a partially updated split.
  tab_strip_model->RemoveSplit(split_id);
  if (remaining.size() >= 2u) {
    tab_strip_model->RestoreSplit(
        split_id, remaining_indices,
        VisualDataForRemainingPanes(remaining.size(), previous_visual_data));
  }

  CHECK(!source->GetSplit().has_value());
  if (remaining.size() < 2u) {
    CHECK(remaining.empty() || !remaining.front()->GetSplit().has_value());
  } else {
    const bool remainder_restored =
        std::ranges::all_of(remaining, [split_id](tabs::TabInterface* pane) {
          const std::optional<split_tabs::SplitTabId> pane_split =
              pane->GetSplit();
          return pane_split.has_value() && *pane_split == split_id;
        });
    CHECK(remainder_restored);
  }
  return true;
}

bool PlacePaneAtDropZone(TabStripModel* tab_strip_model,
                         tabs::TabInterface* source,
                         tabs::TabInterface* target,
                         split_drop::DropZone zone) {
  if (!tab_strip_model || !source || !target || source == target ||
      !target->GetSplit().has_value() ||
      tab_strip_model->GetIndexOfTab(source) < 0 ||
      tab_strip_model->GetIndexOfTab(target) < 0) {
    return false;
  }
  const split_tabs::SplitTabId split_id = *target->GetSplit();
  if (!tab_strip_model->ContainsSplit(split_id)) {
    return false;
  }
  const split_tabs::SplitTabData* const split_data =
      tab_strip_model->GetSplitData(split_id);
  if (!split_data || !split_data->visual_data()) {
    return false;
  }
  const std::vector<int> original_handles =
      SplitPaneHandles(tab_strip_model, split_id);
  if (original_handles.size() < 2u ||
      original_handles.size() > tabs::SplitTabCollection::kMaxTabs) {
    return false;
  }
  const int source_handle = source->GetHandle().raw_value();
  const int target_handle = target->GetHandle().raw_value();
  const int source_index = tab_strip_model->GetIndexOfTab(source);
  const int target_index = tab_strip_model->GetIndexOfTab(target);
  if (source_index < 0 || target_index < 0) {
    return false;
  }
  // A tab from another split keeps the content-drag gesture. Pulling it out
  // here would dissolve that group as a side effect of a tab-strip drop.
  const bool source_was_member =
      source->GetSplit() == std::optional(split_id);
  if (!source_was_member &&
      (source->GetSplit().has_value() ||
       original_handles.size() >= tabs::SplitTabCollection::kMaxTabs)) {
    return false;
  }
  const split_tabs::SplitTabVisualData original_visual_data =
      *split_data->visual_data();
  tabs::TabInterface* const original_active =
      tab_strip_model->GetActiveTab();
  const int original_active_handle =
      original_active ? original_active->GetHandle().raw_value() : -1;
  std::vector<int> original_tab_order;
  original_tab_order.reserve(tab_strip_model->count());
  for (tabs::TabInterface* tab : *tab_strip_model) {
    if (!tab) {
      return false;
    }
    original_tab_order.push_back(tab->GetHandle().raw_value());
  }

  // Restores the complete prior state after a failure that happened after the
  // first mutation. Handle-based and idempotent so a reentrant observer that
  // already restored part of the model cannot make it worse.
  const auto restore = [&]() {
    if (!source_was_member) {
      tabs::TabInterface* const added =
          FindTabByHandle(tab_strip_model, source_handle);
      if (added && added->GetSplit() == std::optional(split_id)) {
        if (!ExtractTabFromSplitPreservingRemainder(tab_strip_model, added)) {
          LOG(ERROR) << "Pane drop failed and its split rollback was "
                        "incomplete";
        }
      }
    }
    if (tab_strip_model->ContainsSplit(split_id)) {
      std::vector<int> remaining_handles;
      for (int handle : original_handles) {
        tabs::TabInterface* const pane =
            FindTabByHandle(tab_strip_model, handle);
        if (pane && pane->GetSplit() == std::optional(split_id)) {
          remaining_handles.push_back(handle);
        }
      }
      if (remaining_handles.size() >= 2u &&
          remaining_handles.size() <= tabs::SplitTabCollection::kMaxTabs) {
        std::ignore = ReorderSplitPanesTo(tab_strip_model, split_id,
                                          remaining_handles);
      }
      if (tab_strip_model->ContainsSplit(split_id)) {
        tab_strip_model->UpdateSplitLayout(
            split_id, original_visual_data.split_layout());
        tab_strip_model->UpdateSplitArrangement(
            split_id, original_visual_data.arrangement());
        // Layout presets balance the ratios; a rollback must also restore the
        // user's exact divider positions, not only the orientation.
        tab_strip_model->UpdateSplitRatio(
            split_id, 0, original_visual_data.split_ratio(),
            /*is_intermediate=*/false);
        if (original_handles.size() >= 3u) {
          tab_strip_model->UpdateSplitRatio(
              split_id, 1, original_visual_data.secondary_split_ratio(),
              /*is_intermediate=*/false);
        }
      }
    }
    for (size_t desired_index = 0; desired_index < original_tab_order.size();
         ++desired_index) {
      tabs::TabInterface* const tab =
          FindTabByHandle(tab_strip_model, original_tab_order[desired_index]);
      const int current_index =
          tab ? tab_strip_model->GetIndexOfTab(tab) : -1;
      if (!tab || current_index < 0) {
        break;
      }
      if (current_index != static_cast<int>(desired_index)) {
        tab_strip_model->MoveWebContentsAt(
            current_index, static_cast<int>(desired_index),
            /*select_after_move=*/false);
      }
    }
    if (original_active_handle >= 0) {
      tabs::TabInterface* const active =
          FindTabByHandle(tab_strip_model, original_active_handle);
      if (active && tab_strip_model->GetActiveTab() != active) {
        tab_strip_model->ActivateTab(active);
      }
    }
  };

  const std::optional<split_drop::PaneDropPlan> plan =
      split_drop::PlanPaneDrop(original_handles, source_handle, target_handle,
                               zone, original_visual_data.split_layout(),
                               source_was_member);
  if (!plan.has_value()) {
    return false;
  }

  if (!source_was_member) {
    if (!tab_strip_model
             ->CreateOrAddToSplitFromDrop(
                 source_index, target_index,
                 split_tabs::SplitTabArrangement::kLinear)
             .has_value()) {
      // Nothing was added; no rollback is needed.
      return false;
    }
  }

  if (!ReorderSplitPanesTo(tab_strip_model, split_id, plan->order)) {
    restore();
    return false;
  }
  if (!tab_strip_model->ContainsSplit(split_id)) {
    restore();
    return false;
  }
  // Ordering is the only fallible step above. The visual update below is the
  // same bounded layout/arrangement write every preset and content drop uses.
  tab_strip_model->UpdateSplitLayout(split_id, plan->layout);
  tab_strip_model->UpdateSplitArrangement(split_id, plan->arrangement);

  const split_tabs::SplitTabData* const final_split =
      tab_strip_model->GetSplitData(split_id);
  const bool applied =
      final_split && final_split->visual_data() &&
      final_split->visual_data()->split_layout() == plan->layout &&
      final_split->visual_data()->arrangement() == plan->arrangement &&
      SplitPaneHandles(tab_strip_model, split_id) == plan->order;
  if (!applied) {
    restore();
    return false;
  }

  // The dropped tab becomes the active pane, exactly like a content drop.
  tabs::TabInterface* const placed =
      FindTabByHandle(tab_strip_model, source_handle);
  const int placed_index =
      placed ? tab_strip_model->GetIndexOfTab(placed) : -1;
  if (placed_index >= 0) {
    tab_strip_model->ActivateTabAt(placed_index);
  }
  return true;
}

}  // namespace ahoi::sidebar
