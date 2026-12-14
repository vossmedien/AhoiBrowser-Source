// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SESSION_ISOLATED_PROFILE_REGISTRY_H_
#define AHOI_BROWSER_SESSION_ISOLATED_PROFILE_REGISTRY_H_

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/uuid.h"

class PrefRegistrySimple;
class PrefService;

namespace ahoi::session {

// ADR 0011 level `isolated`, extended by ADR 0015: a fully separated Profile
// carries one or more linked Workspaces. This Local State list maps the
// Profile directory to the Workspaces it carries, so a Workspace can be
// seeded before the Profile's first tree commit, found by the process-wide
// directory (step 2) and cleaned up after a crash. It holds presentation
// only, never website data. Entries written before ADR 0015 carry exactly
// one Workspace and are read unchanged (V6-AK8).
inline constexpr char kIsolatedProfilesPref[] = "ahoi.isolated_profiles";
// Directory of the Profile whose window was presented by the last hand-over
// (ADR 0011 step 2); after a restart the other Profiles' windows in the same
// frame are hidden behind it again. Empty when no hand-over is active.
inline constexpr char kPresentedProfileDirPref[] =
    "ahoi.isolated_profiles_presented_dir";

enum class IsolatedProfileState {
  // Registered; the Profile's tree has not yet persisted the seeded Workspace.
  kCreating = 0,
  kActive = 1,
  // Deletion confirmed; Chromium's profile deletion is running or resumes.
  kDeleting = 2,
  // Handoff 052: created to receive an existing Workspace of the main Profile
  // (same Workspace id). Not openable until the import finished; after an
  // interrupted conversion the Profile is deleted and the source stays.
  kConverting = 3,
};

// ADR 0015: one Workspace carried by a separated Profile.
struct LinkedWorkspace {
  base::Uuid workspace_id;
  std::u16string name;
  std::u16string icon;
  std::optional<uint32_t> accent_argb;
  // Position in the process-wide Workspace order (workspace_directory_order.h).
  std::string sort_key;
  // Registered before its structure reached the Profile's tree (created in
  // or linked into the Profile). Not openable; the Profile's SessionBridge
  // clears the flag once its tree carries the Workspace and drops the member
  // when no import is waiting for it any more (crash during the hand-over).
  bool pending = false;

  bool operator==(const LinkedWorkspace&) const = default;
};

struct IsolatedProfileEntry {
  // Base name of the Profile directory inside the user data directory.
  std::string profile_dir;
  // The Profile's identity: the id of the Workspace it was created for. The
  // sync namespace, the CloudKit zone and the Mobile data store are keyed by
  // it (ADR 0015), so it never changes, even after that Workspace left.
  base::Uuid workspace_id;
  // Presentation of the founding Workspace while the entry is in the 1:1
  // form (`workspaces` empty); with an explicit member list they mirror its
  // first member for readers written before ADR 0015.
  std::u16string name;
  std::u16string icon;
  std::optional<uint32_t> accent_argb;
  IsolatedProfileState state = IsolatedProfileState::kCreating;
  // Position in the process-wide Workspace order, in the same key space as
  // the main Profile's Workspace `sort_key` (workspace_directory_order.h).
  // Empty for entries written before step 2; they follow all keyed ones.
  std::string sort_key;
  // ADR 0015: the Profile's own user-visible name. Empty for 1:1 entries,
  // which are named after their Workspace (IsolatedProfileName()).
  std::u16string profile_name;
  // ADR 0015: every Workspace of the Profile. nullopt is the 1:1 form, whose
  // only Workspace is `workspace_id` with the presentation above. Use
  // IsolatedProfileMembers() instead of reading either form directly.
  std::optional<std::vector<LinkedWorkspace>> workspaces;

