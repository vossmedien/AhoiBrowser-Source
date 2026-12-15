// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/linked_workspace_membership.h"

#include <map>
#include <utility>
#include <vector>

#include "ahoi/browser/sync/sync_merge.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

constexpr char kWorkspace[] = "1c2d3e4f-5a6b-4c7d-8e9f-a0b1c2d3e4f5";
constexpr char kProfileA[] = "2d3e4f5a-6b7c-4d8e-9fa0-b1c2d3e4f5a6";
constexpr char kProfileB[] = "3e4f5a6b-7c8d-4e9f-a0b1-c2d3e4f5a6b7";

HlcStamp At(int64_t time, const char* device = "mac") {
  return {.physical_time_us = time, .logical = 0, .device_tiebreak = device};
}

LinkedWorkspaceClaim Claim(const char* profile,
                           HlcStamp clock,
                           bool tombstone = false) {
  return {.workspace_id = base::Uuid::ParseLowercase(kWorkspace),
          .profile_id = profile ? base::Uuid::ParseLowercase(profile)
                                : base::Uuid(),
          .tombstone_clock = std::move(clock),
          .tombstone = tombstone};
}

base::Uuid Winner(const std::vector<LinkedWorkspaceClaim>& claims) {
  const std::map<base::Uuid, base::Uuid> resolved =
      ResolveLinkedWorkspaceMembership(claims);
  const auto it = resolved.find(base::Uuid::ParseLowercase(kWorkspace));
  return it == resolved.end() ? base::Uuid::GenerateRandomV4() : it->second;
}

// Opposing changes on two devices: the Mac links the Workspace into Profile
// A, the iPhone later into Profile B. The later live record wins on both
// devices, whatever order the zones arrive in.
TEST(LinkedWorkspaceMembershipTest, LaterLinkWins) {
  const std::vector<LinkedWorkspaceClaim> claims = {
      Claim(nullptr, At(100), /*tombstone=*/true),
      Claim(kProfileA, At(200, "mac")),
      Claim(kProfileB, At(300, "iphone")),
  };
  EXPECT_EQ(base::Uuid::ParseLowercase(kProfileB), Winner(claims));
  const std::vector<LinkedWorkspaceClaim> reversed(claims.rbegin(),
                                                   claims.rend());
  EXPECT_EQ(base::Uuid::ParseLowercase(kProfileB), Winner(reversed));
}

// Equal clocks resolve to the smaller Profile id, the main Profile first.
TEST(LinkedWorkspaceMembershipTest, EqualClocksResolveDeterministically) {
  EXPECT_EQ(base::Uuid::ParseLowercase(kProfileA),
            Winner({Claim(kProfileB, At(200)), Claim(kProfileA, At(200))}));
  EXPECT_EQ(base::Uuid(),
            Winner({Claim(kProfileA, At(200)), Claim(nullptr, At(200))}));
}

// The move tombstones the source after the target's record was written; the
// tombstone does not remove the Workspace from its new Profile.
TEST(LinkedWorkspaceMembershipTest, SourceTombstoneDoesNotUndoTheMove) {
  EXPECT_EQ(base::Uuid::ParseLowercase(kProfileB),
            Winner({Claim(kProfileB, At(200)),
                    Claim(kProfileA, At(250), /*tombstone=*/true)}));
}

// A Workspace that left every Profile is absent; a stale live copy in a zone
// is resolved by that zone's merge first (the tombstone's newer clock), so
// only the merged state reaches this rule.
TEST(LinkedWorkspaceMembershipTest, LeftWorkspaceStaysAbsent) {
  const std::map<base::Uuid, base::Uuid> resolved =
      ResolveLinkedWorkspaceMembership(
          {Claim(kProfileA, At(300), /*tombstone=*/true),
           Claim(nullptr, At(100), /*tombstone=*/true)});
  EXPECT_TRUE(resolved.empty());
}

// An app written before ADR 0015 knows one Workspace per zone and writes its
// record back with the clocks it received; membership does not change.
TEST(LinkedWorkspaceMembershipTest, OlderWriterKeepsMembership) {
  const LinkedWorkspaceClaim linked = Claim(kProfileB, At(400));
  LinkedWorkspaceClaim older_echo = linked;
  EXPECT_EQ(base::Uuid::ParseLowercase(kProfileB),
            Winner({Claim(kProfileA, At(300)), linked, older_echo}));
}

// A zone's claim carries the merged `tombstone` clock, not the record's edit
// time, so renaming a Workspace later never moves it. Without a valid clock
// there is no claim.
TEST(LinkedWorkspaceMembershipTest, ClaimsUseTheMergedTombstoneClock) {
  const base::Uuid profile_a = base::Uuid::ParseLowercase(kProfileA);
  const base::Uuid profile_b = base::Uuid::ParseLowercase(kProfileB);
  const auto at = [](int64_t seconds) {
    return HlcStamp{
        .physical_time_us = kMinimumSyncClockPhysicalUs + seconds * 1000000,
        .device_tiebreak = kProfileA};
  };
  WorkspaceRecord renamed{.id = base::Uuid::ParseLowercase(kWorkspace),
                          .name = "Renamed later",
                          .version = {.stamp = at(900)}};
  renamed.field_versions = {{"name", at(900)}, {"tombstone", at(200)}};
  WorkspaceRecord moved = renamed;
  moved.version = {.stamp = at(300)};
  moved.field_versions = {{"name", at(300)}, {"tombstone", at(300)}};

  std::vector<LinkedWorkspaceClaim> claims =
      LinkedWorkspaceClaims(profile_a, {renamed});
  ASSERT_EQ(1u, claims.size());
  EXPECT_EQ(at(200), claims[0].tombstone_clock);
  EXPECT_EQ(profile_a, claims[0].profile_id);
  EXPECT_FALSE(claims[0].tombstone);
  claims.push_back(LinkedWorkspaceClaims(profile_b, {moved}).at(0));
  EXPECT_EQ(profile_b, Winner(claims));

  moved.tombstone = true;
  claims.back() = LinkedWorkspaceClaims(profile_b, {moved}).at(0);
  EXPECT_EQ(profile_a, Winner(claims));

  WorkspaceRecord unknown = renamed;
  unknown.field_versions.erase("tombstone");
  WorkspaceRecord damaged = renamed;
  damaged.field_versions["tombstone"] = HlcStamp();
  EXPECT_TRUE(LinkedWorkspaceClaims(profile_a, {unknown, damaged}).empty());
}

}  // namespace
}  // namespace ahoi::sync
