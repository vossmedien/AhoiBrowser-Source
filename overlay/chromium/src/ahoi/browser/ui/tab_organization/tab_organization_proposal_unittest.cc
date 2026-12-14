// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/tab_organization/tab_organization_proposal.h"

#include <algorithm>
#include <utility>

#include "base/strings/stringprintf.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::tab_organization {
namespace {

base::Uuid Id(unsigned value) {
  return base::Uuid::ParseLowercase(
      base::StringPrintf("00000000-0000-4000-8000-%012x", value));
}

Snapshot NewSnapshot() {
  return {.context = {.workspace_id = Id(1),
                      .profile_token = "profile-a",
                      .window_token = "window-a",
                      .generation = 7},
          .nodes = {},
          .splits = {},
          .splits_complete = true};
}

tab_tree::TreeNode NewPage(unsigned id,
                          const char* url,
                          const char* sort_key,
                          bool temporary = true) {
  const auto time = base::Time::FromSecondsSinceUnixEpoch(100);
  return {.id = Id(id),
          .workspace_id = Id(1),
          .type = tab_tree::TreeNodeType::kSavedPage,
          .title = u"Page",
          .url = GURL(url),
          .sort_key = sort_key,
          .created_at = time,
          .modified_at = time,
          .is_temporary = temporary};
}

sync::SharedSplitMetadata NewSplit(std::vector<base::Uuid> ids) {
  return {.id = Id(100),
          .workspace_id = Id(1),
          .topology = {.member_ids = std::move(ids)}};
}

TEST(TabOrganizationProposalTest, NamedFolderKeepsIdentityStatusAndTreeOrder) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(3, "https://example.test/b", "b", false),
                    NewPage(2, "https://example.test/a", "a")};
  const auto before = snapshot.nodes;
  auto result = BuildProposal(snapshot, {.folder_name = u"  Research  ",
                                          .selected_ids = {Id(3), Id(2)}});
  ASSERT_EQ(Status::kOk, result.status);
  ASSERT_TRUE(result.proposal);
  const auto& folders = result.proposal->folders();
  ASSERT_EQ(1u, folders.size());
  EXPECT_EQ(u"Research", folders[0].title);
  EXPECT_EQ("a", folders[0].sort_key);
  ASSERT_EQ(2u, folders[0].units.size());
  EXPECT_EQ(before[1], folders[0].units[0].pages[0].original);
  EXPECT_EQ(before[0], folders[0].units[1].pages[0].original);
  EXPECT_EQ(before, snapshot.nodes);
  EXPECT_EQ(Status::kOk, result.proposal->Revalidate(snapshot));
}

TEST(TabOrganizationProposalTest, UsesPublicSuffixAndPrivateDomainBoundaries) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://a.example.co.uk/a", "a"),
                    NewPage(3, "https://b.example.co.uk/b", "b"),
                    NewPage(4, "https://alice.github.io/a", "c"),
                    NewPage(5, "https://bob.github.io/b", "d"),
                    NewPage(6, "http://127.0.0.1:8080/", "e")};
  auto result = BuildProposal(snapshot, {.rule = Rule::kWebsite});
  ASSERT_EQ(Status::kOk, result.status);
  const auto& folders = result.proposal->folders();
  ASSERT_EQ(4u, folders.size());
  EXPECT_EQ(u"example.co.uk", folders[0].title);
  EXPECT_EQ(2u, folders[0].units.size());
  EXPECT_EQ(u"alice.github.io", folders[1].title);
  EXPECT_EQ(u"bob.github.io", folders[2].title);
  EXPECT_EQ(u"127.0.0.1", folders[3].title);
}

TEST(TabOrganizationProposalTest, MarksExactDuplicatesKeepsUrlParts) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://example.test/?q=1#form", "a"),
                    NewPage(3, "https://example.test/?q=1#form", "b"),
                    NewPage(4, "https://example.test/?q=2#form", "c"),
                    NewPage(5, "https://example.test/?q=1#other", "d")};
  auto result = BuildProposal(snapshot, {.rule = Rule::kWebsite});
  ASSERT_EQ(Status::kOk, result.status);
  const auto& units = result.proposal->folders()[0].units;
  ASSERT_EQ(4u, units.size());
  EXPECT_TRUE(units[0].pages[0].exact_url_duplicate);
  EXPECT_TRUE(units[1].pages[0].exact_url_duplicate);
  EXPECT_FALSE(units[2].pages[0].exact_url_duplicate);
  EXPECT_FALSE(units[3].pages[0].exact_url_duplicate);
  for (size_t i = 0; i < units.size(); ++i) {
    EXPECT_EQ(snapshot.nodes[i], units[i].pages[0].original);
  }
}

