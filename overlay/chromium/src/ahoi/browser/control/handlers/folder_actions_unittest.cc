// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Z7 folder tools against a real tree store: the path rules (no move into
// itself or a descendant, no foreign workspace, folders only), the delete
// confirmation and the order-preserving dissolve.

#include "ahoi/browser/control/handlers/folder_actions.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/tab_tree/tab_tree_store.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control::folder_actions {
namespace {

using Store = tab_tree::TabTreeStore;

class FolderActionsTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(
        store_.Initialize(temp_dir_.GetPath().AppendASCII("Tree.sqlite")));
    work_ = AddWorkspace(u"Work", "a");
    home_ = AddWorkspace(u"Home", "b");
  }

  tab_tree::Workspace AddWorkspace(std::u16string name, std::string key) {
    tab_tree::Workspace workspace;
    workspace.id = base::Uuid::GenerateRandomV4();
    workspace.name = std::move(name);
    workspace.icon = u"folder";
    workspace.sort_key = std::move(key);
    workspace.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    workspace.modified_at = workspace.created_at;
    EXPECT_EQ(Store::Result::kOk, store_.CreateWorkspace(workspace));
    return workspace;
  }

  tab_tree::TreeNode AddNode(const tab_tree::Workspace& workspace,
                             std::optional<base::Uuid> parent,
                             tab_tree::TreeNodeType type,
                             std::u16string title,
                             std::string key) {
    tab_tree::TreeNode node;
    node.id = base::Uuid::GenerateRandomV4();
    node.workspace_id = workspace.id;
    node.parent_id = parent;
    node.type = type;
    node.title = std::move(title);
    node.sort_key = std::move(key);
    if (type == tab_tree::TreeNodeType::kSavedPage) {
      node.url = GURL("https://example.test/" + node.sort_key);
    }
    node.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    node.modified_at = node.created_at;
    EXPECT_EQ(Store::Result::kOk, store_.CreateNode(node));
    return node;
  }

  tab_tree::TreeNode Folder(const tab_tree::Workspace& workspace,
                            std::optional<base::Uuid> parent,
                            std::u16string title,
                            std::string key) {
    return AddNode(workspace, parent, tab_tree::TreeNodeType::kFolder,
                   std::move(title), std::move(key));
  }

  tab_tree::TreeNode Page(const tab_tree::Workspace& workspace,
                          std::optional<base::Uuid> parent,
                          std::string key) {
    return AddNode(workspace, parent, tab_tree::TreeNodeType::kSavedPage,
                   u"Page " + base::UTF8ToUTF16(key), std::move(key));
  }

  tab_tree::TreeNode Read(const base::Uuid& id) {
    tab_tree::TreeNode node;
    EXPECT_EQ(Store::Result::kOk, store_.GetNode(id, &node));
    return node;
  }

  std::vector<base::Uuid> Children(const tab_tree::Workspace& workspace,
                                   std::optional<base::Uuid> parent) {
    std::vector<tab_tree::TreeNode> nodes;
    EXPECT_EQ(Store::Result::kOk,
              store_.GetChildren(workspace.id, parent, &nodes));
    std::vector<base::Uuid> ids;
    for (const tab_tree::TreeNode& node : nodes) {
      if (!node.tombstone) {
        ids.push_back(node.id);
      }
    }
    return ids;
  }

  static std::string Id(const base::Uuid& id) {
    return id.AsLowercaseString();
  }

  ControlResult Call(FolderTool tool, base::DictValue params) {
    return tool(&store_, params, base::Time::Now());
  }

  base::ScopedTempDir temp_dir_;
  Store store_;
  tab_tree::Workspace work_;
  tab_tree::Workspace home_;
};

TEST_F(FolderActionsTest, CreatesARootFolderAndASubfolder) {
  ControlResult root = Call(&Create, base::DictValue()
                                         .Set("workspaceId", Id(work_.id))
                                         .Set("title", "  Research  "));
  ASSERT_TRUE(root.ok) << root.error_message;
  const std::string* root_id = root.value.FindString("folderId");
  ASSERT_TRUE(root_id);
  const tab_tree::TreeNode created =
      Read(base::Uuid::ParseLowercase(*root_id));
  EXPECT_EQ(created.title, u"Research");
  EXPECT_EQ(created.type, tab_tree::TreeNodeType::kFolder);
  EXPECT_FALSE(created.parent_id);

  ControlResult sub = Call(&Create, base::DictValue()
                                        .Set("workspaceId", Id(work_.id))
                                        .Set("title", "Papers")
                                        .Set("parentFolderId", *root_id));
  ASSERT_TRUE(sub.ok) << sub.error_message;
  EXPECT_EQ(Read(base::Uuid::ParseLowercase(*sub.value.FindString("folderId")))
                .parent_id,
            created.id);
}

