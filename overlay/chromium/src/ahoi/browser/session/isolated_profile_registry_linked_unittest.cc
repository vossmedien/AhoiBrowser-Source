// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// ADR 0015 (V6): one separated Profile carries several linked Workspaces.

#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/linked_profile.h"
#include "base/json/json_reader.h"
#include "base/values.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::session {
namespace {

constexpr char kFounder[] = "6f0d1e2a-3b4c-4d5e-8f60-718293a4b5c6";
constexpr char kSecond[] = "7a1b2c3d-4e5f-4a6b-9c7d-8e9fa0b1c2d3";
constexpr char kUnlinked[] = "8b2c3d4e-5f60-4b7c-8d8e-9fa0b1c2d3e4";

class IsolatedProfileRegistryLinkedTest : public ::testing::Test {
 public:
  void SetUp() override {
    RegisterIsolatedProfileLocalState(local_state_.registry());
  }

 protected:
  static IsolatedProfileEntry Entry(std::string dir, const char* id) {
    return {.profile_dir = std::move(dir),
            .workspace_id = base::Uuid::ParseLowercase(id),
            .name = u"Kunde A",
            .icon = u"K",
            .accent_argb = 0xFF4F8DE8u,
            .state = IsolatedProfileState::kActive,
            .sort_key = "00000001"};
  }
  static LinkedWorkspace Member(const char* id, std::u16string name) {
    return {.workspace_id = base::Uuid::ParseLowercase(id),
            .name = std::move(name),
            .icon = u"R",
            .sort_key = "00000002"};
  }
  void SetRaw(std::string_view json) {
    std::optional<base::Value> value =
        base::JSONReader::Read(json, base::JSON_PARSE_RFC);
    ASSERT_TRUE(value && value->is_list());
    local_state_.SetList(kIsolatedProfilesPref, std::move(value->GetList()));
  }

  TestingPrefServiceSimple local_state_;
};

// V6-AK8: an entry written before ADR 0015 is read as a Profile with one
// Workspace, and writing it again keeps exactly its stored keys and values.
TEST_F(IsolatedProfileRegistryLinkedTest, OneToOneEntryOpensUnchanged) {
  const std::string legacy = std::string(R"([{"profile_dir":"Profile 3",)") +
                             R"("workspace_id":")" + kFounder +
                             R"(","name":"Kunde A","icon":"K",)"
                             R"("accent_argb":4283403752.0,"state":1,)"
                             R"("sort_key":"00000001"}])";
  SetRaw(legacy);
  const base::ListValue before = local_state_.GetList(kIsolatedProfilesPref)
                                     .Clone();
  const std::optional<IsolatedProfileEntry> entry =
      FindIsolatedProfile(&local_state_, "Profile 3");
  ASSERT_TRUE(entry);
  EXPECT_FALSE(entry->workspaces.has_value());
  EXPECT_EQ(u"Kunde A", IsolatedProfileName(*entry));
  const std::vector<LinkedWorkspace> members = IsolatedProfileMembers(*entry);
  ASSERT_EQ(1u, members.size());
  EXPECT_EQ(entry->workspace_id, members[0].workspace_id);
  EXPECT_EQ("00000001", members[0].sort_key);
  EXPECT_EQ(entry, FindIsolatedProfileByWorkspaceId(&local_state_,
                                                    entry->workspace_id));
  EXPECT_EQ(entry,
            FindIsolatedProfileByProfileId(&local_state_, entry->workspace_id));

  // The Profile's tree reconciles the same single Workspace: nothing changes.
  EXPECT_FALSE(SetIsolatedProfileMembers(&local_state_, "Profile 3", members));
  EXPECT_EQ(before, local_state_.GetList(kIsolatedProfilesPref));
  // A state change writes only the state.
  ASSERT_TRUE(SetIsolatedProfileState(&local_state_, "Profile 3",
                                      IsolatedProfileState::kActive));
  EXPECT_EQ(before, local_state_.GetList(kIsolatedProfilesPref));
}

