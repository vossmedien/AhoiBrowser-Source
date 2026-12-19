// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/workspace_swipe_event_handler.h"

#include <vector>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/event.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point_f.h"

namespace ahoi {
namespace {

TEST(WorkspaceSwipeEventHandlerTest, MouseDragPassesThroughUntouched) {
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int) {
        ++*count;
        return true;
      },
      &switch_count));
  ui::MouseEvent drag(ui::EventType::kMouseDragged, gfx::PointF(12, 12),
                      gfx::PointF(12, 12), base::TimeTicks::Now(),
                      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);

  handler.OnEvent(&drag);

  EXPECT_FALSE(drag.handled());
  EXPECT_FALSE(drag.stopped_propagation());
  EXPECT_EQ(0, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest, PretargetHorizontalSwipeSwitchesOnce) {
  int last_delta = 0;
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int* recorded_delta, int delta) {
        ++*count;
        *recorded_delta = delta;
        return true;
      },
      &switch_count, &last_delta));

  ui::ScrollEvent begin(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_NONE, -45.0f, 0.0f,
                        -45.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                        ui::ScrollEventPhase::kBegan);
  ui::Event::DispatcherApi(&begin).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&begin);
  EXPECT_FALSE(begin.handled());

  ui::ScrollEvent update(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         base::TimeTicks::Now(), ui::EF_NONE, -45.0f, 0.0f,
                         -45.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kUpdate);
  ui::Event::DispatcherApi(&update).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&update);

  EXPECT_TRUE(update.handled());
  EXPECT_TRUE(update.stopped_propagation());
  EXPECT_EQ(1, switch_count);
  EXPECT_EQ(1, last_delta);
}

TEST(WorkspaceSwipeEventHandlerTest, MacLegacyPhaseSequenceSwitchesOnce) {
  int last_delta = 0;
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int* recorded_delta, int delta) {
        ++*count;
        *recorded_delta = delta;
        return true;
      },
      &switch_count, &last_delta));

  // ui/events/cocoa currently maps a direct NSEventPhaseMayBegin to
  // momentum=MAY_BEGIN while leaving ScrollEventPhase at kNone.
  ui::ScrollEvent begin(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_NONE, -25.0f, 1.0f,
                        -25.0f, 1.0f, 2, ui::EventMomentumPhase::MAY_BEGIN,
                        ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&begin).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&begin);
  EXPECT_FALSE(begin.handled());

  // Changed direct events have no phase information at all on macOS.
  ui::ScrollEvent update(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         base::TimeTicks::Now(), ui::EF_NONE, -60.0f, 1.0f,
                         -60.0f, 1.0f, 2, ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&update).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&update);

  EXPECT_TRUE(update.handled());
  EXPECT_TRUE(update.stopped_propagation());
  EXPECT_EQ(1, switch_count);
  EXPECT_EQ(1, last_delta);

  ui::ScrollEvent end(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                      base::TimeTicks::Now(), ui::EF_NONE, 0.0f, 0.0f, 0.0f,
                      0.0f, 2, ui::EventMomentumPhase::END,
                      ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&end).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&end);
  EXPECT_TRUE(end.handled());
  EXPECT_EQ(1, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest, MacMomentumCannotInitiateWorkspaceSwitch) {
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int) {
        ++*count;
        return true;
      },
      &switch_count));

  ui::ScrollEvent begin(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_NONE, -10.0f, 0.0f,
                        -10.0f, 0.0f, 2, ui::EventMomentumPhase::MAY_BEGIN,
                        ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&begin).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&begin);

  ui::ScrollEvent direct_end(
      ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
      base::TimeTicks::Now(), ui::EF_NONE, -10.0f, 0.0f, -10.0f, 0.0f, 2,
      ui::EventMomentumPhase::END, ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&direct_end).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&direct_end);

  ui::ScrollEvent momentum(
      ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
      base::TimeTicks::Now(), ui::EF_NONE, -100.0f, 0.0f, -100.0f, 0.0f, 2,
      ui::EventMomentumPhase::INERTIAL_UPDATE, ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&momentum).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&momentum);

  EXPECT_FALSE(momentum.handled());
  EXPECT_EQ(0, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest, TargetPhaseScrollPassesThrough) {
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int) {
        ++*count;
        return true;
      },
      &switch_count));
  ui::ScrollEvent scroll(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         base::TimeTicks::Now(), ui::EF_NONE, -100.0f, 0.0f,
                         -100.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kBegan);

  handler.OnEvent(&scroll);

  EXPECT_FALSE(scroll.handled());
  EXPECT_EQ(0, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest,
     WorkspaceSwipeOutsideConfiguredRegionPassesThrough) {
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
                                         [](int* count, int) {
                                           ++*count;
                                           return true;
                                         },
                                         &switch_count),
                                     {},
                                     base::BindRepeating([] { return false; }));

  ui::ScrollEvent begin(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_NONE, -45.0f, 0.0f,
                        -45.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                        ui::ScrollEventPhase::kBegan);
  ui::Event::DispatcherApi(&begin).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&begin);

  ui::ScrollEvent update(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         base::TimeTicks::Now(), ui::EF_NONE, -80.0f, 0.0f,
                         -80.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kUpdate);
  ui::Event::DispatcherApi(&update).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&update);

  EXPECT_FALSE(begin.handled());
  EXPECT_FALSE(update.handled());
  EXPECT_EQ(0, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest, CommandScrollSwitchesTabBeforeWorkspace) {
  int workspace_switch_count = 0;
  int tab_switch_count = 0;
  int last_delta = 0;
  WorkspaceSwipeEventHandler handler(
      base::BindRepeating(
          [](int* count, int) {
            ++*count;
            return true;
          },
          &workspace_switch_count),
      base::BindRepeating(
          [](int* count, int* last_delta, int delta) {
            ++*count;
            *last_delta = delta;
            return true;
          },
          &tab_switch_count, &last_delta));

  ui::ScrollEvent event(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_COMMAND_DOWN, 0.0f,
                        30.0f, 0.0f, 30.0f, 2, ui::EventMomentumPhase::NONE,
                        ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&event).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&event);

  EXPECT_TRUE(event.handled());
  EXPECT_TRUE(event.stopped_propagation());
  EXPECT_EQ(0, workspace_switch_count);
  EXPECT_EQ(1, tab_switch_count);
  EXPECT_EQ(1, last_delta);
}

