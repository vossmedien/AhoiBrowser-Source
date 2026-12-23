// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_saved_row_presence.h"

#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {

namespace {

tab_tree::TreeNode MakePage(bool is_temporary) {
  tab_tree::TreeNode node;
  node.id = base::Uuid::GenerateRandomV4();
  node.workspace_id = base::Uuid::GenerateRandomV4();
  node.type = tab_tree::TreeNodeType::kSavedPage;
  node.title = u"Ahoi auth required";
  node.url = GURL("http://127.0.0.1:8793/a/");
  node.sort_key = "@";
  node.is_temporary = is_temporary;
  return node;
}

}  // namespace

// Owner report: a click on a "Saved tabs" row whose tab was gone reopened it
// as a temporary tab and the row left the saved section. Those rows were
// closed temporary tabs of an unrestored session, never saved pages.
TEST(SidebarSavedRowPresenceTest, SavedRowStaysAfterItsTabClosed) {
  const tab_tree::TreeNode saved = MakePage(/*is_temporary=*/false);
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(saved, {}));
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      saved, {.has_live_tab = true}));
  tab_tree::TreeNode blank = saved;
  blank.url = GURL("about:blank");
  blank.title = u"about:blank";
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(blank, {}));
}

TEST(SidebarSavedRowPresenceTest, ClosedLocalTemporaryPageIsNotASavedRow) {
  const tab_tree::TreeNode temporary = MakePage(/*is_temporary=*/true);
  EXPECT_TRUE(ShouldHideClosedTemporaryPageRow(temporary, {}));
  // Once a restored or reopened tab binds it, "Open tabs" presents it.
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      temporary, {.has_live_tab = true}));
}

TEST(SidebarSavedRowPresenceTest, RemoteTemporaryPageMovesToTemporarySection) {
  const tab_tree::TreeNode temporary = MakePage(/*is_temporary=*/true);
  EXPECT_TRUE(ShouldHideClosedTemporaryPageRow(
      temporary, {.created_on_other_device = true}));
  EXPECT_TRUE(ShouldPresentRemoteTemporaryPageRow(
      temporary,
      {.created_on_other_device = true, .open_on_other_device = true}));
  // Closed with its window over there: neither a saved nor a temporary row.
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      temporary, {.created_on_other_device = true}));
  // Once opened locally, "Open tabs" presents it without a remote duplicate.
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      temporary, {.has_live_tab = true, .created_on_other_device = true}));
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      temporary, {.has_live_tab = true,
                  .created_on_other_device = true,
                  .open_on_other_device = true}));
  // A remote temporary page explicitly filed in a folder stays in that folder.
  tab_tree::TreeNode folder_child = temporary;
  folder_child.parent_id = base::Uuid::GenerateRandomV4();
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      folder_child, {.created_on_other_device = true}));
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      folder_child,
      {.created_on_other_device = true, .open_on_other_device = true}));
  // Saved pages and local temporary tabs are not presented as remote rows.
  const tab_tree::TreeNode saved = MakePage(/*is_temporary=*/false);
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      saved, {.created_on_other_device = true, .open_on_other_device = true}));
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(temporary, {}));
}

TEST(SidebarSavedRowPresenceTest, ArchivedTemporaryPagesStay) {
  const tab_tree::TreeNode temporary = MakePage(/*is_temporary=*/true);
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      temporary, {.archived = true}));
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      temporary, {.archived = true,
                  .created_on_other_device = true,
                  .open_on_other_device = true}));
}

// Split archive journey on build 58: restoring an archived split brings its
// temporary members back unloaded, with no live tab. They are not orphans of
// an unrestored session; the row must stay so opening it rebuilds the split.
TEST(SidebarSavedRowPresenceTest, RestoredArchivePageStaysUnloaded) {
  const tab_tree::TreeNode temporary = MakePage(/*is_temporary=*/true);
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(
      temporary, {.restored_from_archive = true}));
  EXPECT_FALSE(ShouldPresentRemoteTemporaryPageRow(
      temporary, {.created_on_other_device = true,
                  .open_on_other_device = true,
                  .restored_from_archive = true}));
}

TEST(SidebarSavedRowPresenceTest, FoldersAndTombstonesAreNeverHiddenHere) {
  tab_tree::TreeNode folder = MakePage(/*is_temporary=*/false);
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.url = GURL();
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(folder, {}));
  tab_tree::TreeNode deleted = MakePage(/*is_temporary=*/true);
  deleted.tombstone = true;
  EXPECT_FALSE(ShouldHideClosedTemporaryPageRow(deleted, {}));
}

TEST(SidebarSavedRowPresenceTest,
     CloseAllDeletesOnlyUnopenedRemoteTemporaryPages) {
  const tab_tree::TreeNode temporary = MakePage(/*is_temporary=*/true);
  // Active remote presence qualifies even if this device originally created it.
  EXPECT_TRUE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary, {}, /*has_remote_presence=*/true));
  // Offline remote temporary pages created on another device also qualify.
  EXPECT_TRUE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary,
      {.created_on_other_device = true, .open_on_other_device = true},
      /*has_remote_presence=*/false));
  // Not shown because it was closed over there, so not deleted from here.
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary, {.created_on_other_device = true},
      /*has_remote_presence=*/false));
  // Hidden local session orphans without remote presence are left untouched.
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary, {}, /*has_remote_presence=*/false));
  // Live local tabs close via TabStripModel + GroupPageClose instead.
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary, {.has_live_tab = true, .created_on_other_device = true},
      /*has_remote_presence=*/true));
  // Archived and archive-restored rows stay protected.
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary, {.archived = true, .created_on_other_device = true},
      /*has_remote_presence=*/true));
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      temporary,
      {.created_on_other_device = true, .restored_from_archive = true},
      /*has_remote_presence=*/true));
  // Folder-parented temporary pages, saved pages, folders and tombstones never
  // qualify for CloseAll deletion.
  tab_tree::TreeNode folder_child = temporary;
  folder_child.parent_id = base::Uuid::GenerateRandomV4();
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      folder_child, {.created_on_other_device = true},
      /*has_remote_presence=*/true));
  const tab_tree::TreeNode saved = MakePage(/*is_temporary=*/false);
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      saved, {.created_on_other_device = true}, /*has_remote_presence=*/true));
  tab_tree::TreeNode folder = saved;
  folder.type = tab_tree::TreeNodeType::kFolder;
  folder.url = GURL();
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      folder, {.created_on_other_device = true}, /*has_remote_presence=*/true));
  tab_tree::TreeNode deleted = temporary;
  deleted.tombstone = true;
  EXPECT_FALSE(ShouldDeleteUnopenedRemoteTemporaryPageOnCloseAll(
      deleted, {.created_on_other_device = true},
      /*has_remote_presence=*/true));
}

}  // namespace ahoi::sidebar
