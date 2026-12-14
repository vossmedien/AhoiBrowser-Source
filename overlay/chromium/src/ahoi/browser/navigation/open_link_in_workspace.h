// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_H_
#define AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/uuid.h"

// ADR 0015 F2 (#67): the link context menu's "Link in anderem Workspace
// öffnen". Pure rules; the menu (open_link_in_workspace_menu.h) and the Quick
// Window (link_routing_dispatch.h) are wired elsewhere.
namespace ahoi::navigation {

// Command ids of the submenu, a range chrome_command_ids.h does not use, so
// they never collide with Chromium's context menu items.
inline constexpr int kOpenLinkInWorkspaceSubmenuCommandId = 52600;
inline constexpr int kOpenLinkInWorkspaceFirstCommandId = 52601;
inline constexpr int kOpenLinkInWorkspaceMaxItems = 98;

// One Workspace a link could open in, in the process-wide order.
struct LinkWorkspaceCandidate {
  base::Uuid workspace_id;
  std::u16string name;
  // Its emoji and colour, for its mark in the menu (#110).
  std::u16string icon;
  std::optional<uint32_t> accent_argb;
  // A linked Workspace of a separated Profile, named `profile_name`.
  bool separated = false;
  std::u16string profile_name;
  // Its pages use their own website sessions inside the main Profile.
  bool own_website_sessions = false;

  bool operator==(const LinkWorkspaceCandidate&) const = default;
};

// Every candidate except the page's own Workspace and Workspaces with their
// own website sessions: a Quick Window has no Workspace binding and carries
// only its Profile's shared session, so it could not keep theirs. At most
// kOpenLinkInWorkspaceMaxItems, in order.
std::vector<LinkWorkspaceCandidate> LinkWorkspaceMenuTargets(
    const std::vector<LinkWorkspaceCandidate>& candidates,
    const std::optional<base::Uuid>& source_workspace);

std::u16string OpenLinkInWorkspaceSubmenuLabel(bool german);
// "Recherche – Profil „Kunde A“" for a separated Workspace, the plain name
// for one of the main Profile (V6-AK6).
std::u16string LinkWorkspaceMenuLabel(const LinkWorkspaceCandidate& target,
                                      bool german);
// "Ahoi Quick Window · Recherche · Profil Kunde A"; without a Profile name
// "Ahoi Quick Window · Recherche"; without a Workspace name just `base`.
std::u16string LinkQuickWindowTitle(const std::u16string& base,
                                    const std::u16string& workspace_name,
                                    const std::u16string& profile_name,
                                    bool german);

}  // namespace ahoi::navigation

#endif  // AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_H_