TEST(WorkspaceSwipeEventHandlerTest, CommandScrollPreviewConsumesBeforeSwitch) {
  int preview_delta = 0;
  int tab_switch_count = 0;
  WorkspaceSwipeEventHandler handler(
      base::BindRepeating([](int) { return true; }),
      base::BindRepeating(
          [](int* count, int) {
            ++*count;
            return true;
          },
          &tab_switch_count),
      {},
      base::BindRepeating(
          [](int* recorded_delta, int delta) {
            *recorded_delta = delta;
            return true;
          },
          &preview_delta));

  ui::ScrollEvent event(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_COMMAND_DOWN, 0.0f,
                        -8.0f, 0.0f, -8.0f, 2, ui::EventMomentumPhase::NONE,
                        ui::ScrollEventPhase::kNone);
  ui::Event::DispatcherApi(&event).set_phase(ui::EP_PRETARGET);
  handler.OnEvent(&event);

  EXPECT_TRUE(event.handled());
  EXPECT_EQ(-1, preview_delta);
  EXPECT_EQ(0, tab_switch_count);
}

#if BUILDFLAG(IS_MAC)
// A classic mouse-wheel notch arrives as a phase-less ScrollEvent of about
// 4 px (40 x ~0.1), below the 24 px Cmd+scroll threshold. With Cmd held one
// notch switches one tab, and a notch inside the rate limit does not switch
// again (NAV-11, build 50).
ui::ScrollEvent WheelNotch(base::TimeTicks time, int flags) {
  return ui::ScrollEvent(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         time, flags, 0.0f, -4.0f, 0.0f, -4.0f, 2,
                         ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kNone);
}