TEST_F(FolderActionsTest, CreateRejectsBadTitlesAndForeignParents) {
  const tab_tree::TreeNode home_folder = Folder(home_, std::nullopt, u"H", "a");
  const tab_tree::TreeNode page = Page(work_, std::nullopt, "b");
  const std::string too_long(kMaxFolderTitleChars + 1, 'x');
  // "\a" is BEL (U+0007), a control character inside the title.
  const char* bad_titles[] = {"", "   ", "a\ab"};
  for (const char* title : bad_titles) {
    EXPECT_EQ(Call(&Create, base::DictValue()
                                .Set("workspaceId", Id(work_.id))
                                .Set("title", title))
                  .error_code,
              "invalid_params")
        << title;
  }
  EXPECT_EQ(Call(&Create, base::DictValue()
                              .Set("workspaceId", Id(work_.id))
                              .Set("title", too_long))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Call(&Create, base::DictValue()
                              .Set("workspaceId", Id(work_.id))
                              .Set("title", "X")
                              .Set("parentFolderId", Id(home_folder.id)))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Call(&Create, base::DictValue()
                              .Set("workspaceId", Id(work_.id))
                              .Set("title", "X")
                              .Set("parentFolderId", Id(page.id)))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Call(&Create,
                 base::DictValue()
                     .Set("workspaceId",
                          Id(base::Uuid::GenerateRandomV4()))
                     .Set("title", "X"))
                .error_code,
            "not_found");
}

TEST_F(FolderActionsTest, RenameTouchesFoldersOnly) {
  const tab_tree::TreeNode folder = Folder(work_, std::nullopt, u"Old", "a");
  const tab_tree::TreeNode page = Page(work_, std::nullopt, "b");
  ASSERT_TRUE(Call(&Rename, base::DictValue()
                                .Set("folderId", Id(folder.id))
                                .Set("title", "New"))
                  .ok);
  EXPECT_EQ(Read(folder.id).title, u"New");
  EXPECT_EQ(Call(&Rename, base::DictValue()
                              .Set("folderId", Id(page.id))
                              .Set("title", "New"))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Read(page.id).title, page.title);
}

TEST_F(FolderActionsTest, AFolderNeverMovesIntoItselfOrItsDescendants) {
  const tab_tree::TreeNode outer = Folder(work_, std::nullopt, u"Outer", "a");
  const tab_tree::TreeNode inner = Folder(work_, outer.id, u"Inner", "a");
  const tab_tree::TreeNode deepest = Folder(work_, inner.id, u"Deep", "a");

  for (const tab_tree::TreeNode* target : {&outer, &inner, &deepest}) {
    const ControlResult result =
        Call(&Move, base::DictValue()
                        .Set("folderId", Id(outer.id))
                        .Set("intoFolderId", Id(target->id)));
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error_code, "conflict");
  }
  EXPECT_FALSE(Read(outer.id).parent_id);
  EXPECT_EQ(Read(inner.id).parent_id, outer.id);
}

TEST_F(FolderActionsTest, MoveRejectsForeignWorkspacesAndNonFolderTargets) {
  const tab_tree::TreeNode folder = Folder(work_, std::nullopt, u"F", "a");
  const tab_tree::TreeNode page = Page(work_, std::nullopt, "b");
  const tab_tree::TreeNode foreign = Folder(home_, std::nullopt, u"H", "a");

  EXPECT_EQ(Call(&Move, base::DictValue()
                            .Set("folderId", Id(folder.id))
                            .Set("intoFolderId", Id(foreign.id)))
                .error_code,
            "unsupported");
  EXPECT_EQ(Call(&Move, base::DictValue()
                            .Set("folderId", Id(folder.id))
                            .Set("intoFolderId", Id(page.id)))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Call(&Move, base::DictValue()
                            .Set("folderId", Id(page.id))
                            .Set("toRoot", true))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Call(&Move, base::DictValue()
                            .Set("folderId", Id(folder.id))
                            .Set("toRoot", true)
                            .Set("beforeNodeId", Id(page.id)))
                .error_code,
            "invalid_params");
  EXPECT_EQ(Read(folder.id).workspace_id, work_.id);
  EXPECT_FALSE(Read(folder.id).parent_id);
}

