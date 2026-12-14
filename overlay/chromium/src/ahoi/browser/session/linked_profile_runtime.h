// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_LINKED_PROFILE_RUNTIME_H_
#define AHOI_BROWSER_SESSION_LINKED_PROFILE_RUNTIME_H_

#include <cstdint>
#include <optional>
#include <string>

#include "ahoi/browser/themes/space_theme.h"
#include "base/functional/callback_forward.h"
#include "base/uuid.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi::session {
struct LinkedWorkspace;
struct PendingWorkspaceConversion;
}  // namespace ahoi::session

// ADR 0015 (V6): Profile-bound flows for linked Workspaces. The pure rules
// are in linked_profile.h.

namespace ahoi::session {

// Keeps the registry members of the separated `profile` equal to its tree
// (MembersFromTree()). A no-op for a separated Profile that is not active
// yet. When this changed the registry, or `profile` is the main Profile,
// every other loaded separated Profile is reconciled once as well, so a
// Workspace released here settles in the Profile that received it.
void ReconcileLinkedProfileMembers(Profile* profile);

// Gives the linked Workspace `workspace_id` of the separated `profile` its
// process-wide `sort_key`, so a Workspace created in that Profile's window
// sits after the last one in the shared switcher instead of at its tree key.
void SetLinkedWorkspaceSortKey(Profile* profile,
                               const base::Uuid& workspace_id,
                               const std::string& sort_key);

// Presents the window of the separated Profile `profile_dir` in place of
// `source` (PresentIsolatedWorkspace()) and selects `workspace_id` in it once
// the Profile's Workspaces are ready. `done` gets the presented window.
void PresentIsolatedWorkspaceAt(
    const std::string& profile_dir,
    const base::Uuid& workspace_id,
    BrowserWindowInterface* source,
    base::OnceCallback<void(BrowserWindowInterface*)> done);

// V6-AK1: creates a Workspace in the existing separated Profile
// `profile_dir`, loading it if needed, and presents it there. It shares that
// Profile's logins, history, passwords and extensions with the Profile's
// other Workspaces and nothing with any other Profile. `done` gets false when
// the Profile cannot load or the Workspace cannot be created. `theme` is the
// V8 Space theme, stored reconciled with `accent_argb`.
void CreateWorkspaceInIsolatedProfile(const std::string& profile_dir,
                                      std::u16string name,
                                      std::u16string icon,
                                      std::optional<uint32_t> accent_argb,
                                      std::optional<themes::SpaceTheme> theme,
                                      std::string sort_key,
                                      BrowserWindowInterface* source,
                                      base::OnceCallback<void(bool)> done);

// V6.3 (#30) hand-overs between Profiles. A Workspace on its way into a
// separated Profile is a pending member there while it is in flight in this
// process; a pending member found without a hand-over in flight (a crash
// interrupted it) is dropped by the next reconcile, and the source keeps the
// Workspace.
void BeginLinkHandOver(const base::Uuid& workspace_id);
// Ends the hand-over after the source released `workspace_id`: its pending
// member settles in the Profile that received it.
void SettleLinkedWorkspace(const base::Uuid& workspace_id);
// Ends a failed hand-over without settling anything.
void EndLinkHandOver(const base::Uuid& workspace_id);

// Receiving side of "Mit Profil verknüpfen …": registers `member` pending in
// `profile_dir`, loads that Profile, imports `pending.structure` there and
// presents it in place of the window `source_id`, where the source's open
// temporary pages reopen. `pending.done` gets true after the import; on any
// failure the pending member is removed and it gets false.
void LinkIntoIsolatedProfile(const std::string& profile_dir,
                             LinkedWorkspace member,
                             PendingWorkspaceConversion pending,
                             BrowserWindowInterface* source);

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_LINKED_PROFILE_RUNTIME_H_
