// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_runtime_refresh_gate.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {

TEST(SidebarRuntimeRefreshGateTest, CoalescesPostedRefreshes) {
  SidebarRuntimeRefreshGate gate;

  EXPECT_TRUE(gate.TrySchedule(false));
  EXPECT_TRUE(gate.scheduled_for_testing());
  EXPECT_FALSE(gate.TrySchedule(false));
  EXPECT_TRUE(gate.BeginRefresh(false));
  EXPECT_FALSE(gate.scheduled_for_testing());
  EXPECT_FALSE(gate.deferred_for_testing());
}

TEST(SidebarRuntimeRefreshGateTest, DefersRequestUntilDragEnds) {
  SidebarRuntimeRefreshGate gate;

  EXPECT_FALSE(gate.TrySchedule(true));
  EXPECT_TRUE(gate.deferred_for_testing());
  EXPECT_FALSE(gate.ConsumeDeferredAfterDrag(true));
  EXPECT_TRUE(gate.ConsumeDeferredAfterDrag(false));
  EXPECT_FALSE(gate.deferred_for_testing());
  EXPECT_TRUE(gate.TrySchedule(false));
}

TEST(SidebarRuntimeRefreshGateTest, DefersPostedTaskWhenDragStarts) {
  SidebarRuntimeRefreshGate gate;

  ASSERT_TRUE(gate.TrySchedule(false));
  EXPECT_FALSE(gate.BeginRefresh(true));
  EXPECT_FALSE(gate.scheduled_for_testing());
  EXPECT_TRUE(gate.deferred_for_testing());
  EXPECT_TRUE(gate.ConsumeDeferredAfterDrag(false));
  EXPECT_FALSE(gate.ConsumeDeferredAfterDrag(false));
}

TEST(SidebarRuntimeRefreshGateTest, CoalescesHighFrequencyMetadataRefreshes) {
  EXPECT_GE(kTabMetadataRefreshCoalesceDelay, base::Milliseconds(60));
  EXPECT_LE(kTabMetadataRefreshCoalesceDelay, base::Milliseconds(80));

  SidebarRuntimeRefreshGate gate;
  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kStartCoalescedTimer,
            gate.RequestCoalesced(/*drag_active=*/false));
  EXPECT_TRUE(gate.coalesced_for_testing());
  EXPECT_FALSE(gate.scheduled_for_testing());
  EXPECT_FALSE(gate.structure_dirty_for_testing());

  // Repeated title/favicon/spinner bursts collapse into the pending timer.
  for (int i = 0; i < 10; ++i) {
    EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kNone,
              gate.RequestCoalesced(/*drag_active=*/false));
  }

  bool structure_dirty = true;
  EXPECT_TRUE(gate.BeginRefresh(/*drag_active=*/false, &structure_dirty));
  EXPECT_FALSE(structure_dirty);
  EXPECT_FALSE(gate.coalesced_for_testing());
  EXPECT_FALSE(gate.scheduled_for_testing());
}

TEST(SidebarRuntimeRefreshGateTest,
     ImmediateRefreshUpgradesCoalescedTimerAndTracksStructureDirty) {
  SidebarRuntimeRefreshGate gate;

  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kStartCoalescedTimer,
            gate.RequestCoalesced(/*drag_active=*/false));
  EXPECT_TRUE(gate.coalesced_for_testing());

  // A structural tab-strip or split event supersedes the delayed timer.
  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kPostImmediate,
            gate.RequestImmediate(/*drag_active=*/false));
  EXPECT_TRUE(gate.scheduled_for_testing());
  EXPECT_FALSE(gate.coalesced_for_testing());
  EXPECT_TRUE(gate.structure_dirty_for_testing());

  // Subsequent metadata bursts are already covered by the immediate task.
  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kNone,
            gate.RequestCoalesced(/*drag_active=*/false));

  bool structure_dirty = false;
  EXPECT_TRUE(gate.BeginRefresh(/*drag_active=*/false, &structure_dirty));
  EXPECT_TRUE(structure_dirty);
  EXPECT_FALSE(gate.structure_dirty_for_testing());
}

TEST(SidebarRuntimeRefreshGateTest,
     DragDeferralPreservesStructureDirtyAcrossDeferredRefresh) {
  SidebarRuntimeRefreshGate gate;

  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kNone,
            gate.RequestImmediate(/*drag_active=*/true));
  EXPECT_TRUE(gate.deferred_for_testing());
  EXPECT_TRUE(gate.structure_dirty_for_testing());

  EXPECT_TRUE(gate.ConsumeDeferredAfterDrag(/*drag_active=*/false));
  EXPECT_EQ(SidebarRuntimeRefreshGate::ScheduleAction::kPostImmediate,
            gate.RequestImmediate(/*drag_active=*/false,
                                  /*structure_dirty=*/false));
  bool structure_dirty = false;
  EXPECT_TRUE(gate.BeginRefresh(/*drag_active=*/false, &structure_dirty));
  EXPECT_TRUE(structure_dirty);
}

}  // namespace ahoi::sidebar
