// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/command_tap_detector.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

const base::TimeTicks kStart = base::TimeTicks() + base::Seconds(10);

TEST(CommandTapDetectorTest, QuickLonePressAndReleaseIsATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  EXPECT_TRUE(
      detector.OnReleased(kStart + CommandTapDetector::kMaxTapDuration));
}

TEST(CommandTapDetectorTest, HoldingLongerIsNotATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  EXPECT_FALSE(detector.OnReleased(kStart + CommandTapDetector::kMaxTapDuration +
                                   base::Milliseconds(1)));
}

TEST(CommandTapDetectorTest, InterruptedPressIsNotATap) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  detector.Interrupt();
  EXPECT_FALSE(detector.OnReleased(kStart + base::Milliseconds(50)));
}

TEST(CommandTapDetectorTest, ReleaseWithoutPressIsNotATap) {
  CommandTapDetector detector;
  EXPECT_FALSE(detector.OnReleased(kStart));
}

TEST(CommandTapDetectorTest, EachPressIsJudgedOnItsOwn) {
  CommandTapDetector detector;
  detector.OnPressed(kStart);
  detector.Interrupt();
  EXPECT_FALSE(detector.OnReleased(kStart + base::Milliseconds(50)));

  detector.OnPressed(kStart + base::Seconds(1));
  EXPECT_TRUE(detector.OnReleased(kStart + base::Seconds(1) +
                                  base::Milliseconds(50)));
  EXPECT_FALSE(detector.OnReleased(kStart + base::Seconds(1) +
                                   base::Milliseconds(60)));
}

TEST(CommandRevealChordStateTest, LoneCommandDoesNotHoldOrTap) {
  CommandRevealChordState chord;
  const auto pressed =
      chord.OnModifiersChanged({.command = true}, kStart);
  EXPECT_FALSE(pressed.held);
  EXPECT_FALSE(pressed.tapped);

  const auto released =
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(50));
  EXPECT_FALSE(released.held);
  EXPECT_FALSE(released.tapped);

  // Holding Command alone longer than a tap also never reveals.
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true}, kStart + base::Seconds(1))
                   .held);
  const auto long_release =
      chord.OnModifiersChanged({}, kStart + base::Seconds(2));
  EXPECT_FALSE(long_release.held);
  EXPECT_FALSE(long_release.tapped);
}

TEST(CommandRevealChordStateTest, LoneShiftDoesNotHoldOrTap) {
  CommandRevealChordState chord;
  const auto pressed = chord.OnModifiersChanged({.shift = true}, kStart);
  EXPECT_FALSE(pressed.held);
  EXPECT_FALSE(pressed.tapped);

  const auto released =
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(50));
  EXPECT_FALSE(released.held);
  EXPECT_FALSE(released.tapped);
}

TEST(CommandRevealChordStateTest, SimultaneousCommandShiftTapTriggersOnce) {
  CommandRevealChordState chord;
  // Staggered press: Command down, then Shift down, then Shift up, then Command up.
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true}, kStart).held);
  const auto both_down = chord.OnModifiersChanged(
      {.command = true, .shift = true}, kStart + base::Milliseconds(20));
  EXPECT_TRUE(both_down.held);
  EXPECT_FALSE(both_down.tapped);

  const auto shift_up = chord.OnModifiersChanged(
      {.command = true}, kStart + base::Milliseconds(90));
  EXPECT_FALSE(shift_up.held);
  EXPECT_TRUE(shift_up.tapped);

  const auto all_up =
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(110));
  EXPECT_FALSE(all_up.held);
  EXPECT_FALSE(all_up.tapped);

  // Reverse staggered order: Shift down, Command down, Command up, Shift up.
  const base::TimeTicks t2 = kStart + base::Seconds(1);
  EXPECT_FALSE(chord.OnModifiersChanged({.shift = true}, t2).held);
  EXPECT_TRUE(chord.OnModifiersChanged({.command = true, .shift = true},
                                       t2 + base::Milliseconds(15))
                  .held);
  const auto cmd_up =
      chord.OnModifiersChanged({.shift = true}, t2 + base::Milliseconds(80));
  EXPECT_FALSE(cmd_up.held);
  EXPECT_TRUE(cmd_up.tapped);
  EXPECT_FALSE(
      chord.OnModifiersChanged({}, t2 + base::Milliseconds(100)).tapped);
}

TEST(CommandRevealChordStateTest, HeldCommandShiftRevealsOnlyWhileHeld) {
  CommandRevealChordState chord;
  EXPECT_TRUE(
      chord.OnModifiersChanged({.command = true, .shift = true}, kStart).held);
  const auto released = chord.OnModifiersChanged(
      {.command = true},
      kStart + CommandTapDetector::kMaxTapDuration + base::Milliseconds(1));
  EXPECT_FALSE(released.held);
  EXPECT_FALSE(released.tapped);
}

