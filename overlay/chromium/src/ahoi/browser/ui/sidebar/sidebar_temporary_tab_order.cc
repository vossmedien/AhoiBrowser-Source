// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_order.h"

#include <algorithm>
#include <numeric>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ahoi::sidebar {

TemporaryRowOrderEntry::TemporaryRowOrderEntry() = default;

TemporaryRowOrderEntry::TemporaryRowOrderEntry(
    std::optional<base::Uuid> id,
    std::optional<int> handle)
    : node_id(std::move(id)), runtime_handle(handle) {}

TemporaryRowOrderEntry::TemporaryRowOrderEntry(const TemporaryRowOrderEntry&) =
    default;
TemporaryRowOrderEntry& TemporaryRowOrderEntry::operator=(
    const TemporaryRowOrderEntry&) = default;
TemporaryRowOrderEntry::TemporaryRowOrderEntry(
    TemporaryRowOrderEntry&&) noexcept = default;
TemporaryRowOrderEntry& TemporaryRowOrderEntry::operator=(
    TemporaryRowOrderEntry&&) noexcept = default;
TemporaryRowOrderEntry::~TemporaryRowOrderEntry() = default;

TemporaryRowOrderEntry TemporaryRowOrderEntry::FromNodeId(base::Uuid node_id) {
  return TemporaryRowOrderEntry(std::move(node_id), std::nullopt);
}

TemporaryRowOrderEntry TemporaryRowOrderEntry::FromRuntimeHandle(
    int runtime_handle) {
  return TemporaryRowOrderEntry(std::nullopt, runtime_handle);
}

LiveTemporaryRowUnit::LiveTemporaryRowUnit() = default;

LiveTemporaryRowUnit::LiveTemporaryRowUnit(
    std::vector<TemporaryRowOrderEntry> unit_members,
    int first_index,
    int last_index,
    bool is_pinned)
    : members(std::move(unit_members)),
      first_tab_strip_index(first_index),
      last_tab_strip_index(last_index),
      pinned(is_pinned) {}

LiveTemporaryRowUnit::LiveTemporaryRowUnit(const LiveTemporaryRowUnit&) =
    default;
LiveTemporaryRowUnit& LiveTemporaryRowUnit::operator=(
    const LiveTemporaryRowUnit&) = default;
LiveTemporaryRowUnit::LiveTemporaryRowUnit(LiveTemporaryRowUnit&&) noexcept =
    default;
LiveTemporaryRowUnit& LiveTemporaryRowUnit::operator=(
    LiveTemporaryRowUnit&&) noexcept = default;
LiveTemporaryRowUnit::~LiveTemporaryRowUnit() = default;

