// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_temporary_tab_order.h"

#include <optional>
#include <set>
#include <vector>

#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {
namespace {

base::Uuid Id() {
  return base::Uuid::GenerateRandomV4();
}

TemporaryRowOrderEntry NodeEntry(const base::Uuid& id) {
  return TemporaryRowOrderEntry::FromNodeId(id);
}

TemporaryRowOrderEntry BoundEntry(const base::Uuid& id, int handle) {
  return TemporaryRowOrderEntry(id, handle);
}

TemporaryRowOrderEntry UnboundEntry(int handle) {
  return TemporaryRowOrderEntry::FromRuntimeHandle(handle);
}

std::vector<TemporaryRowOrderEntry> MaterializedEntries(
    const std::vector<MergedTemporaryRowRef>& merged,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids) {
  std::vector<TemporaryRowOrderEntry> result;
  for (const MergedTemporaryRowRef& ref : merged) {
    if (ref.kind == MergedTemporaryRowRef::Kind::kRemote) {
      result.push_back(NodeEntry(remote_ids[ref.index]));
    } else {
      for (const TemporaryRowOrderEntry& member :
           live_units[ref.index].members) {
        result.push_back(member);
      }
    }
  }
  return result;
}

std::vector<base::Uuid> MaterializedIds(
    const std::vector<MergedTemporaryRowRef>& merged,
    const std::vector<LiveTemporaryRowUnit>& live_units,
    const std::vector<base::Uuid>& remote_ids) {
  std::vector<base::Uuid> result;
  for (const TemporaryRowOrderEntry& entry :
       MaterializedEntries(merged, live_units, remote_ids)) {
    if (entry.node_id && entry.node_id->is_valid()) {
      result.push_back(*entry.node_id);
    }
  }
  return result;
}

TEST(SidebarTemporaryTabOrderTest,
     CanonicalTreeOrderWinsOverPresenceActivityOrder) {
  const base::Uuid first = Id();
  const base::Uuid second = Id();
  const base::Uuid third = Id();
  const base::Uuid missing_from_projection = Id();

  // Presence follows recent activity. The shared tree is the cross-device
  // ordering agreement and therefore must determine the sidebar sequence.
  const std::vector<base::Uuid> activity_order = {
      third, missing_from_projection, first, second, first};
  const std::vector<base::Uuid> canonical_tree = {second, first, third};

  EXPECT_EQ((std::vector<base::Uuid>{second, first, third,
                                     missing_from_projection}),
            OrderRemoteTemporaryTabsByCanonicalTree(activity_order,
                                                     canonical_tree));
}

TEST(SidebarTemporaryTabOrderTest,
     CanonicalTreeOrderAlsoReordersLiveRowsAndRetainedAnchors) {
  const base::Uuid first = Id();
  const base::Uuid second = Id();
  const base::Uuid unknown = Id();
  const std::vector<base::Uuid> canonical_tree = {first, second};

  std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(second, 10)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(first, 11)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(unknown, 12)}, 2, 2),
  };
  OrderLiveTemporaryUnitsByCanonicalTree(&live, canonical_tree);
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(first, 11), BoundEntry(second, 10),
                BoundEntry(unknown, 12)}),
            MaterializedEntries(
                {{MergedTemporaryRowRef::Kind::kLive, 0},
                 {MergedTemporaryRowRef::Kind::kLive, 1},
                 {MergedTemporaryRowRef::Kind::kLive, 2}},
                live, {}));

  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                NodeEntry(first), NodeEntry(second), NodeEntry(unknown)}),
            OrderTemporaryRowsByCanonicalTree(
                {NodeEntry(second), NodeEntry(unknown), NodeEntry(first)},
                canonical_tree));

  EXPECT_EQ((std::vector<size_t>{1u, 0u, 2u}),
            CanonicalLiveTemporaryUnitOrder(
                {LiveTemporaryRowUnit({BoundEntry(second, 10)}, 0, 0),
                 LiveTemporaryRowUnit({BoundEntry(first, 11)}, 1, 1),
                 LiveTemporaryRowUnit({BoundEntry(unknown, 12)}, 2, 2)},
                canonical_tree));
}

