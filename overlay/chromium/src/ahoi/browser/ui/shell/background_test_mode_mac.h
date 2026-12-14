// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_MAC_H_
#define AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_MAC_H_

namespace ahoi {

// Evaluates `--ahoi-background-test-mode` for the browser process and, when it
// qualifies (background_test_mode.h), turns this process into a test instance
// that never becomes the active application and keeps every window below the
// normal window level. A start without the switch returns at once and changes
// nothing; a request that does not qualify is logged and ignored.
//
// Must run on the main thread after NSApp exists and before the first window:
// -[AppController mainMenuCreated] is that point. Calling it again is a no-op.
void InstallBackgroundTestModeIfRequested();

// True once InstallBackgroundTestModeIfRequested() turned this process into a
// test instance on a qualifying throwaway data directory. E2E-only hooks ask
// this first.
bool IsBackgroundTestModeActive();

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_BACKGROUND_TEST_MODE_MAC_H_
