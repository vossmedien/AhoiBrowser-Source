// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_LINKED_PROFILE_H_
#define AHOI_BROWSER_SESSION_LINKED_PROFILE_H_

#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "base/uuid.h"

// ADR 0015 (V6): linked Workspaces share one separated Profile. Pure rules
// over the registry; the Profile-bound flows live in linked_profile_runtime.

namespace ahoi::session {

// The member list a separated Profile's tree implies (V6.1). Registered
// members keep their process-wide `sort_key` and their pending flag (the
// founding Workspace's tree key is "0", see the conversion); their
// presentation follows the tree. Tree Workspaces not yet registered (created
// in the Profile's own window, or received through the Profile's sync zone)
// join with their tree key. A registered member missing from the tree left
// the Profile unless it is still pending.
std::vector<LinkedWorkspace> MembersFromTree(
    const IsolatedProfileEntry& entry,
    const std::vector<tab_tree::Workspace>& tree);

// One openable Workspace of a separated Profile, for flat lists (switcher,
// command bar, Dock, link routing). `profile_dir` and `profile_name` name
// the Profile it shares logins with.
struct OpenableLinkedWorkspace {
  std::string profile_dir;
  std::u16string profile_name;
  LinkedWorkspace workspace;

  bool operator==(const OpenableLinkedWorkspace&) const = default;
};
// Every openable member of `entries`, Profile by Profile in member order.
std::vector<OpenableLinkedWorkspace> FlattenOpenableMembers(
    const std::vector<IsolatedProfileEntry>& entries);

// The openable member `workspace_id` of `entry` (settled, not pending), or
// nullopt; a pending or departed Workspace is not opened in this Profile.
std::optional<LinkedWorkspace> FindOpenableMember(
    const IsolatedProfileEntry& entry,
    const base::Uuid& workspace_id);

// V6.2 (#29): what deleting `workspace_id` in a Profile removes. Only the
// last Workspace of a separated Profile takes the Profile with it; a pending
// member (a Workspace still arriving) keeps the Profile. So does any other
// live Workspace of the Profile's `tree`: the registry leaves out one that is
// settled in another Profile, but this copy may hold edits that one lacks
// (#31). Without a listed Workspace the Profile leaves every Workspace list
// and stays reachable through the system's Profiles menu (kKeepProfile). A
// Workspace of the main Profile (`entry` nullopt) is removed with its
// structure only.
enum class LinkedWorkspaceDeletion {
  kStructureOnly,
  kKeepProfile,
  kDeleteProfile,
};
LinkedWorkspaceDeletion PlanLinkedWorkspaceDeletion(
    const std::optional<IsolatedProfileEntry>& entry,
    const std::vector<tab_tree::Workspace>& tree,
    const base::Uuid& workspace_id);
// What may happen after the user confirmed `confirmed` and the plan is now
// `current`: a Profile is never deleted unless the user agreed to exactly
// that, whatever left its tree since the question.
LinkedWorkspaceDeletion LimitToConfirmedDeletion(
    LinkedWorkspaceDeletion confirmed,
    LinkedWorkspaceDeletion current);
// The confirmation line for deleting a Workspace of the separated Profile
// `profile_name`: the last one names every kind of data deleted with the
// Profile, any other one says the Profile's data stay for the others.
std::u16string LinkedWorkspaceDeletionText(LinkedWorkspaceDeletion deletion,
                                           const std::u16string& profile_name,
                                           bool german);
// Follows any confirmation that ends in kKeepProfile: why the Profile stays
// and where it is opened and deleted from then on. `menu_name` is its name in
// the Profiles menu.
std::u16string KeptProfileHint(const std::u16string& menu_name, bool german);

// The Workspace a separated Profile's tree starts with: its first member,
// pending or not (a 1:1 entry's is the Profile id itself).
LinkedWorkspace FoundingWorkspace(const IsolatedProfileEntry& entry);

// V6.3 (#30): the confirmation of "Mit Profil verknüpfen …". It says that
// logins do not move and, when the Workspace is the last of the separated
// Profile `source_profile_name` (empty: the main Profile), that this Profile
// is deleted with its data (K3).
std::u16string LinkWorkspaceConfirmation(
    const std::u16string& target_profile_name,
    const std::u16string& source_profile_name,
    bool source_profile_deleted,
    bool german);
// V6.3 (#30, K3): the confirmation of "Verknüpfung lösen".
std::u16string UnlinkWorkspaceConfirmation(const std::u16string& profile_name,
                                           bool german);

// A separated Profile a new Workspace may join (V6-AK1): active, not being
// deleted or converted, in registry order.
struct LinkableProfile {
  std::string profile_dir;
  std::u16string name;
  size_t workspace_count = 0;

  bool operator==(const LinkableProfile&) const = default;
};
std::vector<LinkableProfile> LinkableProfiles(
    const std::vector<IsolatedProfileEntry>& entries);

// The level a switcher row names (V6-AK6): every Workspace that is not
// shared names its Profile.
enum class WorkspaceLevel {
  kShared,
  kOwnWebsiteSessions,
  kSeparated,
};
// Suffix after a Workspace name in menus and the sidebar, empty for kShared:
// " – Profil „Kunde A“" for a separated one, " – Eigene Website-Sitzungen
// (Hauptprofil)" for one with its own website sessions in the main Profile.
std::u16string WorkspaceLevelSuffix(WorkspaceLevel level,
                                    const std::u16string& profile_name,
                                    bool german);
// The Profile line shown under the Workspace name in the sidebar header,
// empty for kShared.
std::u16string WorkspaceProfileLine(WorkspaceLevel level,
                                    const std::u16string& profile_name,
                                    bool german);

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_LINKED_PROFILE_H_
