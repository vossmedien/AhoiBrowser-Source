// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/history_mouse_button.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/geometry/point.h"

namespace ahoi {
namespace {

ui::MouseEvent MakeMouseEvent(ui::EventType type,
                              int flags,
                              int changed_button_flags) {
  return ui::MouseEvent(type, gfx::Point(10, 10), gfx::Point(10, 10),
                        base::TimeTicks::Now(), flags, changed_button_flags);
}

TEST(HistoryMouseButtonTest, BackSideButtonPressAndReleaseResolveToBack) {
  const ui::MouseEvent press =
      MakeMouseEvent(ui::EventType::kMousePressed, ui::EF_BACK_MOUSE_BUTTON,
                     ui::EF_BACK_MOUSE_BUTTON);
  const ui::MouseEvent release =
      MakeMouseEvent(ui::EventType::kMouseReleased, ui::EF_BACK_MOUSE_BUTTON,
                     ui::EF_BACK_MOUSE_BUTTON);

  EXPECT_TRUE(IsHistoryMouseButtonPress(press));
  EXPECT_EQ(HistoryMouseButtonDirection::kNone,
            ResolveHistoryMouseButtonRelease(press));
  EXPECT_FALSE(IsHistoryMouseButtonPress(release));
  EXPECT_EQ(HistoryMouseButtonDirection::kBack,
            ResolveHistoryMouseButtonRelease(release));
}

TEST(HistoryMouseButtonTest, ForwardSideButtonPressAndReleaseResolveToForward) {
  const ui::MouseEvent press =
      MakeMouseEvent(ui::EventType::kMousePressed, ui::EF_FORWARD_MOUSE_BUTTON,
                     ui::EF_FORWARD_MOUSE_BUTTON);
  const ui::MouseEvent release =
      MakeMouseEvent(ui::EventType::kMouseReleased, ui::EF_FORWARD_MOUSE_BUTTON,
                     ui::EF_FORWARD_MOUSE_BUTTON);

  EXPECT_TRUE(IsHistoryMouseButtonPress(press));
  EXPECT_EQ(HistoryMouseButtonDirection::kNone,
            ResolveHistoryMouseButtonRelease(press));
  EXPECT_FALSE(IsHistoryMouseButtonPress(release));
  EXPECT_EQ(HistoryMouseButtonDirection::kForward,
            ResolveHistoryMouseButtonRelease(release));
}

TEST(HistoryMouseButtonTest, StandardMouseButtonsAreIgnored) {
  for (int button : {ui::EF_LEFT_MOUSE_BUTTON, ui::EF_RIGHT_MOUSE_BUTTON,
                     ui::EF_MIDDLE_MOUSE_BUTTON}) {
    const ui::MouseEvent press =
        MakeMouseEvent(ui::EventType::kMousePressed, button, button);
    const ui::MouseEvent release =
        MakeMouseEvent(ui::EventType::kMouseReleased, button, button);
    EXPECT_FALSE(IsHistoryMouseButtonPress(press));
    EXPECT_EQ(HistoryMouseButtonDirection::kNone,
              ResolveHistoryMouseButtonRelease(release));
  }
}

TEST(HistoryMouseButtonTest, ModifiersOnSideButtonStillResolve) {
  const ui::MouseEvent release = MakeMouseEvent(
      ui::EventType::kMouseReleased,
      ui::EF_BACK_MOUSE_BUTTON | ui::EF_COMMAND_DOWN, ui::EF_BACK_MOUSE_BUTTON);
  EXPECT_EQ(HistoryMouseButtonDirection::kBack,
            ResolveHistoryMouseButtonRelease(release));
}

TEST(HistoryMouseButtonTest, SimultaneousBackAndForwardButtonsFailClosed) {
  const int both = ui::EF_BACK_MOUSE_BUTTON | ui::EF_FORWARD_MOUSE_BUTTON;
  const ui::MouseEvent release =
      MakeMouseEvent(ui::EventType::kMouseReleased, both, both);
  EXPECT_EQ(HistoryMouseButtonDirection::kNone,
            ResolveHistoryMouseButtonRelease(release));
}

}  // namespace
}  // namespace ahoi
