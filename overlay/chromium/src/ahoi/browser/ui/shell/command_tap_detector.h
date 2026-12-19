// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_
#define AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_

#include <optional>

#include "base/time/time.h"

namespace ahoi {

// Recognizes a lone tap of the reveal modifier chord (Command+Shift): a quick
// press and release with nothing else in between. Everything that makes the
// press part of a shortcut, a modified click or an app switch must call
// Interrupt(), so ordinary use of the modifiers never counts as a tap.
class CommandTapDetector final {
 public:
  // Longer presses are holds: those reveal the surface only while held.
  static constexpr base::TimeDelta kMaxTapDuration = base::Milliseconds(350);

  void OnPressed(base::TimeTicks now);
  void Interrupt();

  // Returns true when this release completes a tap. A release ends the press
  // either way.
  bool OnReleased(base::TimeTicks now);

 private:
  std::optional<base::TimeTicks> pressed_at_;
};

// Modifier flags relevant to the Command+Shift address bar reveal chord.
struct CommandRevealModifiers {
  bool command = false;
  bool shift = false;
  // Disqualifying modifiers such as Control or Option.
  bool other = false;
};

struct CommandRevealTransition {
  bool held = false;
  bool tapped = false;
};

// Tracks Command+Shift hold and tap transitions across staggered modifier
// events. Lone Command or lone Shift never reveals the surface. Any key,
// mouse press, or extra modifier (Control/Option) while either reveal
// modifier is down cancels the current chord until both Command and Shift are
// released, preventing Cmd+Shift+<key> shortcuts and fast typing rollovers
// from revealing or pinning the address bar.
class CommandRevealChordState final {
 public:
  CommandRevealTransition OnModifiersChanged(CommandRevealModifiers modifiers,
                                             base::TimeTicks now);

  // Called on key-down or mouse-down events. Returns true when an active
  // reveal hold was dropped and callers should release the held lease.
  bool OnOtherInput();

  void ResetOnFocusLeft();

  // Synchronizes with the current modifier state when focus enters the window.
  // Never reports a tap, even if Command+Shift is released immediately after.
  bool ResetOnFocusEntered(CommandRevealModifiers modifiers);

  bool held() const { return chord_held_; }

 private:
  CommandTapDetector detector_;
  bool chord_held_ = false;
  bool any_reveal_modifier_down_ = false;
  bool chord_interrupted_ = false;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_
