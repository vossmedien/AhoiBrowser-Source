// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WORKSPACE_WINDOW_H_
#define AHOI_BROWSER_UI_SHELL_WORKSPACE_WINDOW_H_

#include <optional>
#include <string>
#include <vector>

#include "base/uuid.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi::workspace_window {

// Opening a Workspace in a window of its own (issue #81: R11 ⌘-click in the
// Workspace menu, P335 Dock menu). The Workspace is selected in the new
// window before anything loads there, so its pages run in that Workspace's
// website session and no session of another Workspace is touched
// (docs/PRODUCT_PRINCIPLES.md, "Workspace accounts").

// Opens `workspace_id` of `profile` in a new normal window and shows it.
// Returns nullptr, and opens nothing, for an off-the-record Profile, before
// the Profile's Workspaces are loaded, or for an unknown Workspace.
BrowserWindowInterface* OpenInNewWindow(Profile* profile,
                                        const base::Uuid& workspace_id);

// Brings a visible normal window of `profile` that already shows
// `workspace_id` to the front, else behaves like OpenInNewWindow().
BrowserWindowInterface* ShowInWindow(Profile* profile,
                                     const base::Uuid& workspace_id);

// One Workspace of the process-wide switcher, as the Dock menu lists it.
struct DockEntry {
  std::u16string title;
  base::Uuid workspace_id;
  // Empty for a Workspace of the main Profile, else the Profile directory of
  // a fully separated Workspace.
  std::string profile_dir;

  bool operator==(const DockEntry&) const = default;
};

// The switcher's Workspaces in its order (session/workspace_directory_order.h).
// The main Profile's Workspaces are listed only while `main_profile` is
// loaded; fully separated Workspaces come from local state and are always
// listed.
std::vector<DockEntry> DockEntries(Profile* main_profile);

// Opens `entry`: a main-Profile Workspace through ShowInWindow() once the
// main Profile is loaded and its Workspaces are ready, a fully separated
// Workspace by presenting its Profile's window. Never hides another window;
// a window hidden by a hand-over stays hidden until the user switches back.
void OpenDockEntry(const DockEntry& entry);

// The Dock menu title of a fully separated Workspace names its Profile, like
// the Workspace menu (ADR 0011/0015, V6-AK6). `separated_profile_name` is
// nullopt for a Workspace of the main Profile.
std::u16string DockEntryTitle(
    const std::u16string& name,
    const std::optional<std::u16string>& separated_profile_name,
    bool german);

}  // namespace ahoi::workspace_window

#endif  // AHOI_BROWSER_UI_SHELL_WORKSPACE_WINDOW_H_
