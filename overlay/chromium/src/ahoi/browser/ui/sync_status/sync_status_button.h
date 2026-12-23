// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_BUTTON_H_
#define AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_BUTTON_H_

#include <memory>

class BrowserWindowInterface;

namespace views {
class View;
}

namespace ahoi {

// A cloud with a colored dot at the end of the toolbar. It appears while Ahoi
// Sync is on and opens a small panel with the state, the user's devices and
// the way to the settings. Null when the window's Profile has no sync service,
// such as a private window.
std::unique_ptr<views::View> CreateSyncStatusButton(
    BrowserWindowInterface* browser);

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_BUTTON_H_