namespace {

struct IndexLookupMaps {
  std::unordered_map<base::Uuid, size_t, base::UuidHash> by_node_id;
  std::unordered_map<int, size_t> by_runtime_handle;
};

IndexLookupMaps BuildLiveIndexMaps(
    const std::vector<LiveTemporaryRowUnit>& live_units,
    bool skip_pinned,
    bool require_valid_strip_index) {
  IndexLookupMaps maps;
  for (size_t index = 0; index < live_units.size(); ++index) {
    const LiveTemporaryRowUnit& unit = live_units[index];
    if (skip_pinned && unit.pinned) {
      continue;
    }
    if (require_valid_strip_index &&
        (unit.first_tab_strip_index < 0 ||
         unit.last_tab_strip_index < unit.first_tab_strip_index)) {
      continue;
    }
    for (const TemporaryRowOrderEntry& member : unit.members) {
      if (member.node_id && member.node_id->is_valid()) {
        maps.by_node_id.try_emplace(*member.node_id, index);
      }
      if (member.runtime_handle.has_value()) {
        maps.by_runtime_handle.try_emplace(*member.runtime_handle, index);
      }
    }
  }
  return maps;
}

std::optional<size_t> ResolveEntryIndex(const TemporaryRowOrderEntry& entry,
                                        const IndexLookupMaps& maps) {
  if (entry.node_id && entry.node_id->is_valid()) {
    if (const auto it = maps.by_node_id.find(*entry.node_id);
        it != maps.by_node_id.end()) {
      return it->second;
    }
  }
  if (entry.runtime_handle.has_value()) {
    if (const auto it = maps.by_runtime_handle.find(*entry.runtime_handle);
        it != maps.by_runtime_handle.end()) {
      return it->second;
    }
  }
  return std::nullopt;
}

std::optional<size_t> FindMinIndexAfter(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    size_t pos,
    const IndexLookupMaps& maps) {
  std::optional<size_t> min_index;
  for (size_t q = pos + 1; q < previous_order.size(); ++q) {
    if (const std::optional<size_t> found =
            ResolveEntryIndex(previous_order[q], maps)) {
      min_index = min_index ? std::min(*min_index, *found) : *found;
    }
  }
  return min_index;
}

std::optional<size_t> FindMaxIndexBefore(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    size_t pos,
    const IndexLookupMaps& maps) {
  std::optional<size_t> max_index;
  for (size_t q = 0; q < pos; ++q) {
    if (const std::optional<size_t> found =
            ResolveEntryIndex(previous_order[q], maps)) {
      max_index = max_index ? std::max(*max_index, *found) : *found;
    }
  }
  return max_index;
}

size_t FirstUnpinnedLiveIndex(
    const std::vector<LiveTemporaryRowUnit>& live_units) {
  size_t index = 0;
  while (index < live_units.size() && live_units[index].pinned) {
    ++index;
  }
  return index;
}

std::unordered_map<base::Uuid, size_t, base::UuidHash> BuildCanonicalRanks(
    const std::vector<base::Uuid>& canonical_node_ids) {
  std::unordered_map<base::Uuid, size_t, base::UuidHash> ranks;
  ranks.reserve(canonical_node_ids.size());
  for (const base::Uuid& id : canonical_node_ids) {
    if (id.is_valid()) {
      ranks.try_emplace(id, ranks.size());
    }
  }
  return ranks;
}

std::optional<size_t> CanonicalRankForEntry(
    const TemporaryRowOrderEntry& entry,
    const std::unordered_map<base::Uuid, size_t, base::UuidHash>& ranks) {
  if (!entry.node_id || !entry.node_id->is_valid()) {
    return std::nullopt;
  }
  const auto found = ranks.find(*entry.node_id);
  return found == ranks.end() ? std::nullopt
                              : std::make_optional(found->second);
}

std::optional<size_t> CanonicalRankForUnit(
    const LiveTemporaryRowUnit& unit,
    const std::unordered_map<base::Uuid, size_t, base::UuidHash>& ranks) {
  std::optional<size_t> rank;
  for (const TemporaryRowOrderEntry& entry : unit.members) {
    const std::optional<size_t> entry_rank = CanonicalRankForEntry(entry, ranks);
    if (entry_rank && (!rank || *entry_rank < *rank)) {
      rank = entry_rank;
    }
  }
  return rank;
}

}  // namespace

std::vector<base::Uuid> OrderRemoteTemporaryTabsByCanonicalTree(
    const std::vector<base::Uuid>& remote_ids,
    const std::vector<base::Uuid>& canonical_node_ids) {
  std::unordered_set<base::Uuid, base::UuidHash> remote_set;
  remote_set.reserve(remote_ids.size());
  for (const base::Uuid& id : remote_ids) {
    if (id.is_valid()) {
      remote_set.insert(id);
    }
  }

  std::vector<base::Uuid> ordered;
  ordered.reserve(remote_set.size());
  std::unordered_set<base::Uuid, base::UuidHash> emitted;
  emitted.reserve(remote_set.size());
  for (const base::Uuid& id : canonical_node_ids) {
    if (remote_set.contains(id) && emitted.insert(id).second) {
      ordered.push_back(id);
    }
  }
  // A projection can lag a presence record. Retain these rows in the input
  // order until its canonical tree node arrives.
  for (const base::Uuid& id : remote_ids) {
    if (id.is_valid() && emitted.insert(id).second) {
      ordered.push_back(id);
    }
  }
  return ordered;
}

void OrderLiveTemporaryUnitsByCanonicalTree(
    std::vector<LiveTemporaryRowUnit>* units,
    const std::vector<base::Uuid>& canonical_node_ids) {
  if (!units) {
    return;
  }
  const std::vector<size_t> order =
      CanonicalLiveTemporaryUnitOrder(*units, canonical_node_ids);
  std::vector<LiveTemporaryRowUnit> ordered;
  ordered.reserve(units->size());
  for (size_t index : order) {
    ordered.push_back(std::move((*units)[index]));
  }
  *units = std::move(ordered);
}

