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

}  // namespace ahoi
