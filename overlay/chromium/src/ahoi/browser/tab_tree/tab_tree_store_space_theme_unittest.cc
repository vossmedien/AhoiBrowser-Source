// Copyright 2026 The AhoiBrowser Authors
// Use of this source code is governed by a GPL-3.0-or-later license that can be
// found in the LICENSE file.

// V8 Space themes on the Workspace row: the optional `theme` column round
// trips, stays reconciled with `accent_argb`, survives callers that do not
// know themes, and tolerates rows written by an older or broken writer.

#include <optional>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "ahoi/browser/tab_tree/tab_tree_store_unittest_support.h"
#include "ahoi/browser/themes/space_theme.h"
#include "base/time/time.h"
#include "sql/database.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/test/test_helpers.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::tab_tree {

namespace {

using test_support::AhoiTabTreeStoreTest;

constexpr uint32_t kCoral = 0xFFE8735Au;
constexpr uint32_t kViolet = 0xFF7A6AE6u;
constexpr uint32_t kTeal = 0xFF1FA7AEu;

themes::SpaceTheme Gradient(std::vector<SkColor> stops, int grain = 0) {
  return themes::SpaceTheme(std::move(stops), grain);
}

TEST_F(AhoiTabTreeStoreTest, SpaceThemeRoundTripsThroughTheStore) {
  Workspace workspace = NewWorkspace(u"Test", "workspace-a");
  workspace.accent_argb = kCoral;
  workspace.theme = Gradient({kCoral, kViolet, kTeal}, 40);
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(workspace));

  store_.reset();
  ASSERT_TRUE(ReopenStore());
  Workspace persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(workspace.id, &persisted));
  EXPECT_EQ(workspace, persisted);

  TabTreeSnapshot snapshot;
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->ExportSnapshot(&snapshot));
  ASSERT_EQ(1u, snapshot.workspaces.size());
  EXPECT_EQ(workspace.theme, snapshot.workspaces.front().theme);
}

TEST_F(AhoiTabTreeStoreTest, RejectsAThemeThatDisagreesWithTheAccent) {
  Workspace workspace = NewWorkspace(u"Test", "workspace-a");
  workspace.accent_argb = kCoral;
  workspace.theme = Gradient({kTeal, kViolet});
  EXPECT_EQ(TabTreeStore::Result::kInvalidArgument,
            store_->CreateWorkspace(workspace));
  // A single colour is the accent alone and is never stored as a theme.
  workspace.theme = Gradient({kCoral});
  EXPECT_EQ(TabTreeStore::Result::kInvalidArgument,
            store_->CreateWorkspace(workspace));
}

TEST_F(AhoiTabTreeStoreTest, PresentationWithoutThemeKeepsTheGradient) {
  Workspace workspace = NewWorkspace(u"Test", "workspace-a");
  workspace.accent_argb = kCoral;
  workspace.theme = Gradient({kCoral, kViolet});
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(workspace));

  // A rename from a caller that does not know themes keeps the gradient; a
  // new accent wins the first stop.
  const base::Time later = workspace.modified_at + base::Minutes(1);
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(workspace.id, u"Renamed", u"R",
                                                kTeal, later));
  Workspace persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(workspace.id, &persisted));
  EXPECT_EQ(u"Renamed", persisted.name);
  EXPECT_EQ(kTeal, persisted.accent_argb);
  EXPECT_EQ(Gradient({kTeal, kViolet}), persisted.theme);

  // Clearing the accent clears the theme with it.
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(workspace.id, u"Renamed", u"R",
                                                std::nullopt,
                                                later + base::Minutes(1)));
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(workspace.id, &persisted));
  EXPECT_FALSE(persisted.accent_argb.has_value());
  EXPECT_FALSE(persisted.theme.has_value());
}