std::vector<size_t> CanonicalLiveTemporaryUnitOrder(
    const std::vector<LiveTemporaryRowUnit>& units,
    const std::vector<base::Uuid>& canonical_node_ids) {
  std::vector<size_t> order(units.size());
  std::iota(order.begin(), order.end(), 0u);
  if (canonical_node_ids.empty()) {
    return order;
  }
  const auto ranks = BuildCanonicalRanks(canonical_node_ids);
  std::ranges::stable_sort(order, [&](size_t left_index, size_t right_index) {
    const LiveTemporaryRowUnit& left = units[left_index];
    const LiveTemporaryRowUnit& right = units[right_index];
    if (left.pinned != right.pinned) {
      return left.pinned;
    }
    const std::optional<size_t> left_rank = CanonicalRankForUnit(left, ranks);
    const std::optional<size_t> right_rank = CanonicalRankForUnit(right, ranks);
    if (!left_rank || !right_rank) {
      return left_rank.has_value() && !right_rank.has_value();
    }
    return *left_rank < *right_rank;
  });
  return order;
}

std::vector<TemporaryRowOrderEntry> OrderTemporaryRowsByCanonicalTree(
    const std::vector<TemporaryRowOrderEntry>& rows,
    const std::vector<base::Uuid>& canonical_node_ids) {
  std::vector<TemporaryRowOrderEntry> ordered = rows;
  if (canonical_node_ids.empty()) {
    return ordered;
  }
  const auto ranks = BuildCanonicalRanks(canonical_node_ids);
  std::ranges::stable_sort(ordered, [&](const TemporaryRowOrderEntry& left,
                                        const TemporaryRowOrderEntry& right) {
    const std::optional<size_t> left_rank = CanonicalRankForEntry(left, ranks);
    const std::optional<size_t> right_rank = CanonicalRankForEntry(right, ranks);
    if (!left_rank || !right_rank) {
      return left_rank.has_value() && !right_rank.has_value();
    }
    return *left_rank < *right_rank;
  });
  return ordered;
}

std::vector<TemporaryRowOrderEntry> BuildCanonicalTemporaryRowAnchors(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<base::Uuid>& canonical_node_ids) {
  std::vector<TemporaryRowOrderEntry> anchors = previous_order;
  std::unordered_set<base::Uuid, base::UuidHash> known_ids;
  for (const TemporaryRowOrderEntry& entry : anchors) {
    if (entry.node_id && entry.node_id->is_valid()) {
      known_ids.insert(*entry.node_id);
    }
  }
  for (const base::Uuid& id : canonical_node_ids) {
    if (id.is_valid() && known_ids.insert(id).second) {
      anchors.push_back(TemporaryRowOrderEntry::FromNodeId(id));
    }
  }
  return OrderTemporaryRowsByCanonicalTree(anchors, canonical_node_ids);
}

std::vector<std::vector<size_t>> FindRemoteTemporarySplitRows(
    const std::vector<base::Uuid>& remote_ids,
    const std::vector<std::vector<base::Uuid>>& split_member_ids) {
  std::vector<std::vector<size_t>> splits;
  std::unordered_set<size_t> claimed;
  for (const std::vector<base::Uuid>& members : split_member_ids) {
    std::vector<size_t> panes;
    for (const base::Uuid& member : members) {
      const auto row = std::ranges::find(remote_ids, member);
      const size_t index = static_cast<size_t>(row - remote_ids.begin());
      if (row == remote_ids.end() || claimed.contains(index) ||
          std::ranges::find(panes, index) != panes.end()) {
        panes.clear();
        break;
      }
      panes.push_back(index);
    }
    if (panes.size() < 2u) {
      continue;
    }
    claimed.insert(panes.begin(), panes.end());
    splits.push_back(std::move(panes));
  }
  return splits;
}