TEST(SidebarTemporaryTabOrderTest,
     CanonicalAnchorsPlaceNewRemoteBetweenExistingLiveRows) {
  const base::Uuid first = Id();
  const base::Uuid inserted = Id();
  const base::Uuid last = Id();
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(first, 1)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(last, 2)}, 1, 1),
  };
  const std::vector<TemporaryRowOrderEntry> anchors =
      BuildCanonicalTemporaryRowAnchors(
          {BoundEntry(first, 1), BoundEntry(last, 2)},
          {first, inserted, last});
  const std::vector<MergedTemporaryRowRef> merged =
      MergeTemporarySidebarRows(anchors, live, {inserted});
  EXPECT_EQ((std::vector<base::Uuid>{first, inserted, last}),
            MaterializedIds(merged, live, {inserted}));
}

TEST(SidebarTemporaryTabOrderTest,
     ClickingMiddleAndFirstRemoteTabsKeepsEveryRowInPlace) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r3 = Id();
  const base::Uuid l1 = Id();
  const base::Uuid l2 = Id();

  // Initial projection: remote tabs above local temporary tabs.
  std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(l1, 10)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(l2, 11)}, 1, 1),
  };
  std::vector<base::Uuid> remote = {r1, r2, r3};
  std::vector<TemporaryRowOrderEntry> order = MaterializedEntries(
      MergeTemporarySidebarRows({}, live, remote), live, remote);
  ASSERT_EQ((std::vector<base::Uuid>{r1, r2, r3, l1, l2}),
            MaterializedIds(MergeTemporarySidebarRows({}, live, remote), live,
                            remote));

  // Clicking r2 inserts it before l1 (strip index 0) and keeps [r1, r2, r3, l1, l2].
  EXPECT_EQ(0, ComputeRemoteTabInsertIndex(order, live, r2, /*fallback=*/0));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r2, 12)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(l1, 10)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(l2, 11)}, 2, 2),
  };
  remote = {r1, r3};
  auto merged = MergeTemporarySidebarRows(order, live, remote);
  order = MaterializedEntries(merged, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3, l1, l2}),
            MaterializedIds(merged, live, remote));

  // Clicking r1 inserts it before r2 (strip index 0) and keeps exact order.
  EXPECT_EQ(0, ComputeRemoteTabInsertIndex(order, live, r1, /*fallback=*/0));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r1, 13)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r2, 12)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(l1, 10)}, 2, 2),
      LiveTemporaryRowUnit({BoundEntry(l2, 11)}, 3, 3),
  };
  remote = {r3};
  merged = MergeTemporarySidebarRows(order, live, remote);
  order = MaterializedEntries(merged, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3, l1, l2}),
            MaterializedIds(merged, live, remote));

  // Clicking r3 inserts it right before l1 (strip index 2), between r2 and l1.
  EXPECT_EQ(2, ComputeRemoteTabInsertIndex(order, live, r3, /*fallback=*/0));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r1, 13)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r2, 12)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(r3, 14)}, 2, 2),
      LiveTemporaryRowUnit({BoundEntry(l1, 10)}, 3, 3),
      LiveTemporaryRowUnit({BoundEntry(l2, 11)}, 4, 4),
  };
  remote = {};
  merged = MergeTemporarySidebarRows(order, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3, l1, l2}),
            MaterializedIds(merged, live, remote));
}

TEST(SidebarTemporaryTabOrderTest,
     OpeningRemoteTabsWithoutLocalTabsPreservesOrderForAnyClickSequence) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r3 = Id();

  std::vector<LiveTemporaryRowUnit> live;
  std::vector<base::Uuid> remote = {r1, r2, r3};
  auto merged = MergeTemporarySidebarRows({}, live, remote);
  std::vector<TemporaryRowOrderEntry> order =
      MaterializedEntries(merged, live, remote);
  ASSERT_EQ((std::vector<base::Uuid>{r1, r2, r3}),
            MaterializedIds(merged, live, remote));

  // Open r1 first.
  EXPECT_EQ(-1, ComputeRemoteTabInsertIndex(order, live, r1, /*fallback=*/-1));
  live = {LiveTemporaryRowUnit({BoundEntry(r1, 20)}, 0, 0)};
  remote = {r2, r3};
  merged = MergeTemporarySidebarRows(order, live, remote);
  order = MaterializedEntries(merged, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3}),
            MaterializedIds(merged, live, remote));

  // Open r3 next: appends after r1 (strip index 1), keeping r2 between r1 and r3.
  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(order, live, r3, /*fallback=*/-1));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r1, 20)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r3, 21)}, 1, 1),
  };
  remote = {r2};
  merged = MergeTemporarySidebarRows(order, live, remote);
  order = MaterializedEntries(merged, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3}),
            MaterializedIds(merged, live, remote));

  // Open r2 last: inserts before r3 (strip index 1).
  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(order, live, r2, /*fallback=*/-1));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r1, 20)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r2, 22)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(r3, 21)}, 2, 2),
  };
  remote = {};
  merged = MergeTemporarySidebarRows(order, live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3}),
            MaterializedIds(merged, live, remote));
}