TEST_F(FolderActionsTest, MovesIntoAFolderAndBackToTheRoot) {
  const tab_tree::TreeNode a = Folder(work_, std::nullopt, u"A", "a");
  const tab_tree::TreeNode b = Folder(work_, std::nullopt, u"B", "b");
  ASSERT_TRUE(Call(&Move, base::DictValue()
                              .Set("folderId", Id(a.id))
                              .Set("intoFolderId", Id(b.id)))
                  .ok);
  EXPECT_EQ(Read(a.id).parent_id, b.id);
  ASSERT_TRUE(Call(&Move, base::DictValue()
                              .Set("folderId", Id(a.id))
                              .Set("beforeNodeId", Id(b.id)))
                  .ok);
  EXPECT_EQ(Children(work_, std::nullopt),
            (std::vector<base::Uuid>{a.id, b.id}));
}

TEST_F(FolderActionsTest, DissolveKeepsTheChildrenInOrderAtTheFolderPlace) {
  const tab_tree::TreeNode before = Page(work_, std::nullopt, "a");
  const tab_tree::TreeNode folder = Folder(work_, std::nullopt, u"F", "b");
  const tab_tree::TreeNode after = Page(work_, std::nullopt, "c");
  const tab_tree::TreeNode one = Page(work_, folder.id, "a");
  const tab_tree::TreeNode two = Folder(work_, folder.id, u"Sub", "b");
  const tab_tree::TreeNode three = Page(work_, folder.id, "c");
  const tab_tree::TreeNode nested = Page(work_, two.id, "a");

  const ControlResult result =
      Call(&Dissolve, base::DictValue().Set("folderId", Id(folder.id)));
  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(result.value.FindInt("moved"), 3);
  EXPECT_EQ(Children(work_, std::nullopt),
            (std::vector<base::Uuid>{before.id, one.id, two.id, three.id,
                                     after.id}));
  // Nothing inside was deleted, and the subfolder kept its content.
  EXPECT_EQ(Read(nested.id).parent_id, two.id);
  EXPECT_FALSE(Read(nested.id).tombstone);
  EXPECT_TRUE(Read(folder.id).tombstone);
}

TEST_F(FolderActionsTest, DeleteNeedsExactlyConfirmTrue) {
  const tab_tree::TreeNode folder = Folder(work_, std::nullopt, u"F", "a");
  const tab_tree::TreeNode page = Page(work_, folder.id, "a");
  std::vector<base::Value> refused;
  refused.emplace_back(false);
  refused.emplace_back("true");
  refused.emplace_back(1);
  for (base::Value& confirm : refused) {
    EXPECT_EQ(Call(&Delete, base::DictValue()
                                .Set("folderId", Id(folder.id))
                                .Set("confirm", std::move(confirm)))
                  .error_code,
              "invalid_params");
  }
  EXPECT_EQ(
      Call(&Delete, base::DictValue().Set("folderId", Id(folder.id)))
          .error_code,
      "invalid_params");
  EXPECT_FALSE(Read(folder.id).tombstone);

  // A saved page is not a folder, even with confirmation.
  EXPECT_EQ(Call(&Delete, base::DictValue()
                              .Set("folderId", Id(page.id))
                              .Set("confirm", true))
                .error_code,
            "invalid_params");

  ASSERT_TRUE(Call(&Delete, base::DictValue()
                                .Set("folderId", Id(folder.id))
                                .Set("confirm", true))
                  .ok);
  EXPECT_TRUE(Read(folder.id).tombstone);
  EXPECT_EQ(Call(&Rename, base::DictValue()
                              .Set("folderId", Id(folder.id))
                              .Set("title", "Again"))
                .error_code,
            "not_found");
}

}  // namespace
}  // namespace ahoi::control::folder_actions