// V6-AK1/AK2: a second Workspace joins the existing Profile; the Profile keeps
// its identity and its name.
TEST_F(IsolatedProfileRegistryLinkedTest, SecondWorkspaceJoinsTheProfile) {
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, Entry("Profile 3", kFounder)));
  ASSERT_TRUE(AddWorkspaceToIsolatedProfile(
      &local_state_, "Profile 3", Member(kSecond, u"Kunde A – Recherche")));

  const std::optional<IsolatedProfileEntry> entry =
      FindIsolatedProfileByWorkspaceId(&local_state_,
                                       base::Uuid::ParseLowercase(kSecond));
  ASSERT_TRUE(entry);
  EXPECT_EQ("Profile 3", entry->profile_dir);
  EXPECT_EQ(base::Uuid::ParseLowercase(kFounder), entry->workspace_id);
  EXPECT_EQ(u"Kunde A", IsolatedProfileName(*entry));
  ASSERT_EQ(2u, IsolatedProfileMembers(*entry).size());
  EXPECT_EQ(u"Kunde A – Recherche", IsolatedProfileMembers(*entry)[1].name);
  // Older readers still see a valid 1:1 entry for the founding Workspace.
  const base::DictValue& stored =
      local_state_.GetList(kIsolatedProfilesPref)[0].GetDict();
  EXPECT_EQ(kFounder, *stored.FindString("workspace_id"));
  EXPECT_EQ("Kunde A", *stored.FindString("name"));
  EXPECT_EQ("Kunde A", *stored.FindString("profile_name"));

  // Renaming the founding Workspace does not rename the Profile.
  std::vector<LinkedWorkspace> members = IsolatedProfileMembers(*entry);
  members[0].name = u"Kunde A – Verträge";
  ASSERT_TRUE(SetIsolatedProfileMembers(&local_state_, "Profile 3", members));
  EXPECT_EQ(u"Kunde A",
            IsolatedProfileName(*FindIsolatedProfile(&local_state_,
                                                     "Profile 3")));
  ASSERT_TRUE(SetIsolatedProfileName(&local_state_, "Profile 3", u"Arbeit"));
  EXPECT_EQ(u"Arbeit",
            IsolatedProfileName(*FindIsolatedProfile(&local_state_,
                                                     "Profile 3")));
}

// Leaving the explicit list with only the founding Workspace named like the
// Profile returns to the 1:1 form.
TEST_F(IsolatedProfileRegistryLinkedTest, LastLinkLeavingRestoresOneToOne) {
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, Entry("Profile 3", kFounder)));
  const base::ListValue before =
      local_state_.GetList(kIsolatedProfilesPref).Clone();
  ASSERT_TRUE(AddWorkspaceToIsolatedProfile(&local_state_, "Profile 3",
                                            Member(kSecond, u"Recherche")));
  ASSERT_TRUE(RemoveWorkspaceFromIsolatedProfile(
      &local_state_, "Profile 3", base::Uuid::ParseLowercase(kSecond)));
  EXPECT_EQ(before, local_state_.GetList(kIsolatedProfilesPref));
}

// A 1:1 Profile is named after its Workspace: renaming that Workspace keeps
// the 1:1 form and the Profile follows the new name.
TEST_F(IsolatedProfileRegistryLinkedTest, RenamingTheOnlyWorkspaceRenamesIt) {
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, Entry("Profile 3", kFounder)));
  LinkedWorkspace renamed = IsolatedProfileMembers(
      *FindIsolatedProfile(&local_state_, "Profile 3"))[0];
  renamed.name = u"Kunde B";
  ASSERT_TRUE(SetIsolatedProfileMembers(&local_state_, "Profile 3", {renamed}));
  const std::optional<IsolatedProfileEntry> entry =
      FindIsolatedProfile(&local_state_, "Profile 3");
  ASSERT_TRUE(entry);
  EXPECT_FALSE(entry->workspaces.has_value());
  EXPECT_TRUE(entry->profile_name.empty());
  EXPECT_EQ(u"Kunde B", IsolatedProfileName(*entry));
}

