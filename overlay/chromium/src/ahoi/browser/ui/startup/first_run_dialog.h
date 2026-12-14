// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_STARTUP_FIRST_RUN_DIALOG_H_
#define AHOI_BROWSER_UI_STARTUP_FIRST_RUN_DIALOG_H_

class BrowserWindowInterface;

namespace ahoi::startup {

// What the startup path knows about the launch that created `browser`.
struct FirstRunLaunch {
  // Chromium found no first-run sentinel: the data directory was empty.
  bool is_first_run = false;
  bool is_process_startup = false;
  // The launch names what to open (a URL, a file, an app).
  bool has_explicit_command_line_intent = false;
};

// Starts the first-run setup in `browser` if the launch and the profile
// qualify (see ShouldShowFirstRun). The setup is at most three window-modal
// steps; each can be skipped. Returns whether the first step is showing.
// Nothing is written and nothing is imported unless a step is accepted.
bool MaybeShowFirstRun(BrowserWindowInterface* browser,
                       const FirstRunLaunch& launch);

}  // namespace ahoi::startup

#endif  // AHOI_BROWSER_UI_STARTUP_FIRST_RUN_DIALOG_H_