TEST_F(AhoiTabTreeStoreTest, PresentationWithThemeSetsAndClearsIt) {
  Workspace workspace = NewWorkspace(u"Test", "workspace-a");
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(workspace));
  const base::Time later = workspace.modified_at + base::Minutes(1);

  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(
                workspace.id, u"Test", u"T", kCoral,
                Gradient({kCoral, kViolet}, 20), later));
  Workspace persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(workspace.id, &persisted));
  EXPECT_EQ(Gradient({kCoral, kViolet}, 20), persisted.theme);

  // Back to one colour: only the accent remains.
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(workspace.id, u"Test", u"T",
                                                kCoral, Gradient({kCoral}),
                                                later + base::Minutes(1)));
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(workspace.id, &persisted));
  EXPECT_EQ(kCoral, persisted.accent_argb);
  EXPECT_FALSE(persisted.theme.has_value());
}

TEST_F(AhoiTabTreeStoreTest, ReaderReconcilesOlderAndBrokenThemeRows) {
  Workspace older = NewWorkspace(u"Older", "workspace-a");
  older.accent_argb = kCoral;
  older.theme = Gradient({kCoral, kViolet});
  Workspace broken = NewWorkspace(u"Broken", "workspace-b");
  broken.accent_argb = kTeal;
  broken.theme = Gradient({kTeal, kViolet});
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(older));
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(broken));
  store_.reset();
  {
    // A schema-6 build changes only the accent; another writer leaves
    // unreadable JSON. Neither may stop the tree from loading.
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(database_path_));
    sql::Statement accent(database.GetUniqueStatement(
        "UPDATE workspaces SET accent_argb=? WHERE id=?"));
    accent.BindInt64(0, kTeal);
    accent.BindString(1, older.id.AsLowercaseString());
    ASSERT_TRUE(accent.Run());
    sql::Statement theme(database.GetUniqueStatement(
        "UPDATE workspaces SET theme='{\"v\":' WHERE id=?"));
    theme.BindString(0, broken.id.AsLowercaseString());
    ASSERT_TRUE(theme.Run());
  }
  ASSERT_TRUE(ReopenStore());

  Workspace persisted;
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(older.id, &persisted));
  EXPECT_EQ(Gradient({kTeal, kViolet}), persisted.theme);
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->GetWorkspace(broken.id, &persisted));
  EXPECT_EQ(kTeal, persisted.accent_argb);
  EXPECT_FALSE(persisted.theme.has_value());
}

TEST_F(AhoiTabTreeStoreTest, Schema6StoreGainsTheThemeColumnAndStaysOpenable) {
  Workspace workspace = NewWorkspace(u"Test", "workspace-a");
  workspace.accent_argb = kCoral;
  ASSERT_EQ(TabTreeStore::Result::kOk, store_->CreateWorkspace(workspace));
  store_.reset();
  {
    // Rewind to schema 6: drop the column the way an older store lacks it.
    sql::Database database(sql::test::kTestTag);
    ASSERT_TRUE(database.Open(database_path_));
    ASSERT_TRUE(database.Execute("ALTER TABLE workspaces DROP COLUMN theme"));
    sql::MetaTable meta;
    ASSERT_TRUE(meta.Init(&database, 6, 6));
    ASSERT_TRUE(meta.SetVersionNumber(6));
  }
  ASSERT_TRUE(ReopenStore());
  ASSERT_EQ(TabTreeStore::Result::kOk,
            store_->UpdateWorkspacePresentation(
                workspace.id, u"Test", u"T", kCoral,
                Gradient({kCoral, kViolet}),
                workspace.modified_at + base::Minutes(1)));
  store_.reset();

  sql::Database database(sql::test::kTestTag);
  ASSERT_TRUE(database.Open(database_path_));
  EXPECT_TRUE(database.DoesColumnExist("workspaces", "theme"));
  sql::MetaTable meta;
  ASSERT_TRUE(meta.Init(&database, TabTreeStore::kCurrentSchemaVersion, 6));
  EXPECT_EQ(TabTreeStore::kCurrentSchemaVersion, meta.GetVersionNumber());
  // Like a fresh store; an older build refuses the newer version anyway.
  EXPECT_EQ(TabTreeStore::kCurrentSchemaVersion,
            meta.GetCompatibleVersionNumber());
}

}  // namespace

}  // namespace ahoi::tab_tree
