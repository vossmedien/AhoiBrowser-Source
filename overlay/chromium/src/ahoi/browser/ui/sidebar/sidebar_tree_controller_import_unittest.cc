// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_import.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

using Result = tab_tree::TabTreeStore::Result;

class SidebarTreeControllerImportTest : public testing::Test {
 public:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(
        store_.Initialize(temp_dir_.GetPath().AppendASCII("Import.sqlite")));
    workspace_.id = base::Uuid::GenerateRandomV4();
    workspace_.name = u"Import";
    workspace_.icon = u"folder";
    workspace_.sort_key = "a";
    workspace_.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    workspace_.modified_at = workspace_.created_at;
    ASSERT_EQ(Result::kOk, store_.CreateWorkspace(workspace_));
  }

 protected:
  tab_tree::TreeNode AddNode(tab_tree::TreeNodeType type,
                             std::optional<base::Uuid> parent_id,
                             std::u16string title,
                             std::string sort_key) {
    tab_tree::TreeNode node;
    node.id = base::Uuid::GenerateRandomV4();
    node.workspace_id = workspace_.id;
    node.parent_id = parent_id;
    node.type = type;
    node.title = std::move(title);
    if (type == tab_tree::TreeNodeType::kSavedPage) {
      node.url = GURL("https://existing.example/");
    }
    node.sort_key = std::move(sort_key);
    node.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    node.modified_at = node.created_at;
    EXPECT_EQ(Result::kOk, store_.CreateNode(node));
    return node;
  }

  std::vector<tab_tree::TreeNode> Children(std::optional<base::Uuid> parent) {
    std::vector<tab_tree::TreeNode> children;
    EXPECT_EQ(Result::kOk,
              store_.GetChildren(workspace_.id, parent, &children));
    return children;
  }

  static base::Time Now() { return base::Time::UnixEpoch() + base::Seconds(5); }

  base::ScopedTempDir temp_dir_;
  tab_tree::TabTreeStore store_;
  tab_tree::Workspace workspace_;
};

SidebarImportedNode Page(std::u16string title, const char* url) {
  return SidebarImportedNode(std::move(title), GURL(url));
}

SidebarImportedNode Folder(std::u16string title,
                           std::vector<SidebarImportedNode> children) {
  SidebarImportedNode folder(std::move(title), GURL());
  folder.children = std::move(children);
  return folder;
}

TEST_F(SidebarTreeControllerImportTest, PageDroppedOnFolderLandsInside) {
  const tab_tree::TreeNode folder =
      AddNode(tab_tree::TreeNodeType::kFolder, std::nullopt, u"Lesen", "a");
  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));

  base::Uuid created;
  ASSERT_EQ(Result::kOk,
            controller.CreateImportedNodeAtDrop(
                {.workspace_id = workspace_.id,
                 .target_node_id = folder.id,
                 .position = SidebarTreeController::DropPosition::kInside},
                Page(u"Artikel", "https://news.example/a"), Now(), &created));
  const std::vector<tab_tree::TreeNode> inside = Children(folder.id);
  ASSERT_EQ(1u, inside.size());
  EXPECT_EQ(created, inside[0].id);
  EXPECT_EQ(tab_tree::TreeNodeType::kSavedPage, inside[0].type);
  EXPECT_EQ(GURL("https://news.example/a"), inside[0].url);
}

TEST_F(SidebarTreeControllerImportTest,
       BookmarkFolderBecomesOneUndoableFolderWithPages) {
  const tab_tree::TreeNode first = AddNode(tab_tree::TreeNodeType::kSavedPage,
                                           std::nullopt, u"Erste", "a");
  const tab_tree::TreeNode last = AddNode(tab_tree::TreeNodeType::kSavedPage,
                                          std::nullopt, u"Letzte", "c");
  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));

  base::Uuid created;
  ASSERT_EQ(Result::kOk,
            controller.CreateImportedNodeAtDrop(
                {.workspace_id = workspace_.id,
                 .target_node_id = last.id,
                 .position = SidebarTreeController::DropPosition::kBefore},
                Folder(u"Reise",
                       {Page(u"Bahn", "https://bahn.example/"),
                        Folder(u"Hotels",
                               {Page(u"Hotel", "https://hotel.example/")}),
                        Page(u"Karte", "https://map.example/")}),
                Now(), &created));

  // The folder sits exactly at the drop slot, between the two pages.
  std::vector<tab_tree::TreeNode> root = Children(std::nullopt);
  ASSERT_EQ(3u, root.size());
  EXPECT_EQ(first.id, root[0].id);
  EXPECT_EQ(created, root[1].id);
  EXPECT_EQ(tab_tree::TreeNodeType::kFolder, root[1].type);
  EXPECT_EQ(u"Reise", root[1].title);
  EXPECT_EQ(last.id, root[2].id);

  // Its pages keep the bookmark order; the nested folder comes along.
  std::vector<tab_tree::TreeNode> inside = Children(created);
  ASSERT_EQ(3u, inside.size());
  EXPECT_EQ(u"Bahn", inside[0].title);
  EXPECT_EQ(u"Hotels", inside[1].title);
  EXPECT_EQ(u"Karte", inside[2].title);
  ASSERT_EQ(1u, Children(inside[1].id).size());

  // One ⌘Z removes the whole import.
  ASSERT_EQ(Result::kOk, controller.UndoLastMutation());
  root = Children(std::nullopt);
  ASSERT_EQ(2u, root.size());
  EXPECT_EQ(first.id, root[0].id);
  EXPECT_EQ(last.id, root[1].id);
}

TEST_F(SidebarTreeControllerImportTest, RefusesInvalidImportsWithoutChange) {
  const tab_tree::TreeNode page = AddNode(tab_tree::TreeNodeType::kSavedPage,
                                          std::nullopt, u"Seite", "a");
  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));
  base::Uuid created;
  // A saved page is no folder.
  EXPECT_NE(Result::kOk,
            controller.CreateImportedNodeAtDrop(
                {.workspace_id = workspace_.id,
                 .target_node_id = page.id,
                 .position = SidebarTreeController::DropPosition::kInside},
                Page(u"X", "https://x.example/"), Now(), &created));
  // An untitled page is refused as a whole.
  EXPECT_EQ(Result::kInvalidArgument,
            controller.CreateImportedNodeAtDrop(
                {.workspace_id = workspace_.id},
                Folder(u"Ordner", {Page(u"", "https://x.example/")}), Now(),
                &created));
  EXPECT_EQ(1u, Children(std::nullopt).size());
}

}  // namespace
}  // namespace ahoi::sidebar
