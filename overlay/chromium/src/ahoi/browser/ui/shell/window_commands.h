// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WINDOW_COMMANDS_H_
#define AHOI_BROWSER_UI_SHELL_WINDOW_COMMANDS_H_

#include <cstddef>

class BrowserWindowInterface;

namespace ahoi::window_commands {

// The Window menu's "Alle Fenster zusammenführen" (issue #81, P221), run by
// BrowserCommandController for IDC_AHOI_MERGE_ALL_WINDOWS.
//
// Every page, split and tab group of the other visible normal windows of
// `target`'s Profile moves into `target` through Chromium's own window move
// (chrome::MoveTabsToExistingWindow), which detaches and inserts the same
// tabs and keeps split and group collections whole. Ahoi's session bridge
// keeps each moved tab's Workspace and tree node, so Workspace, folder and
// split of every row stay as they were; the emptied windows are closed.
// Other Profiles (incognito, fully separated Workspaces) are never touched,
// see window_merge_plan.h. The tab that was active in `target` stays active.
bool CanMergeAllWindows(BrowserWindowInterface* target);

// Returns the number of windows merged into `target`.
size_t MergeAllWindows(BrowserWindowInterface* target);

}  // namespace ahoi::window_commands

#endif  // AHOI_BROWSER_UI_SHELL_WINDOW_COMMANDS_H_