TEST(TabOrganizationProposalTest, CompleteMixedSiteSplitRemainsOneOrderedUnit) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://example.test/", "a"),
                    NewPage(3, "https://other.test/", "b")};
  snapshot.splits = {NewSplit({Id(3), Id(2)})};
  auto partial = BuildProposal(snapshot, {.folder_name = u"Split",
                                           .selected_ids = {Id(2)}});
  EXPECT_EQ(Status::kPartialSplit, partial.status);
  EXPECT_FALSE(partial.proposal);
  auto complete = BuildProposal(snapshot, {.rule = Rule::kWebsite});
  ASSERT_EQ(Status::kOk, complete.status);
  const auto& folders = complete.proposal->folders();
  ASSERT_EQ(1u, folders.size());
  EXPECT_EQ(u"other.test + example.test", folders[0].title);
  EXPECT_EQ(Id(2), folders[0].anchor_id);
  EXPECT_EQ("a", folders[0].sort_key);
  ASSERT_EQ(1u, folders[0].units.size());
  const auto& unit = folders[0].units[0];
  EXPECT_EQ(Id(100), unit.split_id);
  ASSERT_EQ(2u, unit.pages.size());
  EXPECT_EQ(Id(3), unit.pages[0].original.id);
  EXPECT_EQ(Id(2), unit.pages[1].original.id);
  snapshot.splits[0].ratios.primary = 600000;
  EXPECT_EQ(Status::kStale, complete.proposal->Revalidate(snapshot));
}

TEST(TabOrganizationProposalTest, RejectsInvalidSelection) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://example.test/", "a"),
                    NewPage(3, "https://other.test/", "b")};
  snapshot.nodes[1].workspace_id = Id(99);
  for (const auto& ids : std::vector<std::vector<base::Uuid>>{
           {Id(3)}, {Id(42)}, {Id(2), Id(2)}}) {
    EXPECT_EQ(Status::kInvalidSelection,
              BuildProposal(snapshot, {.folder_name = u"Pages",
                                       .selected_ids = ids}).status);
  }
  snapshot.nodes[0].type = tab_tree::TreeNodeType::kFolder;
  EXPECT_EQ(Status::kInvalidSelection,
            BuildProposal(snapshot, {.folder_name = u"Pages",
                                     .selected_ids = {Id(2)}}).status);
}

TEST(TabOrganizationProposalTest, RejectsIncompleteOrOverlappingSplitCapture) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://example.test/", "a"),
                    NewPage(3, "https://other.test/", "b")};
  snapshot.splits_complete = false;
  EXPECT_EQ(Status::kIncompleteSplits,
            BuildProposal(snapshot, {.folder_name = u"Pages"}).status);
  snapshot.splits_complete = true;
  snapshot.splits = {NewSplit({Id(2), Id(3)}), NewSplit({Id(3), Id(2)})};
  snapshot.splits[1].id = Id(101);
  EXPECT_EQ(Status::kInvalidSnapshot,
            BuildProposal(snapshot, {.folder_name = u"Pages"}).status);
}

TEST(TabOrganizationProposalTest, RevalidatesContextAndSource) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "https://example.test/", "a")};
  auto result = BuildProposal(snapshot, {.folder_name = u"Pages"});
  ASSERT_EQ(Status::kOk, result.status);
  auto expect_stale = [&](Snapshot changed) {
    EXPECT_EQ(Status::kStale, result.proposal->Revalidate(changed));
  };
  Snapshot changed = snapshot;
  changed.context.profile_token = "profile-b";
  expect_stale(changed);
  changed = snapshot;
  changed.context.window_token = "window-b";
  expect_stale(changed);
  changed = snapshot;
  changed.context.workspace_id = Id(99);
  expect_stale(changed);
  changed = snapshot;
  ++changed.context.generation;
  expect_stale(changed);
  changed = snapshot;
  changed.nodes.clear();
  expect_stale(changed);
  changed = snapshot;
  changed.nodes[0].sort_key = "z";
  expect_stale(changed);
  changed = snapshot;
  changed.nodes[0].is_temporary = false;
  expect_stale(changed);
  changed = snapshot;
  changed.nodes[0].url = GURL("https://other.test/");
  expect_stale(changed);
}

