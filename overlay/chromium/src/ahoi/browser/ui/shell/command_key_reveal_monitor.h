// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_COMMAND_KEY_REVEAL_MONITOR_H_
#define AHOI_BROWSER_UI_SHELL_COMMAND_KEY_REVEAL_MONITOR_H_

#include <memory>

#include "base/functional/callback.h"
#include "ui/gfx/native_ui_types.h"

namespace ahoi {

// Observes AppKit's local events for one browser window and reports whether
// its Command+Shift chord is held and when it was tapped on its own. It watches
// input only: it never becomes first responder, changes key status, consumes
// an event or opens the omnibox popup.
class CommandKeyRevealMonitor final {
 public:
  // Runs on the main thread: true while Command+Shift are held together, false
  // once released or interrupted by another key/modifier. The current state is
  // reported once on construction.
  using HeldChangedCallback = base::RepeatingCallback<void(bool)>;

  // `window` is observed but not retained; the monitor must be destroyed
  // while that window still exists. `tapped` runs on the main thread after a
  // lone Command+Shift tap, before the release is reported to `held_changed`.
  CommandKeyRevealMonitor(gfx::NativeWindow window,
                          HeldChangedCallback held_changed,
                          base::RepeatingClosure tapped);
  CommandKeyRevealMonitor(const CommandKeyRevealMonitor&) = delete;
  CommandKeyRevealMonitor& operator=(const CommandKeyRevealMonitor&) = delete;
  ~CommandKeyRevealMonitor();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_COMMAND_KEY_REVEAL_MONITOR_H_
