// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/linked_workspace_membership.h"

#include <string>

#include "ahoi/browser/sync/sync_merge.h"

namespace ahoi::sync {

namespace {

// The main Profile's invalid id sorts first ("" < any UUID string).
std::string OrderKey(const base::Uuid& profile_id) {
  return profile_id.is_valid() ? profile_id.AsLowercaseString()
                               : std::string();
}

bool Wins(const LinkedWorkspaceClaim& candidate,
          const LinkedWorkspaceClaim& current) {
  if (candidate.tombstone_clock != current.tombstone_clock) {
    return candidate.tombstone_clock > current.tombstone_clock;
  }
  return OrderKey(candidate.profile_id) < OrderKey(current.profile_id);
}

}  // namespace

std::map<base::Uuid, base::Uuid> ResolveLinkedWorkspaceMembership(
    const std::vector<LinkedWorkspaceClaim>& claims) {
  std::map<base::Uuid, const LinkedWorkspaceClaim*> winners;
  for (const LinkedWorkspaceClaim& claim : claims) {
    if (claim.tombstone || !claim.workspace_id.is_valid()) {
      continue;
    }
    auto [it, inserted] = winners.emplace(claim.workspace_id, &claim);
    if (!inserted && Wins(claim, *it->second)) {
      it->second = &claim;
    }
  }
  std::map<base::Uuid, base::Uuid> result;
  for (const auto& [workspace_id, claim] : winners) {
    result.emplace(workspace_id, claim->profile_id);
  }
  return result;
}

std::vector<LinkedWorkspaceClaim> LinkedWorkspaceClaims(
    const base::Uuid& profile_id,
    const std::vector<WorkspaceRecord>& workspaces) {
  std::vector<LinkedWorkspaceClaim> claims;
  for (const WorkspaceRecord& workspace : workspaces) {
    const auto clock = workspace.field_versions.find("tombstone");
    if (clock != workspace.field_versions.end() &&
        IsValidSyncClock(clock->second)) {
      claims.push_back({.workspace_id = workspace.id,
                        .profile_id = profile_id,
                        .tombstone_clock = clock->second,
                        .tombstone = workspace.tombstone});
    }
  }
  return claims;
}

}  // namespace ahoi::sync
