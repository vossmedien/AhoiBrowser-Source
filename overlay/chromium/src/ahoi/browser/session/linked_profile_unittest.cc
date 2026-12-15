// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/linked_profile.h"

#include <optional>
#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::session {
namespace {

tab_tree::Workspace TreeWorkspace(const base::Uuid& id,
                                  std::u16string name,
                                  std::string sort_key) {
  tab_tree::Workspace workspace;
  workspace.id = id;
  workspace.name = std::move(name);
  workspace.icon = u"K";
  workspace.sort_key = std::move(sort_key);
  return workspace;
}

IsolatedProfileEntry Founded(const base::Uuid& id) {
  return {.profile_dir = "Profile 3",
          .workspace_id = id,
          .name = u"Kunde A",
          .icon = u"K",
          .state = IsolatedProfileState::kActive,
          .sort_key = "00000001"};
}

// The founding Workspace's tree key is "0"; its process-wide key stays.
// A Workspace created in the Profile's window (or arriving through its sync
// zone) joins with its tree key; a renamed one follows the tree.
TEST(LinkedProfileTest, MembersFollowTheTree) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  const base::Uuid research = base::Uuid::GenerateRandomV4();
  const IsolatedProfileEntry entry = Founded(founder);
  const std::vector<LinkedWorkspace> members = MembersFromTree(
      entry, {TreeWorkspace(founder, u"Kunde A – Verträge", "0"),
              TreeWorkspace(research, u"Kunde A – Recherche", "00000002")});
  ASSERT_EQ(2u, members.size());
  EXPECT_EQ(founder, members[0].workspace_id);
  EXPECT_EQ("00000001", members[0].sort_key);
  EXPECT_EQ(u"Kunde A – Verträge", members[0].name);
  EXPECT_EQ(research, members[1].workspace_id);
  EXPECT_EQ("00000002", members[1].sort_key);
  EXPECT_FALSE(members[1].pending);
}

// V6-AK8: a 1:1 Profile whose tree holds its one Workspace reconciles to the
// same single member, so its registry entry is not rewritten.
TEST(LinkedProfileTest, OneToOneProfileReconcilesToItself) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  const IsolatedProfileEntry entry = Founded(founder);
  EXPECT_EQ(IsolatedProfileMembers(entry),
            MembersFromTree(entry, {TreeWorkspace(founder, u"Kunde A", "0")}));
}

// A member deleted from the tree leaves; a pending one (its import has not
// reached the tree yet) stays; tombstoned rows are not members.
TEST(LinkedProfileTest, DeletedLeavesPendingStays) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  IsolatedProfileEntry entry = Founded(founder);
  const LinkedWorkspace gone{.workspace_id = base::Uuid::GenerateRandomV4(),
                             .name = u"Alt",
                             .icon = u"A",
                             .sort_key = "00000003"};
  LinkedWorkspace arriving = gone;
  arriving.workspace_id = base::Uuid::GenerateRandomV4();
  arriving.pending = true;
  entry.workspaces = std::vector<LinkedWorkspace>{
      IsolatedProfileMembers(Founded(founder))[0], gone, arriving};
  tab_tree::Workspace tombstoned =
      TreeWorkspace(base::Uuid::GenerateRandomV4(), u"Weg", "00000004");
  tombstoned.tombstone = true;
  const std::vector<LinkedWorkspace> members = MembersFromTree(
      entry, {TreeWorkspace(founder, u"Kunde A", "0"), tombstoned});
  ASSERT_EQ(2u, members.size());
  EXPECT_EQ(founder, members[0].workspace_id);
  EXPECT_EQ(arriving, members[1]);
}

// V6-AK1: the creation dialog offers active Profiles that carry an openable
// Workspace, by their Profile name.
TEST(LinkedProfileTest, LinkableProfilesAreActiveAndNamed) {
  IsolatedProfileEntry active = Founded(base::Uuid::GenerateRandomV4());
  active.profile_name = u"Arbeit";
  IsolatedProfileEntry creating = Founded(base::Uuid::GenerateRandomV4());
  creating.profile_dir = "Profile 4";
  creating.state = IsolatedProfileState::kCreating;
  IsolatedProfileEntry deleting = Founded(base::Uuid::GenerateRandomV4());
  deleting.profile_dir = "Profile 5";
  deleting.state = IsolatedProfileState::kDeleting;
  IsolatedProfileEntry legacy = Founded(base::Uuid::GenerateRandomV4());
  legacy.profile_dir = "Profile 6";
  EXPECT_EQ((std::vector<LinkableProfile>{
                {.profile_dir = "Profile 3",
                 .name = u"Arbeit",
                 .workspace_count = 1},
                {.profile_dir = "Profile 6",
                 .name = u"Kunde A",
                 .workspace_count = 1}}),
            LinkableProfiles({active, creating, deleting, legacy}));
}