// One Profile carries a Workspace at a time. A pending claim (a hand-over in
// progress) may coexist with the source's settled one until the source
// released it.
TEST_F(IsolatedProfileRegistryLinkedTest, WorkspaceIsSettledInOneProfile) {
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, Entry("Profile 3", kFounder)));
  ASSERT_TRUE(AddWorkspaceToIsolatedProfile(&local_state_, "Profile 3",
                                            Member(kSecond, u"Recherche")));
  IsolatedProfileEntry other =
      Entry("Profile 4", "8b2c3d4e-5f60-4b7c-8d9e-0f1a2b3c4d5e");
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, other));
  EXPECT_FALSE(AddWorkspaceToIsolatedProfile(&local_state_, "Profile 4",
                                             Member(kSecond, u"Recherche")));
  LinkedWorkspace pending = Member(kSecond, u"Recherche");
  pending.pending = true;
  ASSERT_TRUE(
      AddWorkspaceToIsolatedProfile(&local_state_, "Profile 4", pending));
  // The pending claim is not openable and the settled one still resolves.
  EXPECT_EQ(1u, OpenableIsolatedProfileMembers(
                    *FindIsolatedProfile(&local_state_, "Profile 4"))
                    .size());
  EXPECT_EQ("Profile 3", FindIsolatedProfileByWorkspaceId(
                             &local_state_, base::Uuid::ParseLowercase(kSecond))
                             ->profile_dir);
  EXPECT_FALSE(FinishIsolatedProfileMember(
      &local_state_, "Profile 4", base::Uuid::ParseLowercase(kSecond)));
  ASSERT_TRUE(RemoveWorkspaceFromIsolatedProfile(
      &local_state_, "Profile 3", base::Uuid::ParseLowercase(kSecond)));
  ASSERT_TRUE(FinishIsolatedProfileMember(
      &local_state_, "Profile 4", base::Uuid::ParseLowercase(kSecond)));
  EXPECT_EQ("Profile 4", FindIsolatedProfileByWorkspaceId(
                             &local_state_, base::Uuid::ParseLowercase(kSecond))
                             ->profile_dir);
  // A tree that still lists the Workspace in the old Profile is a stale copy.
  std::vector<LinkedWorkspace> stale = IsolatedProfileMembers(
      *FindIsolatedProfile(&local_state_, "Profile 3"));
  stale.push_back(Member(kSecond, u"Recherche"));
  EXPECT_FALSE(SetIsolatedProfileMembers(&local_state_, "Profile 3", stale));
  EXPECT_EQ(1u, IsolatedProfileMembers(
                    *FindIsolatedProfile(&local_state_, "Profile 3"))
                    .size());
}

// A damaged ADR 0015 field rejects the whole entry, like any other field.
TEST_F(IsolatedProfileRegistryLinkedTest, MalformedLinkedFieldsRejectEntry) {
  const std::string head = std::string(R"([{"profile_dir":"Profile 3",)") +
                           R"("workspace_id":")" + kFounder +
                           R"(","name":"A","icon":"A","state":1,)";
  for (const std::string& tail : {
           std::string(R"("workspaces":{}}])"),
           std::string(R"("workspaces":[{"workspace_id":"x","name":"B",)"
                       R"("icon":"B"}]}])"),
           std::string(R"("workspaces":[{"workspace_id":")") + kSecond +
               R"(","name":"B","icon":"B"},{"workspace_id":")" + kSecond +
               R"(","name":"B","icon":"B"}]}])",
           std::string(R"("profile_name":7}])"),
       }) {
    SetRaw(head + tail);
    EXPECT_TRUE(GetIsolatedProfiles(&local_state_).empty()) << tail;
  }
}

// V6.3 (#30, K3) "Verknüpfung lösen": the new Profile gets an id of its own,
// so it never claims the old Profile's sync zone, and carries the Workspace
// pending until the old Profile released it.
TEST_F(IsolatedProfileRegistryLinkedTest, UnlinkedWorkspaceFoundsOwnProfile) {
  const base::Uuid founder = base::Uuid::ParseLowercase(kFounder);
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, Entry("Profile 3", kFounder)));
  ASSERT_TRUE(AddWorkspaceToIsolatedProfile(&local_state_, "Profile 3",
                                            Member(kSecond, u"Recherche")));
  IsolatedProfileEntry fresh = Entry("Profile 4", kUnlinked);
  fresh.state = IsolatedProfileState::kConverting;
  LinkedWorkspace moving = Member(kFounder, u"Kunde A");
  moving.pending = true;
  fresh.workspaces = std::vector<LinkedWorkspace>{moving};
  ASSERT_TRUE(AddIsolatedProfile(&local_state_, fresh));
  EXPECT_EQ(founder,
            FoundingWorkspace(*FindIsolatedProfile(&local_state_, "Profile 4"))
                .workspace_id);
  EXPECT_EQ("Profile 3",
            FindIsolatedProfileByWorkspaceId(&local_state_, founder)
                ->profile_dir);

  ASSERT_TRUE(
      RemoveWorkspaceFromIsolatedProfile(&local_state_, "Profile 3", founder));
  ASSERT_TRUE(
      FinishIsolatedProfileMember(&local_state_, "Profile 4", founder));
  EXPECT_EQ("Profile 4",
            FindIsolatedProfileByWorkspaceId(&local_state_, founder)
                ->profile_dir);
  // The old Profile keeps its id, its zone and its other Workspace.
  const std::optional<IsolatedProfileEntry> old =
      FindIsolatedProfileByProfileId(&local_state_, founder);
  ASSERT_TRUE(old);
  EXPECT_EQ("Profile 3", old->profile_dir);
  EXPECT_EQ(std::vector<LinkedWorkspace>{Member(kSecond, u"Recherche")},
            IsolatedProfileMembers(*old));
}

}  // namespace
}  // namespace ahoi::session