std::vector<MergedTemporaryRowRef> MergeTemporarySidebarRows(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids) {
  std::unordered_map<base::Uuid, size_t, base::UuidHash> previous_pos_by_id;
  for (size_t pos = 0; pos < previous_order.size(); ++pos) {
    if (previous_order[pos].node_id && previous_order[pos].node_id->is_valid()) {
      previous_pos_by_id.try_emplace(*previous_order[pos].node_id, pos);
    }
  }
  const size_t first_unpinned = FirstUnpinnedLiveIndex(live_units);
  const IndexLookupMaps live_maps = BuildLiveIndexMaps(
      live_units, /*skip_pinned=*/true, /*require_valid_strip_index=*/false);

  std::vector<size_t> new_remotes;
  struct KnownRemote {
    size_t remote_index = 0;
    size_t previous_pos = 0;
  };
  std::vector<KnownRemote> known_remotes;
  for (size_t r = 0; r < remote_ids.size(); ++r) {
    if (remote_ids[r].is_valid()) {
      if (const auto it = previous_pos_by_id.find(remote_ids[r]);
          it != previous_pos_by_id.end()) {
        known_remotes.push_back(
            {.remote_index = r, .previous_pos = it->second});
        continue;
      }
    }
    new_remotes.push_back(r);
  }
  std::ranges::sort(known_remotes, [](const KnownRemote& a,
                                      const KnownRemote& b) {
    if (a.previous_pos != b.previous_pos) {
      return a.previous_pos < b.previous_pos;
    }
    return a.remote_index < b.remote_index;
  });

  std::vector<std::vector<size_t>> buckets(live_units.size() + 1u);
  for (const KnownRemote& remote : known_remotes) {
    size_t bucket = first_unpinned;
    if (const std::optional<size_t> min_after =
            FindMinIndexAfter(previous_order, remote.previous_pos, live_maps)) {
      bucket = std::max(*min_after, first_unpinned);
    } else if (const std::optional<size_t> max_before = FindMaxIndexBefore(
                   previous_order, remote.previous_pos, live_maps)) {
      bucket = std::max(*max_before + 1u, first_unpinned);
    }
    buckets[bucket].push_back(remote.remote_index);
  }

  std::vector<MergedTemporaryRowRef> merged;
  merged.reserve(live_units.size() + remote_ids.size());
  for (size_t live_index = 0; live_index < live_units.size(); ++live_index) {
    if (live_index == first_unpinned) {
      for (size_t remote_index : new_remotes) {
        merged.push_back({MergedTemporaryRowRef::Kind::kRemote, remote_index});
      }
    }
    for (size_t remote_index : buckets[live_index]) {
      merged.push_back({MergedTemporaryRowRef::Kind::kRemote, remote_index});
    }
    merged.push_back({MergedTemporaryRowRef::Kind::kLive, live_index});
  }
  if (first_unpinned == live_units.size()) {
    for (size_t remote_index : new_remotes) {
      merged.push_back({MergedTemporaryRowRef::Kind::kRemote, remote_index});
    }
  }
  for (size_t remote_index : buckets[live_units.size()]) {
    merged.push_back({MergedTemporaryRowRef::Kind::kRemote, remote_index});
  }
  return merged;
}