TEST(WorkspaceSwipeEventHandlerTest, CmdWheelNotchSwitchesTabOnce) {
  std::vector<int> deltas;
  WorkspaceSwipeEventHandler handler(
      base::BindRepeating([](int) { return false; }),
      base::BindRepeating(
          [](std::vector<int>* seen, int delta) {
            seen->push_back(delta);
            return true;
          },
          &deltas));
  const base::TimeTicks start = base::TimeTicks::Now();
  ui::ScrollEvent first = WheelNotch(start, ui::EF_COMMAND_DOWN);
  bool handled = false;
  handler.OnNativeWheelNotch(&first, /*target_is_this_window=*/true, &handled);
  EXPECT_TRUE(handled);
  ASSERT_EQ(1u, deltas.size());

  ui::ScrollEvent again =
      WheelNotch(start + base::Milliseconds(50), ui::EF_COMMAND_DOWN);
  handled = false;
  handler.OnNativeWheelNotch(&again, /*target_is_this_window=*/true, &handled);
  EXPECT_EQ(1u, deltas.size());
}

TEST(WorkspaceSwipeEventHandlerTest, PlainWheelNotchPassesThrough) {
  int switch_count = 0;
  WorkspaceSwipeEventHandler handler(
      base::BindRepeating([](int) { return false; }),
      base::BindRepeating(
          [](int* count, int) {
            ++*count;
            return true;
          },
          &switch_count));
  ui::ScrollEvent notch = WheelNotch(base::TimeTicks::Now(), ui::EF_NONE);
  bool handled = false;
  handler.OnNativeWheelNotch(&notch, /*target_is_this_window=*/true, &handled);
  EXPECT_FALSE(handled);
  EXPECT_EQ(0, switch_count);
}

TEST(WorkspaceSwipeEventHandlerTest, WheelTiltSwitchesWorkspaceOnce) {
  std::vector<int> deltas;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](std::vector<int>* seen, int delta) {
        seen->push_back(delta);
        return true;
      },
      &deltas));
  ui::ScrollEvent tilt(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                       base::TimeTicks::Now(), ui::EF_NONE, -4.0f, 0.0f,
                       -4.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                       ui::ScrollEventPhase::kNone);
  bool handled = false;
  handler.OnNativeWheelTilt(&tilt, /*target_is_this_window=*/true, &handled);
  EXPECT_TRUE(handled);
  EXPECT_EQ((std::vector<int>{1}), deltas);
}

TEST(WorkspaceSwipeEventHandlerTest, WheelTiltKeepsCommandScrollForTabs) {
  int workspace_switches = 0;
  WorkspaceSwipeEventHandler handler(base::BindRepeating(
      [](int* count, int) {
        ++*count;
        return true;
      },
      &workspace_switches));
  ui::ScrollEvent tilt(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                       base::TimeTicks::Now(), ui::EF_COMMAND_DOWN, -4.0f,
                       0.0f, -4.0f, 0.0f, 2,
                       ui::EventMomentumPhase::NONE,
                       ui::ScrollEventPhase::kNone);
  bool handled = false;
  handler.OnNativeWheelTilt(&tilt, /*target_is_this_window=*/true, &handled);
  EXPECT_FALSE(handled);
  EXPECT_EQ(0, workspace_switches);
}

