// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_TRACKING_H_
#define AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_TRACKING_H_

#include <cstdint>
#include <optional>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi::last_window {

// Feeds last_window_reopen.h from the browser windows of the process.
// `restore_entry_id` is asked while the last window of a Profile closes and
// returns the id of the TabRestoreService entry recorded for exactly that
// window (none when it recorded nothing); the macOS app controller supplies it
// because it already owns the restore service's Dock and menu paths. Installs
// once; later calls do nothing. Requires the browser process.
void InstallReopenTracking(
    base::RepeatingCallback<std::optional<int32_t>(BrowserWindowInterface*)>
        restore_entry_id);

// The TabRestoreService entry id of the last normal window of `profile`,
// exactly once after it closed with its pages recorded and no window of the
// Profile opened since. The caller then restores that entry instead of opening
// an empty window. None before InstallReopenTracking().
std::optional<int32_t> ConsumeRestoreOnReopen(Profile* profile);

}  // namespace ahoi::last_window

#endif  // AHOI_BROWSER_UI_SHELL_LAST_WINDOW_REOPEN_TRACKING_H_
