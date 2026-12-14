// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/page_first_shortcut_gate.h"

#include <cstdint>

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace ahoi::shortcuts {
namespace {

using Decision = PageFirstShortcutGate::Decision;

constexpr uintptr_t kPage = 1;
constexpr uintptr_t kOtherPage = 2;

ui::Accelerator CommandK() {
  return ui::Accelerator(ui::VKEY_K, ui::EF_COMMAND_DOWN);
}

base::TimeTicks At(base::TimeDelta offset) {
  return base::TimeTicks() + base::Hours(1) + offset;
}

TEST(PageFirstShortcutGateTest, FirstPressGoesToThePage) {
  PageFirstShortcutGate gate;
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_TRUE(gate.has_pending_press_for_testing());
}

TEST(PageFirstShortcutGateTest, SecondPressWithinTheWindowRunsTheCommand) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(kSecondPressWindow)));
  EXPECT_FALSE(gate.has_pending_press_for_testing());
}

TEST(PageFirstShortcutGateTest, PressAfterTheWindowIsAFirstPressAgain) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  const base::TimeDelta late = kSecondPressWindow + base::Milliseconds(1);
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At(late)));
  // The late press opened a new window of its own.
  EXPECT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(late + kSecondPressWindow)));
}

TEST(PageFirstShortcutGateTest, ThirdPressGoesToThePageAgain) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  ASSERT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(100))));
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(200))));
}

TEST(PageFirstShortcutGateTest, ReturnedUnhandledEndsTheWait) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  gate.OnReturnedUnhandled(kPage, CommandK());
  EXPECT_FALSE(gate.has_pending_press_for_testing());
  // The page does not use the key, so every press is offered to it first.
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(100))));
}

TEST(PageFirstShortcutGateTest, ReturnOfAnotherKeyKeepsTheWait) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  gate.OnReturnedUnhandled(kPage,
                           ui::Accelerator(ui::VKEY_J, ui::EF_COMMAND_DOWN));
  gate.OnReturnedUnhandled(kOtherPage, CommandK());
  EXPECT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(100))));
}

TEST(PageFirstShortcutGateTest, AnotherKeyOrModifierIsNotASecondPress) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(
                kPage,
                ui::Accelerator(ui::VKEY_K,
                                ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN),
                false, At(base::Milliseconds(100))));
  // The different key replaced the waiting press.
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(200))));
}

TEST(PageFirstShortcutGateTest, AnotherPageIsNotASecondPress) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kOtherPage, CommandK(), false,
                                   At(base::Milliseconds(100))));
}

TEST(PageFirstShortcutGateTest, AutoRepeatNeverRunsTheCommand) {
  PageFirstShortcutGate gate;
  // A repeat without a preceding press does not start a wait either.
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), true, At({})));
  EXPECT_FALSE(gate.has_pending_press_for_testing());

  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), true,
                                   At(base::Milliseconds(50))));
  // The held key did not use up the window of the real first press.
  EXPECT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(300))));
}

TEST(PageFirstShortcutGateTest, LockFlagsDoNotChangeTheKey) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  EXPECT_EQ(Decision::kRunCommand,
            gate.OnShortcutPressed(
                kPage,
                ui::Accelerator(ui::VKEY_K,
                                ui::EF_COMMAND_DOWN | ui::EF_CAPS_LOCK_ON),
                false, At(base::Milliseconds(100))));
}

TEST(PageFirstShortcutGateTest, ResetForgetsTheWaitingPress) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
  gate.Reset();
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Milliseconds(100))));
}

TEST(PageFirstShortcutGateTest, ClockGoingBackwardsIsAFirstPress) {
  PageFirstShortcutGate gate;
  ASSERT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false,
                                   At(base::Seconds(5))));
  EXPECT_EQ(Decision::kOfferToPage,
            gate.OnShortcutPressed(kPage, CommandK(), false, At({})));
}

}  // namespace
}  // namespace ahoi::shortcuts