TEST(SidebarTemporaryTabOrderTest,
     BackToBackRemoteClicksBeforeRefreshKeepExactOrder) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r3 = Id();

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      NodeEntry(r1), NodeEntry(r2), NodeEntry(r3)};

  // Click r1 when 0 live tabs exist: appends at index 0.
  EXPECT_EQ(-1, ComputeRemoteTabInsertIndex(previous_order, {}, r1, -1));

  // Click r3 immediately before the async sidebar refresh runs: `previous_order`
  // has not been rewritten yet, while authoritative TabStripModel units already
  // contain r1 at index 0. r3 must insert at index 1 (after r1), never index 0.
  const std::vector<LiveTemporaryRowUnit> live_after_r1 = {
      LiveTemporaryRowUnit({BoundEntry(r1, 30)}, 0, 0),
  };
  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(previous_order, live_after_r1, r3,
                                           /*fallback=*/0));

  const std::vector<LiveTemporaryRowUnit> live_after_r3 = {
      LiveTemporaryRowUnit({BoundEntry(r1, 30)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r3, 31)}, 1, 1),
  };
  const auto merged =
      MergeTemporarySidebarRows(previous_order, live_after_r3, {r2});
  EXPECT_EQ((std::vector<base::Uuid>{r1, r2, r3}),
            MaterializedIds(merged, live_after_r3, {r2}));
}

TEST(SidebarTemporaryTabOrderTest,
     UnboundLiveTemporaryTabAnchorsRemoteTabsOnLocalAndRemoteClick) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid l1 = Id();
  constexpr int kUnboundHandle = 42;
  constexpr int kBoundHandle = 43;

  // Reproducer A: remote tabs sit above an unbound live tab U(0) and bound L1(1).
  std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({UnboundEntry(kUnboundHandle)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(l1, kBoundHandle)}, 1, 1),
  };
  std::vector<base::Uuid> remote = {r1, r2};
  auto merged = MergeTemporarySidebarRows({}, live, remote);
  std::vector<TemporaryRowOrderEntry> order =
      MaterializedEntries(merged, live, remote);
  ASSERT_EQ((std::vector<TemporaryRowOrderEntry>{
                NodeEntry(r1), NodeEntry(r2), UnboundEntry(kUnboundHandle),
                BoundEntry(l1, kBoundHandle)}),
            order);

  // Clicking r1 must insert at strip index 0 (before unbound U), not index 1.
  EXPECT_EQ(0, ComputeRemoteTabInsertIndex(order, live, r1, /*fallback=*/0));
  live = {
      LiveTemporaryRowUnit({BoundEntry(r1, 44)}, 0, 0),
      LiveTemporaryRowUnit({UnboundEntry(kUnboundHandle)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(l1, kBoundHandle)}, 2, 2),
  };
  remote = {r2};
  merged = MergeTemporarySidebarRows(order, live, remote);
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(r1, 44), NodeEntry(r2), UnboundEntry(kUnboundHandle),
                BoundEntry(l1, kBoundHandle)}),
            MaterializedEntries(merged, live, remote));

  // Reproducer B: unbound U sits between bound L1 and remote R1; clicking L1
  // triggers a refresh that must keep [L1, U, R1] instead of jumping R1 above U.
  const std::vector<TemporaryRowOrderEntry> order_with_trailing_remote = {
      BoundEntry(l1, kBoundHandle),
      UnboundEntry(kUnboundHandle),
      NodeEntry(r1),
  };
  const std::vector<LiveTemporaryRowUnit> live_l1_u = {
      LiveTemporaryRowUnit({BoundEntry(l1, kBoundHandle)}, 0, 0),
      LiveTemporaryRowUnit({UnboundEntry(kUnboundHandle)}, 1, 1),
  };
  const auto refreshed = MergeTemporarySidebarRows(order_with_trailing_remote,
                                                   live_l1_u, {r1});
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(l1, kBoundHandle), UnboundEntry(kUnboundHandle),
                NodeEntry(r1)}),
            MaterializedEntries(refreshed, live_l1_u, {r1}));
}