TEST(TabOrganizationProposalTest, OrdersNestedPagesIndependentOfInputOrder) {
  Snapshot snapshot = NewSnapshot();
  auto folder = NewPage(4, "https://unused.test/", "a");
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.url = GURL();
  folder.is_temporary = false;
  auto child = NewPage(2, "https://example.test/", "b");
  child.parent_id = folder.id;
  snapshot.nodes = {NewPage(3, "https://example.test/", "z"), child, folder};
  auto result = BuildProposal(snapshot, {.rule = Rule::kWebsite});
  ASSERT_EQ(Status::kOk, result.status);
  EXPECT_EQ(folder.id, result.proposal->folders()[0].parent_id);
  EXPECT_EQ(Id(2), result.proposal->folders()[0].units[0].pages[0].original.id);
  std::ranges::reverse(snapshot.nodes);
  EXPECT_EQ(Status::kOk, result.proposal->Revalidate(snapshot));
  snapshot.nodes.back().parent_id = folder.id;
  EXPECT_EQ(Status::kStale, result.proposal->Revalidate(snapshot));
}

TEST(TabOrganizationProposalTest, RejectsUnnamedFolderAndNonWebsiteRuleInputs) {
  Snapshot snapshot = NewSnapshot();
  snapshot.nodes = {NewPage(2, "chrome://newtab/", "a")};
  EXPECT_EQ(Status::kInvalidFolderName,
            BuildProposal(snapshot, {.folder_name = u" \t\n "}).status);
  EXPECT_EQ(Status::kWebsiteUnavailable,
            BuildProposal(snapshot, {.rule = Rule::kWebsite}).status);
  EXPECT_EQ(Status::kOk,
            BuildProposal(snapshot, {.folder_name = u"Local pages"}).status);
}

TEST(TabOrganizationProposalTest, RejectsCyclesAndMissingParents) {
  Snapshot snapshot = NewSnapshot();
  auto folder = NewPage(4, "https://unused.test/", "a");
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.url = GURL();
  folder.is_temporary = false;
  folder.parent_id = folder.id;
  auto child = NewPage(2, "https://example.test/", "a");
  child.parent_id = folder.id;
  snapshot.nodes = {folder, child};
  EXPECT_EQ(Status::kInvalidSnapshot,
            BuildProposal(snapshot, {.folder_name = u"Pages"}).status);
  folder.parent_id.reset();
  child.parent_id = Id(999);
  snapshot.nodes = {folder, child};
  EXPECT_EQ(Status::kInvalidSnapshot,
            BuildProposal(snapshot, {.folder_name = u"Pages"}).status);
}

TEST(TabOrganizationProposalTest, LargeWorkspaceKeepsAllPages) {
  Snapshot snapshot = NewSnapshot();
  constexpr unsigned kPages = 10000;
  snapshot.nodes.reserve(kPages);
  for (unsigned i = 0; i < kPages; ++i) {
    auto page = NewPage(i + 2, i % 2 ? "https://a.example.test/"
                                    : "https://b.other.test/",
                        "unused");
    page.sort_key = base::StringPrintf("%08u", i);
    snapshot.nodes.push_back(std::move(page));
  }
  auto result = BuildProposal(snapshot, {.rule = Rule::kWebsite});
  ASSERT_EQ(Status::kOk, result.status);
  const Work& work = result.proposal->work();
  EXPECT_EQ(kPages, work.indexed_nodes);
  EXPECT_EQ(kPages, work.ordered_nodes);
  EXPECT_EQ(kPages, work.selected_pages);
  EXPECT_EQ(kPages, work.domain_lookups);
  EXPECT_EQ(1u, work.sorted_sibling_lists);
  ASSERT_EQ(2u, result.proposal->folders().size());
  EXPECT_EQ(kPages / 2, result.proposal->folders()[0].units.size());
  EXPECT_EQ(kPages / 2, result.proposal->folders()[1].units.size());
}

}  // namespace
}  // namespace ahoi::tab_organization
