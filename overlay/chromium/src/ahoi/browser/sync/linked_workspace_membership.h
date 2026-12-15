// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_SYNC_LINKED_WORKSPACE_MEMBERSHIP_H_
#define AHOI_BROWSER_SYNC_LINKED_WORKSPACE_MEMBERSHIP_H_

#include <map>
#include <vector>

#include "ahoi/browser/sync/sync_model.h"
#include "base/uuid.h"

namespace ahoi::sync {

// ADR 0015 (#31): which Profile carries a linked Workspace when devices
// disagree. There is no new sync field. A Workspace's membership in a
// Profile is its live record in that Profile's zone; joining writes it with
// `tombstone = false`, leaving tombstones it. Both stamp the record's
// `tombstone` field-group clock, so older apps, which merge that group
// field by field already, keep and return it unchanged.
struct LinkedWorkspaceClaim {
  base::Uuid workspace_id;
  // The zone's Profile id; invalid for the main Profile's zone.
  base::Uuid profile_id;
  // The merged `tombstone` field-group clock of the record in that zone.
  HlcStamp tombstone_clock;
  bool tombstone = false;
};

// Per Workspace the Profile that carries it (an invalid id: the main
// Profile). Only live claims compete; the newest `tombstone_clock` wins, and
// equal clocks go to the smaller Profile id (the main Profile first), so
// every device resolves the same way whatever the arrival order. A
// tombstone counts only inside its own zone, whose field merge already
// keeps it against an older live copy there, so a Workspace that left a
// Profile never returns to it through a stale record. A Workspace without a
// live claim is absent.
//
// The Companion applies this rule to the zones it lists. On the desktop the
// registry reconcile (session/linked_profile_runtime.h) still decides by the
// Profile that settled the Workspace first;
// ProfileSyncService::linked_workspace_claims() offers it each zone's claims,
// and deciding by them is open work (#31).
std::map<base::Uuid, base::Uuid> ResolveLinkedWorkspaceMembership(
    const std::vector<LinkedWorkspaceClaim>& claims);

// The claims of one zone: `workspaces` are its merged records and
// `profile_id` its Profile (invalid: the main Profile). A record without a
// valid `tombstone` clock makes no claim: its age is unknown, and an unknown
// claim must never move a Workspace.
std::vector<LinkedWorkspaceClaim> LinkedWorkspaceClaims(
    const base::Uuid& profile_id,
    const std::vector<WorkspaceRecord>& workspaces);

}  // namespace ahoi::sync

#endif  // AHOI_BROWSER_SYNC_LINKED_WORKSPACE_MEMBERSHIP_H_