std::vector<TemporaryRowOrderEntry> BuildRetainedTemporaryRowOrder(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<MergedTemporaryRowRef>& merged,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids,
    base::FunctionRef<bool(const base::Uuid&)> should_retain_absent_node_id) {
  std::vector<TemporaryRowOrderEntry> visible;
  visible.reserve(merged.size());
  std::unordered_set<base::Uuid, base::UuidHash> visible_node_ids;
  std::unordered_set<int> visible_runtime_handles;
  // Anchors exclude pinned units, matching MergeTemporarySidebarRows so pinning
  // a live tab during a transient flicker never pulls an unpinned remote row
  // ahead of earlier unpinned local tabs.
  IndexLookupMaps unpinned_anchor_maps;
  size_t first_unpinned_visible = 0;
  bool seen_unpinned = false;

  for (const MergedTemporaryRowRef& ref : merged) {
    if (ref.kind == MergedTemporaryRowRef::Kind::kRemote) {
      seen_unpinned = true;
      if (ref.index < remote_ids.size() && remote_ids[ref.index].is_valid()) {
        const size_t pos = visible.size();
        visible_node_ids.insert(remote_ids[ref.index]);
        unpinned_anchor_maps.by_node_id.try_emplace(remote_ids[ref.index], pos);
        visible.push_back(
            TemporaryRowOrderEntry::FromNodeId(remote_ids[ref.index]));
      }
      continue;
    }
    if (ref.index >= live_units.size()) {
      continue;
    }
    const LiveTemporaryRowUnit& unit = live_units[ref.index];
    if (!unit.pinned) {
      seen_unpinned = true;
    }
    for (const TemporaryRowOrderEntry& member : unit.members) {
      const bool valid_node = member.node_id && member.node_id->is_valid();
      if (!valid_node && !member.runtime_handle.has_value()) {
        continue;
      }
      const size_t pos = visible.size();
      if (!seen_unpinned) {
        first_unpinned_visible = pos + 1u;
      }
      if (valid_node) {
        visible_node_ids.insert(*member.node_id);
        if (!unit.pinned) {
          unpinned_anchor_maps.by_node_id.try_emplace(*member.node_id, pos);
        }
      }
      if (member.runtime_handle.has_value()) {
        visible_runtime_handles.insert(*member.runtime_handle);
        if (!unit.pinned) {
          unpinned_anchor_maps.by_runtime_handle.try_emplace(
              *member.runtime_handle, pos);
        }
      }
      visible.emplace_back(
          valid_node ? member.node_id : std::nullopt, member.runtime_handle);
    }
  }

  std::vector<std::vector<base::Uuid>> retained_buckets(visible.size() + 1u);
  std::unordered_set<base::Uuid, base::UuidHash> seen_retained;
  for (size_t pos = 0; pos < previous_order.size(); ++pos) {
    const TemporaryRowOrderEntry& entry = previous_order[pos];
    if (!entry.node_id || !entry.node_id->is_valid() ||
        visible_node_ids.contains(*entry.node_id) ||
        (entry.runtime_handle.has_value() &&
         visible_runtime_handles.contains(*entry.runtime_handle)) ||
        !seen_retained.insert(*entry.node_id).second ||
        !should_retain_absent_node_id(*entry.node_id)) {
      continue;
    }
    size_t bucket = first_unpinned_visible;
    if (const std::optional<size_t> min_after =
            FindMinIndexAfter(previous_order, pos, unpinned_anchor_maps)) {
      bucket = std::max(*min_after, first_unpinned_visible);
    } else if (const std::optional<size_t> max_before = FindMaxIndexBefore(
                   previous_order, pos, unpinned_anchor_maps)) {
      bucket = std::max(*max_before + 1u, first_unpinned_visible);
    }
    retained_buckets[bucket].push_back(*entry.node_id);
  }

  std::vector<TemporaryRowOrderEntry> retained;
  retained.reserve(visible.size() + seen_retained.size());
  for (size_t pos = 0; pos < visible.size(); ++pos) {
    for (const base::Uuid& node_id : retained_buckets[pos]) {
      retained.push_back(TemporaryRowOrderEntry::FromNodeId(node_id));
    }
    retained.push_back(std::move(visible[pos]));
  }
  for (const base::Uuid& node_id : retained_buckets[visible.size()]) {
    retained.push_back(TemporaryRowOrderEntry::FromNodeId(node_id));
  }
  return retained;
}

int ComputeRemoteTabInsertIndex(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const base::Uuid& target_node_id,
    int fallback_index,
    int first_non_pinned_index) {
  int candidate = fallback_index;
  if (target_node_id.is_valid()) {
    const auto target_it = std::ranges::find_if(
        previous_order, [&](const TemporaryRowOrderEntry& entry) {
          return entry.node_id == target_node_id;
        });
    if (target_it != previous_order.end()) {
      const size_t pos =
          static_cast<size_t>(target_it - previous_order.begin());
      const IndexLookupMaps live_maps = BuildLiveIndexMaps(
          live_units, /*skip_pinned=*/true, /*require_valid_strip_index=*/true);
      if (const std::optional<size_t> min_after =
              FindMinIndexAfter(previous_order, pos, live_maps)) {
        candidate = live_units[*min_after].first_tab_strip_index;
      } else if (const std::optional<size_t> max_before =
                     FindMaxIndexBefore(previous_order, pos, live_maps)) {
        candidate = live_units[*max_before].last_tab_strip_index + 1;
      }
    }
  }
  if (candidate >= 0 && first_non_pinned_index > 0) {
    return std::max(candidate, first_non_pinned_index);
  }
  return candidate;
}

}  // namespace ahoi::sidebar
