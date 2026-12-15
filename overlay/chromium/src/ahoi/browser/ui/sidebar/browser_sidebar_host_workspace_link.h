// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_
#define AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_

#include <string>

#include "ahoi/browser/session/linked_profile.h"
#include "base/uuid.h"

class Profile;

namespace views {
class View;
}  // namespace views

namespace ahoi::sidebar {

// What deleting `workspace_id` of `profile` removes, judged by the registry and
// the Profile's whole tree (session::PlanLinkedWorkspaceDeletion()).
session::LinkedWorkspaceDeletion PlanWorkspaceDeletion(
    Profile* profile,
    const base::Uuid& workspace_id);

// Starts deleting `profile` only when `PlanWorkspaceDeletion` still permits
// `kDeleteProfile` within `confirmed`, and re-checks the same bound after the
// async before-unload prompt so a Workspace arriving via sync is never lost.
bool DeleteConfirmedWorkspaceProfile(
    Profile* profile,
    const base::Uuid& workspace_id,
    session::LinkedWorkspaceDeletion confirmed);

// ADR 0015 (V6.2): the line of the delete question that says what happens to
// the separated `profile`. Returns the plan it names.
session::LinkedWorkspaceDeletion AddWorkspaceDeletionBody(
    views::View* contents,
    Profile* profile,
    const base::Uuid& workspace_id);

// ADR 0015 (#30): the confirmation of linking `workspace_id` of `profile`
// into the separated Profile `target_dir`, or of unlinking it from its
// separated Profile when `target_dir` is empty. It names the Profiles, says
// that logins do not move and, when the source Profile loses its last
// Workspace, that this Profile is deleted with its data (K3). Returns the
// plan the text names; unlinking never names a deletion.
session::LinkedWorkspaceDeletion AddWorkspaceLinkBody(
    views::View* contents,
    Profile* profile,
    const base::Uuid& workspace_id,
    const std::string& target_dir);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_BROWSER_SIDEBAR_HOST_WORKSPACE_LINK_H_
