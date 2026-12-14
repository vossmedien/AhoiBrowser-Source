// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_
#define AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_

#include <string>

#include "base/uuid.h"

class Profile;

namespace views {
class View;
}  // namespace views

namespace ahoi::sidebar {

// ADR 0015 (#30): the confirmation of linking `workspace_id` of `profile`
// into the separated Profile `target_dir`, or of unlinking it from its
// separated Profile when `target_dir` is empty. It names the Profiles, says
// that logins do not move and, when the source Profile loses its last
// Workspace, that this Profile is deleted with its data (K3).
void AddWorkspaceLinkBody(views::View* contents,
                          const Profile* profile,
                          const base::Uuid& workspace_id,
                          const std::string& target_dir);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_
