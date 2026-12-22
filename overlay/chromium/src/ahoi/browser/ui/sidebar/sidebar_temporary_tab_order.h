// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_ORDER_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_ORDER_H_

#include <cstddef>
#include <optional>
#include <vector>

#include "base/functional/function_ref.h"
#include "base/uuid.h"

namespace ahoi::sidebar {

// Stable identity for one temporary-tab row across remote-to-live and
// unbound-to-bound transitions. Remote rows carry `node_id`; live rows always
// carry `runtime_handle` and also carry `node_id` once bound in SessionBridge.
struct TemporaryRowOrderEntry {
  TemporaryRowOrderEntry();
  TemporaryRowOrderEntry(std::optional<base::Uuid> node_id,
                         std::optional<int> runtime_handle);
  TemporaryRowOrderEntry(const TemporaryRowOrderEntry&);
  TemporaryRowOrderEntry& operator=(const TemporaryRowOrderEntry&);
  TemporaryRowOrderEntry(TemporaryRowOrderEntry&&) noexcept;
  TemporaryRowOrderEntry& operator=(TemporaryRowOrderEntry&&) noexcept;
  ~TemporaryRowOrderEntry();

  static TemporaryRowOrderEntry FromNodeId(base::Uuid node_id);
  static TemporaryRowOrderEntry FromRuntimeHandle(int runtime_handle);

  bool operator==(const TemporaryRowOrderEntry&) const = default;

  std::optional<base::Uuid> node_id;
  std::optional<int> runtime_handle;
};

// One rendered live unit in the sidebar temporary section (a single open tab,
// a composite split row, or a native tab group) in TabStripModel order.
struct LiveTemporaryRowUnit {
  LiveTemporaryRowUnit();
  LiveTemporaryRowUnit(std::vector<TemporaryRowOrderEntry> members,
                       int first_tab_strip_index,
                       int last_tab_strip_index,
                       bool pinned = false);
  LiveTemporaryRowUnit(const LiveTemporaryRowUnit&);
  LiveTemporaryRowUnit& operator=(const LiveTemporaryRowUnit&);
  LiveTemporaryRowUnit(LiveTemporaryRowUnit&&) noexcept;
  LiveTemporaryRowUnit& operator=(LiveTemporaryRowUnit&&) noexcept;
  ~LiveTemporaryRowUnit();

  std::vector<TemporaryRowOrderEntry> members;
  int first_tab_strip_index = -1;
  int last_tab_strip_index = -1;
  bool pinned = false;
};

struct MergedTemporaryRowRef {
  enum class Kind {
    kLive,
    kRemote,
  };

  Kind kind = Kind::kLive;
  size_t index = 0;

  bool operator==(const MergedTemporaryRowRef&) const = default;
};

// Returns the remote temporary IDs in the shared tree's canonical row order.
// `canonical_node_ids` is the flattened TabTree projection, already ordered by
// synchronised sort keys. IDs which are not currently in that projection keep
// their input order at the end so a partial projection cannot hide a row.
std::vector<base::Uuid> OrderRemoteTemporaryTabsByCanonicalTree(
    const std::vector<base::Uuid>& remote_ids,
    const std::vector<base::Uuid>& canonical_node_ids);

// Reorders the local transient presentation and its retained anchors to the
// synchronised tree order. Pinned Chromium tabs stay ahead of the unpinned
// temporary region and IDs absent from a partial projection retain their
// relative order at the end.
void OrderLiveTemporaryUnitsByCanonicalTree(
    std::vector<LiveTemporaryRowUnit>* units,
    const std::vector<base::Uuid>& canonical_node_ids);
std::vector<size_t> CanonicalLiveTemporaryUnitOrder(
    const std::vector<LiveTemporaryRowUnit>& units,
    const std::vector<base::Uuid>& canonical_node_ids);
std::vector<TemporaryRowOrderEntry> OrderTemporaryRowsByCanonicalTree(
    const std::vector<TemporaryRowOrderEntry>& rows,
    const std::vector<base::Uuid>& canonical_node_ids);
std::vector<TemporaryRowOrderEntry> BuildCanonicalTemporaryRowAnchors(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<base::Uuid>& canonical_node_ids);

// Finds the splits whose panes are all unopened rows of `remote_ids`, e.g. a
// split that is open on another device. Each result lists the indices of its
// panes in `remote_ids` in pane order. A split with a missing, repeated or
// already grouped pane is left out, so its rows stay separate.
std::vector<std::vector<size_t>> FindRemoteTemporarySplitRows(
    const std::vector<base::Uuid>& remote_ids,
    const std::vector<std::vector<base::Uuid>>& split_member_ids);

// Merges live temporary units (preserving strict TabStripModel order) and
// unopened remote temporary tabs into one stable visual sequence. Opening a
// remote tab keeps it at its prior position relative to surrounding remote and
// local tabs instead of jumping below all remaining remote rows. Pinned live
// units remain ahead of unpinned remote rows to match TabStripModel invariants.
std::vector<MergedTemporaryRowRef> MergeTemporarySidebarRows(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids);

// Builds the persisted per-workspace order after a refresh, retaining any
// transiently absent remote `node_id`s from `previous_order` for which
// `should_retain_absent_node_id` returns true so sync/provenance flickers do
// not drop a remote row's anchor and jump it to the top on the next frame.
std::vector<TemporaryRowOrderEntry> BuildRetainedTemporaryRowOrder(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<MergedTemporaryRowRef>& merged,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids,
    base::FunctionRef<bool(const base::Uuid&)> should_retain_absent_node_id);

// Computes the TabStripModel insertion index for materializing `target_node_id`
// in place without splitting an existing split or native tab group or asking
// for an index ahead of `first_non_pinned_index`.
int ComputeRemoteTabInsertIndex(
    const std::vector<TemporaryRowOrderEntry>& previous_order,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const base::Uuid& target_node_id,
    int fallback_index,
    int first_non_pinned_index = 0);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TEMPORARY_TAB_ORDER_H_