// V6-AK6: every Workspace that is not shared names its Profile.
TEST(LinkedProfileTest, LabelsNameTheProfile) {
  EXPECT_EQ(u"", WorkspaceLevelSuffix(WorkspaceLevel::kShared, u"x", true));
  EXPECT_EQ(u" – Profil „Kunde A“",
            WorkspaceLevelSuffix(WorkspaceLevel::kSeparated, u"Kunde A", true));
  EXPECT_EQ(u" – Profile “Kunde A”",
            WorkspaceLevelSuffix(WorkspaceLevel::kSeparated, u"Kunde A",
                                 false));
  EXPECT_EQ(u" – Eigene Website-Sitzungen (Hauptprofil)",
            WorkspaceLevelSuffix(WorkspaceLevel::kOwnWebsiteSessions, u"",
                                 true));
  EXPECT_EQ(u"Profil Kunde A",
            WorkspaceProfileLine(WorkspaceLevel::kSeparated, u"Kunde A", true));
  EXPECT_EQ(u"", WorkspaceProfileLine(WorkspaceLevel::kShared, u"", false));
}

// V6.2 (#29): only the last Workspace takes its Profile along; a Workspace
// still arriving keeps it; a legacy 1:1 Profile's Workspace is its last.
TEST(LinkedProfileTest, OnlyTheLastWorkspaceDeletesTheProfile) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  const IsolatedProfileEntry legacy = Founded(founder);
  EXPECT_EQ(LinkedWorkspaceDeletion::kDeleteProfile,
            PlanLinkedWorkspaceDeletion(legacy, {}, founder));
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            PlanLinkedWorkspaceDeletion(std::nullopt, {}, founder));

  IsolatedProfileEntry linked = legacy;
  LinkedWorkspace second = IsolatedProfileMembers(legacy)[0];
  second.workspace_id = base::Uuid::GenerateRandomV4();
  second.sort_key = "00000002";
  linked.workspaces =
      std::vector<LinkedWorkspace>{IsolatedProfileMembers(legacy)[0], second};
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            PlanLinkedWorkspaceDeletion(linked, {}, founder));
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            PlanLinkedWorkspaceDeletion(linked, {}, second.workspace_id));

  linked.workspaces = std::vector<LinkedWorkspace>{second};
  EXPECT_EQ(LinkedWorkspaceDeletion::kDeleteProfile,
            PlanLinkedWorkspaceDeletion(linked, {}, second.workspace_id));
  second.pending = true;
  linked.workspaces =
      std::vector<LinkedWorkspace>{IsolatedProfileMembers(legacy)[0], second};
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            PlanLinkedWorkspaceDeletion(linked, {}, founder));
}

// #31: a Workspace the registry leaves out, because another Profile carries
// it, is still in this Profile's tree. Deleting the last registered Workspace
// must not take that hidden copy and the Profile along.
TEST(LinkedProfileTest, HiddenTreeWorkspaceKeepsTheProfile) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  const IsolatedProfileEntry entry = Founded(founder);
  std::vector<tab_tree::Workspace> tree(2);
  tree[0].id = founder;
  tree[0].name = u"Kunde A";
  tree[1].id = base::Uuid::GenerateRandomV4();
  tree[1].name = u"Recherche";
  EXPECT_EQ(LinkedWorkspaceDeletion::kKeepProfile,
            PlanLinkedWorkspaceDeletion(entry, tree, founder));
  // With every member gone too, only the copy's own deletion takes the
  // Profile; an unregistered Workspace never does it for the others.
  IsolatedProfileEntry emptied = entry;
  emptied.workspaces = std::vector<LinkedWorkspace>();
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            PlanLinkedWorkspaceDeletion(entry, tree, tree[1].id));
  EXPECT_EQ(LinkedWorkspaceDeletion::kKeepProfile,
            PlanLinkedWorkspaceDeletion(emptied, tree, founder));
  EXPECT_EQ(LinkedWorkspaceDeletion::kDeleteProfile,
            PlanLinkedWorkspaceDeletion(emptied, {tree[1]}, tree[1].id));
  // A deleted Workspace's tombstone keeps nothing.
  tree[1].tombstone = true;
  EXPECT_EQ(LinkedWorkspaceDeletion::kDeleteProfile,
            PlanLinkedWorkspaceDeletion(entry, tree, founder));
}