  bool operator==(const IsolatedProfileEntry&) const = default;
};

// The Workspaces `entry` carries, pending ones included, in stored order.
std::vector<LinkedWorkspace> IsolatedProfileMembers(
    const IsolatedProfileEntry& entry);
// Members that are not pending: the Workspaces a switcher may open.
std::vector<LinkedWorkspace> OpenableIsolatedProfileMembers(
    const IsolatedProfileEntry& entry);
// The user-visible Profile name (V6-AK6).
std::u16string IsolatedProfileName(const IsolatedProfileEntry& entry);

void RegisterIsolatedProfileLocalState(PrefRegistrySimple* registry);

// Entries in stored order. Malformed entries are skipped, never repaired.
std::vector<IsolatedProfileEntry> GetIsolatedProfiles(
    const PrefService* local_state);
std::optional<IsolatedProfileEntry> FindIsolatedProfile(
    const PrefService* local_state,
    std::string_view profile_dir);
// The entry carrying `workspace_id` as a member (any state, pending members
// included), or nullopt. Link routing resolves its logical Workspace targets
// to a Profile through this lookup.
std::optional<IsolatedProfileEntry> FindIsolatedProfileByWorkspaceId(
    const PrefService* local_state,
    const base::Uuid& workspace_id);
// The entry whose Profile identity (`workspace_id`) is `profile_id`, whether
// or not that Workspace is still a member. Sync zones are keyed by it.
std::optional<IsolatedProfileEntry> FindIsolatedProfileByProfileId(
    const PrefService* local_state,
    const base::Uuid& profile_id);

// Fails for an invalid entry, a directory or Profile id already listed, or a
// settled member Workspace another entry already carries settled.
bool AddIsolatedProfile(PrefService* local_state,
                        const IsolatedProfileEntry& entry);
// ADR 0015 membership. Adding a settled member fails when another entry
// carries it settled, and any add fails while the entry is being deleted.
// Removing the last member leaves a Profile without Workspaces, which only
// the deletion path may do (its Profile is deleted next).
bool AddWorkspaceToIsolatedProfile(PrefService* local_state,
                                   std::string_view profile_dir,
                                   const LinkedWorkspace& workspace);
bool RemoveWorkspaceFromIsolatedProfile(PrefService* local_state,
                                        std::string_view profile_dir,
                                        const base::Uuid& workspace_id);
// Replaces the member list (the Profile's tree reconciles it). A member
// settled in another entry is left out: one Profile carries a Workspace at a
// time. A single non-pending member equal to the Profile id is stored in the
// 1:1 form, so such entries stay byte-for-byte unchanged (V6-AK8). Returns
// false when nothing changed or the entry cannot be written.
bool SetIsolatedProfileMembers(PrefService* local_state,
                               std::string_view profile_dir,
                               std::vector<LinkedWorkspace> members);
// Ends a hand-over: the pending member becomes the settled one. The source
// must have released the Workspace first, or this fails and the member stays
// pending.
bool FinishIsolatedProfileMember(PrefService* local_state,
                                 std::string_view profile_dir,
                                 const base::Uuid& workspace_id);
bool SetIsolatedProfileName(PrefService* local_state,
                            std::string_view profile_dir,
                            std::u16string profile_name);

bool SetIsolatedProfileState(PrefService* local_state,
                             std::string_view profile_dir,
                             IsolatedProfileState state);
bool RemoveIsolatedProfile(PrefService* local_state,
                           std::string_view profile_dir);

// Startup sweep: drops entries whose Profile no longer exists (deleted, or a
// creation that crashed before Chromium registered the Profile). Returns the
// removed directory names.
std::vector<std::string> RemoveIsolatedProfilesNotIn(
    PrefService* local_state,
    const std::set<std::string>& existing_profile_dirs);

// WS-ISO-15: directories of entries not `active` whose Profile Chromium does
// not know. A creation or conversion that crashed after registering the
// Workspace but before the Profile attributes were committed, or a deletion
// Chromium did not finish on disk, may have left a Profile directory behind
// that Chromium never looks at again. The sweep marks such an entry
// `deleting` and removes the directory before the entry, so the entry is
// the crash journal of the cleanup.
std::vector<std::string> UnregisteredIsolatedProfileDirs(
    const PrefService* local_state,
    const std::set<std::string>& existing_profile_dirs);

}  // namespace ahoi::session

#endif  // AHOI_BROWSER_SESSION_ISOLATED_PROFILE_REGISTRY_H_
