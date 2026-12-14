// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/open_link_in_workspace.h"

#include "ahoi/browser/session/linked_profile.h"

namespace ahoi::navigation {

std::vector<LinkWorkspaceCandidate> LinkWorkspaceMenuTargets(
    const std::vector<LinkWorkspaceCandidate>& candidates,
    const std::optional<base::Uuid>& source_workspace) {
  std::vector<LinkWorkspaceCandidate> targets;
  for (const LinkWorkspaceCandidate& candidate : candidates) {
    if (targets.size() >= static_cast<size_t>(kOpenLinkInWorkspaceMaxItems)) {
      break;
    }
    if (!candidate.workspace_id.is_valid() ||
        candidate.own_website_sessions ||
        candidate.workspace_id == source_workspace) {
      continue;
    }
    targets.push_back(candidate);
  }
  return targets;
}

std::u16string OpenLinkInWorkspaceSubmenuLabel(bool german) {
  return german ? u"Link in anderem Workspace öffnen"
                : u"Open Link in Another Workspace";
}

std::u16string LinkWorkspaceMenuLabel(const LinkWorkspaceCandidate& target,
                                      bool german) {
  if (!target.separated) {
    return target.name;
  }
  return target.name +
         session::WorkspaceLevelSuffix(session::WorkspaceLevel::kSeparated,
                                       target.profile_name, german);
}

std::u16string LinkQuickWindowTitle(const std::u16string& base,
                                    const std::u16string& workspace_name,
                                    const std::u16string& profile_name,
                                    bool german) {
  std::u16string title = base;
  if (workspace_name.empty()) {
    return title;
  }
  title += u" · " + workspace_name;
  if (!profile_name.empty()) {
    title += u" · " +
             session::WorkspaceProfileLine(session::WorkspaceLevel::kSeparated,
                                           profile_name, german);
  }
  return title;
}

}  // namespace ahoi::navigation