TEST(SidebarTemporaryTabOrderTest,
     BoundAndUnboundIdentityTransitionsPreserveVisualOrder) {
  const base::Uuid l1 = Id();
  const base::Uuid u_id = Id();
  const base::Uuid r1 = Id();
  constexpr int kL1Handle = 50;
  constexpr int kUHandle = 51;

  // Step 1: U starts unbound between L1 and R1.
  std::vector<TemporaryRowOrderEntry> order = {
      BoundEntry(l1, kL1Handle),
      UnboundEntry(kUHandle),
      NodeEntry(r1),
  };

  // Step 2: SessionBridge finishes binding U to durable `u_id` on the next task.
  const std::vector<LiveTemporaryRowUnit> live_after_bind = {
      LiveTemporaryRowUnit({BoundEntry(l1, kL1Handle)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(u_id, kUHandle)}, 1, 1),
  };
  auto merged = MergeTemporarySidebarRows(order, live_after_bind, {r1});
  order = BuildRetainedTemporaryRowOrder(
      order, merged, live_after_bind, {r1},
      [](const base::Uuid&) { return false; });
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(l1, kL1Handle), BoundEntry(u_id, kUHandle),
                NodeEntry(r1)}),
            order);

  // Step 3: Active tab U loses its shared binding on a remote tombstone while
  // staying open locally (`node_id = nullopt`, `runtime_handle = kUHandle`).
  const std::vector<LiveTemporaryRowUnit> live_after_invalidation = {
      LiveTemporaryRowUnit({BoundEntry(l1, kL1Handle)}, 0, 0),
      LiveTemporaryRowUnit({UnboundEntry(kUHandle)}, 1, 1),
  };
  merged = MergeTemporarySidebarRows(order, live_after_invalidation, {r1});
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(l1, kL1Handle), UnboundEntry(kUHandle),
                NodeEntry(r1)}),
            MaterializedEntries(merged, live_after_invalidation, {r1}));
}

TEST(SidebarTemporaryTabOrderTest,
     TransientSyncFlickerRetainsAbsentRemotePositionWhilePruningDeleted) {
  const base::Uuid r1 = Id();
  const base::Uuid l1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r3_deleted = Id();
  const base::Uuid l2 = Id();

  const std::vector<TemporaryRowOrderEntry> initial_order = {
      NodeEntry(r1),         BoundEntry(l1, 60), NodeEntry(r2),
      NodeEntry(r3_deleted), BoundEntry(l2, 61),
  };
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(l1, 60)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(l2, 61)}, 1, 1),
  };

  // Frame N: r2 transiently drops from remote projection (still alive in store),
  // while r3_deleted was tombstoned and must be pruned.
  const std::vector<base::Uuid> flicker_remotes = {r1};
  const auto flicker_merged =
      MergeTemporarySidebarRows(initial_order, live, flicker_remotes);
  const std::set<base::Uuid> alive_in_store = {r1, l1, r2, l2};
  const std::vector<TemporaryRowOrderEntry> retained_order =
      BuildRetainedTemporaryRowOrder(
          initial_order, flicker_merged, live, flicker_remotes,
          [&](const base::Uuid& id) { return alive_in_store.contains(id); });
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                NodeEntry(r1), BoundEntry(l1, 60), NodeEntry(r2),
                BoundEntry(l2, 61)}),
            retained_order);

  // Frame N+1: r2 returns. It must return between l1 and l2, never jump to top.
  const std::vector<base::Uuid> restored_remotes = {r1, r2};
  const auto restored_merged =
      MergeTemporarySidebarRows(retained_order, live, restored_remotes);
  EXPECT_EQ((std::vector<base::Uuid>{r1, l1, r2, l2}),
            MaterializedIds(restored_merged, live, restored_remotes));
}

