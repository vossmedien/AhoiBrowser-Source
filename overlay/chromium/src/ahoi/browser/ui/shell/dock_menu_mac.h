// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_DOCK_MENU_MAC_H_
#define AHOI_BROWSER_UI_SHELL_DOCK_MENU_MAC_H_

#if defined(__OBJC__)
@class NSMenu;
#else
class NSMenu;
#endif

namespace ahoi::workspace_window {

// The Dock menu's Workspaces (issue #81, P335), called from
// -[AppController applicationDockMenu:] (patch 0151). Appends a "Workspaces"
// section with one item per Workspace of the switcher (DockEntries()); an item
// opens its Workspace in a window (OpenDockEntry()). Returns false, and adds
// nothing, when no Workspace is known yet. The section of the menu AppKit
// holds follows later Workspace changes in place (#96).
bool AddWorkspaceItemsToDockMenu(NSMenu* menu);

}  // namespace ahoi::workspace_window

#endif  // AHOI_BROWSER_UI_SHELL_DOCK_MENU_MAC_H_
