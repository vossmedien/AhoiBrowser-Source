// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Requires the owner-applied store-integration.patch. This exercises the real
// SQLite/Undo boundary; it is not a substitute for the visible browser journey.
#include "ahoi/browser/tab_tree/tab_tree_store_unittest_support.h"

#include "base/strings/stringprintf.h"

namespace ahoi::tab_organization {
namespace {

using AhoiTabTreeStoreTest = tab_tree::test_support::AhoiTabTreeStoreTest;
using Store = tab_tree::TabTreeStore;

TEST_F(AhoiTabTreeStoreTest, TidyBatchHasOneUndoAfterReopen) {
  auto workspace = NewWorkspace(u"Research", "a");
  ASSERT_EQ(Store::Result::kOk, store_->CreateWorkspace(workspace));
  auto parent = NewFolder(workspace, std::nullopt, u"Original", "a");
  auto first = NewSavedPage(workspace, parent.id, u"First",
                            GURL("https://example.test/form"), "a");
  auto second = NewSavedPage(workspace, parent.id, u"Second",
                             GURL("https://example.test/form"), "b");
  auto third = NewSavedPage(workspace, parent.id, u"Third",
                            GURL("https://other.test/"), "c");
  second.is_temporary = true;
  ASSERT_EQ(Store::Result::kOk,
            store_->CreateNodesAtomically({parent, first, second, third}));
  tab_tree::TabTreeSnapshot before;
  ASSERT_EQ(Store::Result::kOk, store_->ExportSnapshot(&before));
  std::vector<base::Uuid> folders;
  // Preserve native split order even when its first pane is not tree-first.
  ASSERT_EQ(Store::Result::kOk,
            store_->CreateFoldersAroundNodesAtomically(
                {{.anchor_id = first.id,
                  .sources = {second, first},
                  .title = u"example.test"},
                 {.anchor_id = third.id,
                  .sources = {third},
                  .title = u"other.test"}},
                base::Time::Now(), &folders));
  ASSERT_EQ(2u, folders.size());
  tab_tree::TabTreeSnapshot after;
  ASSERT_EQ(Store::Result::kOk, store_->ExportSnapshot(&after));
  EXPECT_EQ(before.undo_operations.size() + 1, after.undo_operations.size());
  std::vector<tab_tree::TreeNode> children;
  ASSERT_EQ(Store::Result::kOk,
            store_->GetChildren(workspace.id, folders[0], &children));
  ASSERT_EQ(2u, children.size());
  EXPECT_EQ(second.id, children[0].id);
  EXPECT_TRUE(children[0].is_temporary);
  EXPECT_EQ(first.id, children[1].id);
  EXPECT_FALSE(children[1].is_temporary);
  EXPECT_EQ(first.url, children[0].url);
  EXPECT_EQ(first.url, children[1].url);
  ASSERT_TRUE(ReopenStore());
  ASSERT_EQ(Store::Result::kOk, store_->UndoLastMutation());
  tab_tree::TabTreeSnapshot restored;
  ASSERT_EQ(Store::Result::kOk, store_->ExportSnapshot(&restored));
  EXPECT_EQ(before, restored);
}

TEST_F(AhoiTabTreeStoreTest, TidyLateStaleGroupChangesNothing) {
  auto workspace = NewWorkspace(u"Research", "a");
  ASSERT_EQ(Store::Result::kOk, store_->CreateWorkspace(workspace));
  auto parent = NewFolder(workspace, std::nullopt, u"Original", "a");
  auto first = NewSavedPage(workspace, parent.id, u"First",
                            GURL("https://example.test/"), "a");
  auto second = NewSavedPage(workspace, parent.id, u"Second",
                             GURL("https://other.test/"), "b");
  ASSERT_EQ(Store::Result::kOk,
            store_->CreateNodesAtomically({parent, first, second}));
  tab_tree::TabTreeSnapshot before;
  ASSERT_EQ(Store::Result::kOk, store_->ExportSnapshot(&before));
  auto stale = second;
  stale.title = u"Title from stale preview";
  const auto sentinel = base::Uuid::GenerateRandomV4();
  std::vector<base::Uuid> folders{sentinel};
  EXPECT_EQ(Store::Result::kCancelled,
            store_->CreateFoldersAroundNodesAtomically(
                {{.anchor_id = first.id,
                  .sources = {first},
                  .title = u"example.test"},
                 {.anchor_id = second.id,
                  .sources = {stale},
                  .title = u"other.test"}},
                base::Time::Now(), &folders));
  EXPECT_EQ(std::vector<base::Uuid>{sentinel}, folders);
  tab_tree::TabTreeSnapshot after;
  ASSERT_EQ(Store::Result::kOk, store_->ExportSnapshot(&after));
  EXPECT_EQ(before, after);
}

TEST_F(AhoiTabTreeStoreTest, TidyLargeGroupKeepsPortableKeysAndOrder) {
  auto workspace = NewWorkspace(u"Research", "a");
  ASSERT_EQ(Store::Result::kOk, store_->CreateWorkspace(workspace));
  auto parent = NewFolder(workspace, std::nullopt, u"Original", "a");
  std::vector<tab_tree::TreeNode> pages;
  // Cross the 1024-byte wire-key ceiling of the former '@' repetition.
  for (unsigned i = 0; i < 1025; ++i) {
    pages.push_back(NewSavedPage(workspace, parent.id, u"Page",
                                GURL("https://example.test/"),
                                base::StringPrintf("%08u", i)));
  }
  std::vector<tab_tree::TreeNode> connected{parent};
  connected.insert(connected.end(), pages.begin(), pages.end());
  ASSERT_EQ(Store::Result::kOk, store_->CreateNodesAtomically(connected));
  std::vector<base::Uuid> folders;
  ASSERT_EQ(Store::Result::kOk,
            store_->CreateFoldersAroundNodesAtomically(
                {{.anchor_id = pages.front().id,
                  .sources = pages,
                  .title = u"Research"}},
                base::Time::Now(), &folders));
  std::vector<tab_tree::TreeNode> children;
  ASSERT_EQ(Store::Result::kOk,
            store_->GetChildren(workspace.id, folders[0], &children));
  ASSERT_EQ(pages.size(), children.size());
  for (size_t i = 0; i < children.size(); ++i) {
    EXPECT_EQ(pages[i].id, children[i].id);
    EXPECT_LE(children[i].sort_key.size(), 1024u);
  }
}

}  // namespace
}  // namespace ahoi::tab_organization