TEST(SidebarTemporaryTabOrderTest,
     PinnedTemporaryTabsStayAboveUnpinnedRemoteRowsAndClampInsertIndex) {
  const base::Uuid p1 = Id();
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid l1 = Id();
  const base::Uuid l2 = Id();

  // Pinned P1 stays ahead of unpinned remote rows so clicking R1 never jumps it
  // below P1 when TabStripModel constrains unpinned insertion to >= 1.
  std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(p1, 70)}, 0, 0, /*pinned=*/true),
      LiveTemporaryRowUnit({BoundEntry(l1, 71)}, 1, 1, /*pinned=*/false),
  };
  auto merged = MergeTemporarySidebarRows({}, live, {r1, r2});
  std::vector<TemporaryRowOrderEntry> order =
      MaterializedEntries(merged, live, {r1, r2});
  EXPECT_EQ((std::vector<base::Uuid>{p1, r1, r2, l1}),
            MaterializedIds(merged, live, {r1, r2}));

  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(order, live, r1, /*fallback=*/1,
                                           /*first_non_pinned_index=*/1));
  // Even a stale fallback of 0 must be clamped to first_non_pinned_index.
  EXPECT_EQ(1, ComputeRemoteTabInsertIndex(order, live, Id(), /*fallback=*/0,
                                           /*first_non_pinned_index=*/1));

  // Pinning l2 from [l1, r1, l2] moves l2 to pinned top without dragging r1
  // ahead of l1.
  const std::vector<TemporaryRowOrderEntry> before_pin = {
      BoundEntry(l1, 71),
      NodeEntry(r1),
      BoundEntry(l2, 72),
  };
  const std::vector<LiveTemporaryRowUnit> after_pin_live = {
      LiveTemporaryRowUnit({BoundEntry(l2, 72)}, 0, 0, /*pinned=*/true),
      LiveTemporaryRowUnit({BoundEntry(l1, 71)}, 1, 1, /*pinned=*/false),
  };
  const auto after_pin =
      MergeTemporarySidebarRows(before_pin, after_pin_live, {r1});
  EXPECT_EQ((std::vector<base::Uuid>{l2, l1, r1}),
            MaterializedIds(after_pin, after_pin_live, {r1}));

  // Same pin transition while r1 is transiently absent: retention must also
  // ignore pinned l2 as an anchor so r1 stays after l1 when it returns.
  const auto flicker_merged =
      MergeTemporarySidebarRows(before_pin, after_pin_live, {});
  const std::vector<TemporaryRowOrderEntry> retained_after_pin =
      BuildRetainedTemporaryRowOrder(
          before_pin, flicker_merged, after_pin_live, {},
          [&](const base::Uuid& id) { return id == r1; });
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(l2, 72), BoundEntry(l1, 71), NodeEntry(r1)}),
            retained_after_pin);
  const auto restored_after_pin =
      MergeTemporarySidebarRows(retained_after_pin, after_pin_live, {r1});
  EXPECT_EQ((std::vector<base::Uuid>{l2, l1, r1}),
            MaterializedIds(restored_after_pin, after_pin_live, {r1}));
}

TEST(SidebarTemporaryTabOrderTest,
     RetainedOrderDoesNotDuplicateLiveTabThatLostNodeBinding) {
  const base::Uuid l1 = Id();
  const base::Uuid l2 = Id();
  const base::Uuid r1 = Id();
  constexpr int kL1Handle = 75;
  constexpr int kL2Handle = 76;

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      BoundEntry(l1, kL1Handle),
      BoundEntry(l2, kL2Handle),
      NodeEntry(r1),
  };
  // Live tab kL2Handle lost its node_id binding while staying open locally,
  // even if the store node has not been tombstoned yet.
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(l1, kL1Handle)}, 0, 0),
      LiveTemporaryRowUnit({UnboundEntry(kL2Handle)}, 1, 1),
  };
  const auto merged = MergeTemporarySidebarRows(previous_order, live, {r1});
  const std::vector<TemporaryRowOrderEntry> retained =
      BuildRetainedTemporaryRowOrder(
          previous_order, merged, live, {r1},
          [](const base::Uuid&) { return true; });
  EXPECT_EQ((std::vector<TemporaryRowOrderEntry>{
                BoundEntry(l1, kL1Handle), UnboundEntry(kL2Handle),
                NodeEntry(r1)}),
            retained);
}