TEST(WorkspaceSwipeEventHandlerTest,
     WebContentHorizontalSwipeAndTiltPassThroughToHistorySwiper) {
  bool in_sidebar = false;
  std::vector<int> workspace_deltas;
  WorkspaceSwipeEventHandler handler(
      base::BindRepeating(
          [](std::vector<int>* seen, int delta) {
            seen->push_back(delta);
            return true;
          },
          &workspace_deltas),
      /*switch_tab_callback=*/{},
      base::BindRepeating([](bool* allowed) { return *allowed; }, &in_sidebar));

  // Trackpad/Magic Mouse macOS legacy sequence over WebContents must never be
  // consumed so Chromium's HistorySwiper receives every phase untouched.
  ui::ScrollEvent may_begin(ui::EventType::kScroll, gfx::PointF(),
                            gfx::PointF(), base::TimeTicks::Now(), ui::EF_NONE,
                            0.0f, 0.0f, 0.0f, 0.0f, 2,
                            ui::EventMomentumPhase::MAY_BEGIN,
                            ui::ScrollEventPhase::kNone);
  ui::ScrollEvent changed(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                          base::TimeTicks::Now(), ui::EF_NONE, 110.0f, 0.0f,
                          110.0f, 0.0f, 2, ui::EventMomentumPhase::NONE,
                          ui::ScrollEventPhase::kNone);
  ui::ScrollEvent ended(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                        base::TimeTicks::Now(), ui::EF_NONE, 0.0f, 0.0f, 0.0f,
                        0.0f, 2, ui::EventMomentumPhase::END,
                        ui::ScrollEventPhase::kNone);
  for (ui::ScrollEvent* event : {&may_begin, &changed, &ended}) {
    bool handled = false;
    handler.OnNativeScrollEvent(event, /*target_is_this_window=*/true,
                                &handled);
    EXPECT_FALSE(handled);
  }
  EXPECT_TRUE(workspace_deltas.empty());

  // Wheel tilt over WebContents (both left and right) passes through untouched
  // so HistorySwiper can handle discrete tilt-wheel Back/Forward navigation.
  for (float tilt_dx : {4.0f, -4.0f}) {
    ui::ScrollEvent tilt(ui::EventType::kScroll, gfx::PointF(), gfx::PointF(),
                         base::TimeTicks::Now(), ui::EF_NONE, tilt_dx, 0.0f,
                         tilt_dx, 0.0f, 2, ui::EventMomentumPhase::NONE,
                         ui::ScrollEventPhase::kNone);
    bool tilt_handled = false;
    handler.OnNativeWheelTilt(&tilt, /*target_is_this_window=*/true,
                              &tilt_handled);
    EXPECT_FALSE(tilt_handled);
  }
  EXPECT_TRUE(workspace_deltas.empty());

  // Moving back into the Sidebar keeps tilt-wheel workspace switching working
  // and consumes the event so web history never sees sidebar tilts.
  in_sidebar = true;
  {
    ui::ScrollEvent sidebar_tilt(ui::EventType::kScroll, gfx::PointF(),
                                 gfx::PointF(), base::TimeTicks::Now(),
                                 ui::EF_NONE, 4.0f, 0.0f, 4.0f, 0.0f, 2,
                                 ui::EventMomentumPhase::NONE,
                                 ui::ScrollEventPhase::kNone);
    bool sidebar_tilt_handled = false;
    handler.OnNativeWheelTilt(&sidebar_tilt, /*target_is_this_window=*/true,
                              &sidebar_tilt_handled);
    EXPECT_TRUE(sidebar_tilt_handled);
    EXPECT_EQ((std::vector<int>{-1}), workspace_deltas);
  }
  workspace_deltas.clear();

  // Trackpad/Magic Mouse swipes in the Sidebar also keep working with zero
  // regression.
  bool sidebar_begin_handled = false;
  handler.OnNativeScrollEvent(&may_begin, /*target_is_this_window=*/true,
                              &sidebar_begin_handled);
  EXPECT_FALSE(sidebar_begin_handled);
  bool sidebar_update_handled = false;
  handler.OnNativeScrollEvent(&changed, /*target_is_this_window=*/true,
                              &sidebar_update_handled);
  EXPECT_TRUE(sidebar_update_handled);
  EXPECT_EQ((std::vector<int>{-1}), workspace_deltas);
  bool sidebar_end_handled = false;
  handler.OnNativeScrollEvent(&ended, /*target_is_this_window=*/true,
                              &sidebar_end_handled);
  EXPECT_TRUE(sidebar_end_handled);

  // Immediately returning to WebContents after a Sidebar swipe must not leak
  // consumption into the next page gesture.
  in_sidebar = false;
  for (ui::ScrollEvent* event : {&may_begin, &changed, &ended}) {
    bool handled = false;
    handler.OnNativeScrollEvent(event, /*target_is_this_window=*/true,
                                &handled);
    EXPECT_FALSE(handled);
  }
  EXPECT_EQ(1u, workspace_deltas.size());
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace
}  // namespace ahoi