// The plan is made again when the user accepts. A hidden copy that left the
// tree in between must not turn the confirmed plan into a deletion of the
// Profile and its logins; one that arrived in between keeps the Profile.
TEST(LinkedProfileTest, AcceptingNeverDeletesMoreThanConfirmed) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  const IsolatedProfileEntry entry = Founded(founder);
  std::vector<tab_tree::Workspace> hidden(1);
  hidden[0].id = base::Uuid::GenerateRandomV4();
  hidden[0].name = u"Recherche";
  const LinkedWorkspaceDeletion with_copy =
      PlanLinkedWorkspaceDeletion(entry, hidden, founder);
  hidden[0].tombstone = true;
  const LinkedWorkspaceDeletion without_copy =
      PlanLinkedWorkspaceDeletion(entry, hidden, founder);
  ASSERT_EQ(LinkedWorkspaceDeletion::kDeleteProfile, without_copy);

  EXPECT_EQ(LinkedWorkspaceDeletion::kKeepProfile,
            LimitToConfirmedDeletion(with_copy, without_copy));
  EXPECT_EQ(LinkedWorkspaceDeletion::kKeepProfile,
            LimitToConfirmedDeletion(without_copy, with_copy));
  EXPECT_EQ(LinkedWorkspaceDeletion::kStructureOnly,
            LimitToConfirmedDeletion(LinkedWorkspaceDeletion::kStructureOnly,
                                     without_copy));
  EXPECT_EQ(LinkedWorkspaceDeletion::kDeleteProfile,
            LimitToConfirmedDeletion(without_copy, without_copy));
}

// The confirmation names the Profile and, for the last Workspace, every
// kind of data deleted with it.
TEST(LinkedProfileTest, DeletionTextNamesProfileAndData) {
  const std::u16string last = LinkedWorkspaceDeletionText(
      LinkedWorkspaceDeletion::kDeleteProfile, u"Kunde A", true);
  for (const char16_t* word :
       {u"„Kunde A“", u"Verlauf", u"Passwörter", u"Erweiterungen",
        u"Anmeldungen", u"Websitedaten"}) {
    EXPECT_NE(std::u16string::npos, last.find(word));
  }
  const std::u16string other = LinkedWorkspaceDeletionText(
      LinkedWorkspaceDeletion::kStructureOnly, u"Kunde A", false);
  EXPECT_NE(std::u16string::npos, other.find(u"“Kunde A”"));
  EXPECT_NE(std::u16string::npos, other.find(u"stay"));

  // A kept Profile is not promised to "other Workspaces"; the hint names the
  // menu it is reached by.
  const std::u16string kept = LinkedWorkspaceDeletionText(
      LinkedWorkspaceDeletion::kKeepProfile, u"Kunde A", true);
  EXPECT_EQ(u"Der Workspace wird aus dem Profil „Kunde A“ entfernt.", kept);
  EXPECT_NE(
      std::u16string::npos,
      KeptProfileHint(u"Kunde A", true).find(u"unter „Profile“ › „Kunde A“"));
  EXPECT_NE(
      std::u16string::npos,
      KeptProfileHint(u"Client", false).find(u"under “Profiles” › “Client”"));
}

// The Profile's tree starts with its first member; a 1:1 entry's is itself.
TEST(LinkedProfileTest, FoundingWorkspaceIsTheFirstMember) {
  const base::Uuid founder = base::Uuid::GenerateRandomV4();
  IsolatedProfileEntry entry = Founded(founder);
  EXPECT_EQ(founder, FoundingWorkspace(entry).workspace_id);
  EXPECT_EQ(u"Kunde A", FoundingWorkspace(entry).name);
  LinkedWorkspace moving{.workspace_id = base::Uuid::GenerateRandomV4(),
                         .name = u"Recherche",
                         .icon = u"R",
                         .sort_key = "00000002",
                         .pending = true};
  entry.workspace_id = base::Uuid::GenerateRandomV4();
  entry.workspaces = std::vector<LinkedWorkspace>{moving};
  EXPECT_EQ(moving, FoundingWorkspace(entry));
}

// V6.3 (#30, K3): linking says logins stay behind; a source Profile losing
// its last Workspace is named with the data deleted with it.
TEST(LinkedProfileTest, LinkConfirmationNamesProfilesAndDeletion) {
  const std::u16string plain =
      LinkWorkspaceConfirmation(u"Arbeit", u"", false, true);
  EXPECT_NE(std::u16string::npos, plain.find(u"„Arbeit“"));
  EXPECT_NE(std::u16string::npos, plain.find(u"Anmeldungen ziehen"));
  EXPECT_EQ(std::u16string::npos, plain.find(u"gelöscht"));

  const std::u16string last =
      LinkWorkspaceConfirmation(u"Arbeit", u"Kunde A", true, true);
  for (const char16_t* word : {u"„Kunde A“", u"Verlauf", u"Passwörter",
                               u"Erweiterungen", u"Websitedaten",
                               u"gelöscht"}) {
    EXPECT_NE(std::u16string::npos, last.find(word));
  }
  EXPECT_NE(std::u16string::npos,
            LinkWorkspaceConfirmation(u"Work", u"Client", true, false)
                .find(u"“Client”: that profile is then deleted"));

  const std::u16string unlink = UnlinkWorkspaceConfirmation(u"Kunde A", true);
  EXPECT_NE(std::u16string::npos, unlink.find(u"eigenes"));
  EXPECT_NE(std::u16string::npos, unlink.find(u"bleiben"));
}

}  // namespace
}  // namespace ahoi::session