TEST(CommandRevealChordStateTest,
     CommandShiftWithLetterInterruptsRevealAndDoesNotTap) {
  CommandRevealChordState chord;
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true}, kStart).held);
  EXPECT_TRUE(chord.OnModifiersChanged({.command = true, .shift = true},
                                       kStart + base::Milliseconds(20))
                  .held);

  // Pressing a letter (e.g. Cmd+Shift+T / Cmd+Shift+Z / Cmd+Shift+C) drops the
  // reveal hold immediately so the address bar does not stay hanging.
  EXPECT_TRUE(chord.OnOtherInput());
  EXPECT_FALSE(chord.held());
  // A second key press while still holding the chord is a no-op.
  EXPECT_FALSE(chord.OnOtherInput());

  // Releasing Shift then Command must not fire a tap or re-hold.
  const auto shift_up = chord.OnModifiersChanged(
      {.command = true}, kStart + base::Milliseconds(70));
  EXPECT_FALSE(shift_up.held);
  EXPECT_FALSE(shift_up.tapped);
  const auto all_up =
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(90));
  EXPECT_FALSE(all_up.held);
  EXPECT_FALSE(all_up.tapped);

  // A subsequent clean Command+Shift tap works again.
  const base::TimeTicks t2 = kStart + base::Seconds(1);
  EXPECT_TRUE(
      chord.OnModifiersChanged({.command = true, .shift = true}, t2).held);
  EXPECT_TRUE(
      chord.OnModifiersChanged({}, t2 + base::Milliseconds(50)).tapped);
}

TEST(CommandRevealChordStateTest,
     ExtraModifierCancelsChordEvenIfReleasedBeforeCommandShift) {
  CommandRevealChordState chord;
  // Order 1: Command+Shift first, then Option added (e.g. Shift+Option+Cmd+L),
  // then Option released before Command+Shift.
  EXPECT_TRUE(
      chord.OnModifiersChanged({.command = true, .shift = true}, kStart).held);
  const auto with_option = chord.OnModifiersChanged(
      {.command = true, .shift = true, .other = true},
      kStart + base::Milliseconds(20));
  EXPECT_FALSE(with_option.held);
  EXPECT_FALSE(with_option.tapped);

  // Lifting Option first while Command+Shift are still down must not re-arm.
  const auto option_up = chord.OnModifiersChanged(
      {.command = true, .shift = true}, kStart + base::Milliseconds(50));
  EXPECT_FALSE(option_up.held);
  EXPECT_FALSE(option_up.tapped);
  EXPECT_FALSE(
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(80)).tapped);

  // Order 2: Option down first, then Command+Shift, then Option released first.
  const base::TimeTicks t2 = kStart + base::Seconds(1);
  EXPECT_FALSE(chord.OnModifiersChanged({.other = true}, t2).held);
  EXPECT_FALSE(chord.OnModifiersChanged(
                        {.command = true, .shift = true, .other = true},
                        t2 + base::Milliseconds(10))
                   .held);
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true, .shift = true},
                                        t2 + base::Milliseconds(40))
                   .held);
  EXPECT_FALSE(
      chord.OnModifiersChanged({}, t2 + base::Milliseconds(60)).tapped);
}

TEST(CommandRevealChordStateTest,
     FastRolloverBetweenShiftTypingAndCommandShortcutDoesNotTrigger) {
  CommandRevealChordState chord;
  // Typing Shift+A and rolling into Cmd+C while Shift is still briefly down.
  EXPECT_FALSE(chord.OnModifiersChanged({.shift = true}, kStart).held);
  EXPECT_FALSE(chord.OnOtherInput());  // 'A' key down
  const auto overlap = chord.OnModifiersChanged(
      {.command = true, .shift = true}, kStart + base::Milliseconds(20));
  EXPECT_FALSE(overlap.held);
  EXPECT_FALSE(overlap.tapped);
  const auto shift_up = chord.OnModifiersChanged(
      {.command = true}, kStart + base::Milliseconds(35));
  EXPECT_FALSE(shift_up.held);
  EXPECT_FALSE(shift_up.tapped);
  EXPECT_FALSE(chord.OnOtherInput());  // 'C' key down
  EXPECT_FALSE(
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(60)).tapped);

  // Symmetric rollover: Cmd+C rolling into Shift+A.
  const base::TimeTicks t2 = kStart + base::Seconds(1);
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true}, t2).held);
  EXPECT_FALSE(chord.OnOtherInput());  // 'C' key down
  EXPECT_FALSE(chord.OnModifiersChanged({.command = true, .shift = true},
                                        t2 + base::Milliseconds(20))
                   .held);
  EXPECT_FALSE(
      chord.OnModifiersChanged({.shift = true}, t2 + base::Milliseconds(35))
          .tapped);
  EXPECT_FALSE(
      chord.OnModifiersChanged({}, t2 + base::Milliseconds(60)).tapped);
}

TEST(CommandRevealChordStateTest, FocusTransitionsSyncWithoutStrayTaps) {
  CommandRevealChordState chord;
  EXPECT_TRUE(
      chord.OnModifiersChanged({.command = true, .shift = true}, kStart).held);
  chord.ResetOnFocusLeft();
  EXPECT_FALSE(chord.held());

  // Returning via Cmd+Tab (only Command held) must not reveal.
  EXPECT_FALSE(chord.ResetOnFocusEntered({.command = true}));
  EXPECT_FALSE(chord.held());

  // Returning while Command+Shift are held reveals as a hold, never a tap.
  EXPECT_TRUE(chord.ResetOnFocusEntered({.command = true, .shift = true}));
  EXPECT_TRUE(chord.held());
  const auto released =
      chord.OnModifiersChanged({}, kStart + base::Milliseconds(40));
  EXPECT_FALSE(released.held);
  EXPECT_FALSE(released.tapped);
}

}  // namespace
}  // namespace ahoi