TEST(SidebarTemporaryTabOrderTest,
     DraggingOpenedTabPastLocalTabsDoesNotDragUntouchedRemoteTabsDown) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r3 = Id();
  const base::Uuid l1 = Id();
  const base::Uuid l2 = Id();

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      NodeEntry(r1), NodeEntry(r2), NodeEntry(r3), BoundEntry(l1, 80),
      BoundEntry(l2, 81)};
  // User dragged opened r2 between l1 and l2 in TabStripModel.
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(l1, 80)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(r2, 82)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(l2, 81)}, 2, 2),
  };
  const std::vector<base::Uuid> remote = {r1, r3};
  const std::vector<base::Uuid> merged = MaterializedIds(
      MergeTemporarySidebarRows(previous_order, live, remote), live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r1, r3, l1, r2, l2}), merged);
}

TEST(SidebarTemporaryTabOrderTest,
     InsertIndexRespectsCompositeSplitAndGroupSpansAndFallback) {
  const base::Uuid r1 = Id();
  const base::Uuid split_a = Id();
  const base::Uuid split_b = Id();
  const base::Uuid r2 = Id();
  const base::Uuid unknown = Id();

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      NodeEntry(r1), BoundEntry(split_a, 90), BoundEntry(split_b, 91),
      NodeEntry(r2)};
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(split_a, 90), BoundEntry(split_b, 91)},
                           4, 5),
  };

  // Before composite split -> first_tab_strip_index (4), never inside (5).
  EXPECT_EQ(4, ComputeRemoteTabInsertIndex(previous_order, live, r1, 99));
  // After composite split -> last_tab_strip_index + 1 (6), never inside (5).
  EXPECT_EQ(6, ComputeRemoteTabInsertIndex(previous_order, live, r2, 99));
  // Unknown / cross-workspace target -> fallback.
  EXPECT_EQ(99, ComputeRemoteTabInsertIndex(previous_order, live, unknown, 99));
}

TEST(SidebarTemporaryTabOrderTest,
     NewRemoteTabsPrependAndNewLocalTabsStayAtTabStripPosition) {
  const base::Uuid r1 = Id();
  const base::Uuid r2 = Id();
  const base::Uuid r_new = Id();
  const base::Uuid l1 = Id();
  const base::Uuid l_new = Id();

  const std::vector<TemporaryRowOrderEntry> previous_order = {
      NodeEntry(r1), NodeEntry(r2), BoundEntry(l1, 100)};
  const std::vector<LiveTemporaryRowUnit> live = {
      LiveTemporaryRowUnit({BoundEntry(r2, 101)}, 0, 0),
      LiveTemporaryRowUnit({BoundEntry(l1, 100)}, 1, 1),
      LiveTemporaryRowUnit({BoundEntry(l_new, 102)}, 2, 2),
  };
  const std::vector<base::Uuid> remote = {r_new, r1};
  const std::vector<base::Uuid> merged = MaterializedIds(
      MergeTemporarySidebarRows(previous_order, live, remote), live, remote);
  EXPECT_EQ((std::vector<base::Uuid>{r_new, r1, r2, l1, l_new}), merged);
}

TEST(SidebarTemporaryTabOrderTest, RemoteSplitPanesShareOneRow) {
  const base::Uuid single = Id();
  const base::Uuid left = Id();
  const base::Uuid right = Id();
  const base::Uuid absent = Id();
  const std::vector<base::Uuid> remote = {right, single, left};

  // Pane order comes from the split, not from the list.
  EXPECT_EQ((std::vector<std::vector<size_t>>{{2u, 0u}}),
            FindRemoteTemporarySplitRows(remote, {{left, right}}));
  // A pane that is open here, archived or not synced yet: no shared row.
  EXPECT_TRUE(FindRemoteTemporarySplitRows(remote, {{left, absent}}).empty());
  EXPECT_TRUE(FindRemoteTemporarySplitRows(remote, {{left, left}}).empty());
  EXPECT_TRUE(FindRemoteTemporarySplitRows(remote, {}).empty());
  // One page never appears in two rows.
  EXPECT_EQ((std::vector<std::vector<size_t>>{{2u, 0u}}),
            FindRemoteTemporarySplitRows(remote,
                                         {{left, right}, {right, single}}));
}

}  // namespace
}  // namespace ahoi::sidebar
