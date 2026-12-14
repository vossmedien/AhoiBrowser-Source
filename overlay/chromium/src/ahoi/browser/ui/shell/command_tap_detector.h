// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_
#define AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_

#include <optional>

#include "base/time/time.h"

namespace ahoi {

// Recognizes a lone tap of the Command key: a quick press and release with
// nothing else in between. Everything that makes the press part of a shortcut,
// a Command-click or an app switch must call Interrupt(), so ordinary use of
// the modifier never counts as a tap.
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

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_COMMAND_TAP_DETECTOR_H_
