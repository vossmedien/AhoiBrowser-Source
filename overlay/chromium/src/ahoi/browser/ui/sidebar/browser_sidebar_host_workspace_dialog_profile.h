// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_DIALOG_PROFILE_H_
#define AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_DIALOG_PROFILE_H_

#include <string>
#include <vector>

namespace views {
class Combobox;
class View;
}  // namespace views

// ADR 0015 (V6-AK1): the Profile a new fully separated Workspace goes to.
// Split from browser_sidebar_host_workspace_dialog.cc (source line budget).

namespace ahoi::sidebar {

// Adds "Profil: Neues Profil | <vorhandene getrennte Profile>" to the
// creation dialog when at least one separated Profile can take a Workspace,
// and returns the choice (nullptr otherwise). `profile_dirs` receives the
// Profile directory of each item; the first item, a new Profile, has none.
views::Combobox* AddWorkspaceProfileChoice(
    views::View* contents,
    std::vector<std::string>* profile_dirs);

// The Profile directory the choice names, or empty for a new Profile.
std::string SelectedWorkspaceProfile(
    const views::Combobox* choice,
    const std::vector<std::string>& profile_dirs);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_DIALOG_PROFILE_H_
