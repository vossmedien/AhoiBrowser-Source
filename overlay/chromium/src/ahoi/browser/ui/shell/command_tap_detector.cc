// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/command_tap_detector.h"

namespace ahoi {

void CommandTapDetector::OnPressed(base::TimeTicks now) {
  pressed_at_ = now;
}

void CommandTapDetector::Interrupt() {
  pressed_at_.reset();
}

bool CommandTapDetector::OnReleased(base::TimeTicks now) {
  const bool is_tap =
      pressed_at_.has_value() && now - *pressed_at_ <= kMaxTapDuration;
  pressed_at_.reset();
  return is_tap;
}

CommandRevealTransition CommandRevealChordState::OnModifiersChanged(
    CommandRevealModifiers modifiers,
    base::TimeTicks now) {
  const bool any_reveal = modifiers.command || modifiers.shift;
  const bool both_down = modifiers.command && modifiers.shift;
  any_reveal_modifier_down_ = any_reveal;

  if (!any_reveal) {
    chord_interrupted_ = false;
  }
  if (modifiers.other) {
    detector_.Interrupt();
    if (any_reveal) {
      chord_interrupted_ = true;
    }
  }

  const bool next_held = both_down && !modifiers.other && !chord_interrupted_;
  if (next_held && !chord_held_) {
    detector_.OnPressed(now);
  }
  const bool released = !next_held && chord_held_;
  chord_held_ = next_held;
  const bool tapped = released && detector_.OnReleased(now);
  return {.held = chord_held_, .tapped = tapped};
}

bool CommandRevealChordState::OnOtherInput() {
  detector_.Interrupt();
  if (any_reveal_modifier_down_) {
    chord_interrupted_ = true;
  }
  if (!chord_held_) {
    return false;
  }
  chord_held_ = false;
  return true;
}

void CommandRevealChordState::ResetOnFocusLeft() {
  detector_.Interrupt();
  chord_held_ = false;
  any_reveal_modifier_down_ = false;
  chord_interrupted_ = false;
}

bool CommandRevealChordState::ResetOnFocusEntered(
    CommandRevealModifiers modifiers) {
  detector_.Interrupt();
  any_reveal_modifier_down_ = modifiers.command || modifiers.shift;
  chord_interrupted_ = any_reveal_modifier_down_ && modifiers.other;
  chord_held_ = modifiers.command && modifiers.shift && !modifiers.other;
  return chord_held_;
}

}  // namespace ahoi
