// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WINDOW_MENU_MAC_H_
#define AHOI_BROWSER_UI_SHELL_WINDOW_MENU_MAC_H_

#if defined(__OBJC__)
@class NSMenu;
#else
class NSMenu;
#endif

namespace ahoi::window_level {

// Inserts "Immer im Vordergrund" (Control+Command+A) and "Alle Fenster
// zusammenführen" into the Window menu after the item tagged `anchor_tag`
// (#81, P221/P223). Both run as Chromium commands (`commandDispatch:` with
// the command id as tag), so the browser window validates them and shows the
// checkmark of the always-on-top state. Does nothing without the anchor.
void AddWindowMenuItems(NSMenu* window_menu,
                        int anchor_tag,
                        int always_on_top_command,
                        int merge_all_windows_command);

}  // namespace ahoi::window_level

#endif  // AHOI_BROWSER_UI_SHELL_WINDOW_MENU_MAC_H_
