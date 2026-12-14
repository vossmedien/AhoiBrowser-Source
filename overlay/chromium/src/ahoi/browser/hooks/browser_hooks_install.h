// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_HOOKS_BROWSER_HOOKS_INSTALL_H_
#define AHOI_BROWSER_HOOKS_BROWSER_HOOKS_INSTALL_H_

namespace ahoi::hooks {

// Points every browser-process hook in ahoi_hooks.h at its overlay
// implementation. Called from the ChromeContentBrowserClient constructor,
// which runs before any browser window, menu or extension UI exists.
// Idempotent; later calls change nothing.
void InstallBrowserHooks();

}  // namespace ahoi::hooks

#endif  // AHOI_BROWSER_HOOKS_BROWSER_HOOKS_INSTALL_H_
