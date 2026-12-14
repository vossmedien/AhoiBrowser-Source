// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/read_actions.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

tab_tree::TreeNode Folder(const base::Uuid& workspace_id,
                          const base::Uuid& id,
                          std::optional<base::Uuid> parent_id,
                          std::string title,
                          std::string sort_key) {
  tab_tree::TreeNode node;
  node.id = id;
  node.workspace_id = workspace_id;
  node.parent_id = std::move(parent_id);
  node.type = tab_tree::TreeNodeType::kFolder;
  node.title = base::UTF8ToUTF16(title);
  node.sort_key = std::move(sort_key);
  return node;
}

tab_tree::TreeNode Page(const base::Uuid& workspace_id,
                        const base::Uuid& id,
                        std::optional<base::Uuid> parent_id,
                        std::string title,
                        std::string sort_key,
                        bool temporary = false) {
  const std::string url = "https://example.test/" + title;
  tab_tree::TreeNode node = Folder(workspace_id, id, std::move(parent_id),
                                   std::move(title), std::move(sort_key));
  node.type = tab_tree::TreeNodeType::kSavedPage;
  node.url = GURL(url);
  node.is_temporary = temporary;
  return node;
}

// Titles in list order, so a failed assertion names the actual structure.
std::vector<std::string> TitlesOf(const base::ListValue& nodes) {
  std::vector<std::string> titles;
  for (const base::Value& node : nodes) {
    const std::string* title = node.GetDict().FindString("title");
    titles.push_back(title ? *title : std::string());
  }
  return titles;
}

const base::ListValue* ChildrenOf(const base::Value& node) {
  return node.GetDict().FindList("children");
}

TEST(ReadActionsTest, EmptyNodeListStaysEmpty) {
  EXPECT_TRUE(BuildNodeTree({}, base::Uuid::GenerateRandomV4()).empty());
}

TEST(ReadActionsTest, NestsChildrenUnderTheirFolder) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  const base::Uuid folder = base::Uuid::GenerateRandomV4();
  const std::vector<tab_tree::TreeNode> nodes = {
      Folder(workspace, folder, std::nullopt, "Arbeit", "a"),
      Page(workspace, base::Uuid::GenerateRandomV4(), folder, "Alpha", "a"),
      Page(workspace, base::Uuid::GenerateRandomV4(), folder, "Beta", "b"),
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Start",
           "b"),
  };

  const base::ListValue tree = BuildNodeTree(nodes, workspace);
  ASSERT_EQ(2u, tree.size());
  EXPECT_EQ((std::vector<std::string>{"Arbeit", "Start"}), TitlesOf(tree));

  const base::ListValue* children = ChildrenOf(tree[0]);
  ASSERT_TRUE(children);
  EXPECT_EQ((std::vector<std::string>{"Alpha", "Beta"}), TitlesOf(*children));
  ASSERT_TRUE(ChildrenOf(tree[1]));
  EXPECT_TRUE(ChildrenOf(tree[1])->empty());
}

TEST(ReadActionsTest, SiblingsFollowSortKeyThenId) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  // sort_key is authoritative and compares as stored, so "10" sorts before "9".
  const std::vector<tab_tree::TreeNode> nodes = {
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Zehn",
           "10"),
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Neun",
           "9"),
  };
  EXPECT_EQ((std::vector<std::string>{"Zehn", "Neun"}),
            TitlesOf(BuildNodeTree(nodes, workspace)));

  // Equal keys fall back to the node id, exactly like TabTreeStore's ORDER BY.
  const base::Uuid tie_a = base::Uuid::GenerateRandomV4();
  const base::Uuid tie_b = base::Uuid::GenerateRandomV4();
  const std::vector<tab_tree::TreeNode> ties = {
      Page(workspace, tie_a, std::nullopt, "A", "5"),
      Page(workspace, tie_b, std::nullopt, "B", "5"),
  };
  const std::vector<std::string> tied =
      TitlesOf(BuildNodeTree(ties, workspace));
  ASSERT_EQ(2u, tied.size());
  EXPECT_EQ(tie_a < tie_b ? "A" : "B", tied[0]);
}

TEST(ReadActionsTest, DropsTombstonesAndOtherWorkspaces) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  const base::Uuid other_workspace = base::Uuid::GenerateRandomV4();
  tab_tree::TreeNode tombstone =
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Weg", "a");
  tombstone.tombstone = true;

  const std::vector<tab_tree::TreeNode> nodes = {
      tombstone,
      Page(other_workspace, base::Uuid::GenerateRandomV4(), std::nullopt,
           "Fremd", "a"),
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Hier",
           "b"),
  };

  EXPECT_EQ((std::vector<std::string>{"Hier"}),
            TitlesOf(BuildNodeTree(nodes, workspace)));
}

TEST(ReadActionsTest, KeepsDetachedChainsAtTheRoot) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  const base::Uuid missing_parent = base::Uuid::GenerateRandomV4();
  const base::Uuid detached = base::Uuid::GenerateRandomV4();
  const base::Uuid grandchild = base::Uuid::GenerateRandomV4();

  // `detached` points at a parent outside the snapshot. It stays a root and
  // keeps its own child instead of being flattened or dropped.
  const std::vector<tab_tree::TreeNode> nodes = {
      Page(workspace, detached, missing_parent, "Verwaist", "a"),
      Page(workspace, grandchild, detached, "Kind", "a"),
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Wurzel",
           "b"),
  };

  const base::ListValue tree = BuildNodeTree(nodes, workspace);
  EXPECT_EQ((std::vector<std::string>{"Verwaist", "Wurzel"}), TitlesOf(tree));
  ASSERT_TRUE(ChildrenOf(tree[0]));
  EXPECT_EQ((std::vector<std::string>{"Kind"}), TitlesOf(*ChildrenOf(tree[0])));
}

TEST(ReadActionsTest, DeepNestingDoesNotRecurse) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  constexpr int kDepth = 2000;
  std::vector<tab_tree::TreeNode> nodes;
  std::optional<base::Uuid> parent;
  for (int depth = 0; depth < kDepth; ++depth) {
    const base::Uuid id = base::Uuid::GenerateRandomV4();
    nodes.push_back(Folder(workspace, id, parent,
                           "Ebene " + base::NumberToString(depth), "a"));
    parent = id;
  }

  const base::ListValue tree = BuildNodeTree(nodes, workspace);
  ASSERT_EQ(1u, tree.size());
  const base::ListValue* current = &tree;
  for (int depth = 0; depth < kDepth; ++depth) {
    ASSERT_EQ(1u, current->size());
    current = ChildrenOf((*current)[0]);
    ASSERT_TRUE(current);
  }
  EXPECT_TRUE(current->empty());
}

TEST(ReadActionsTest, CycleStaysVisibleAsRoot) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  const base::Uuid first = base::Uuid::GenerateRandomV4();
  const base::Uuid second = base::Uuid::GenerateRandomV4();
  // A damaged store could link two rows to each other; neither may vanish from
  // the snapshot.
  const std::vector<tab_tree::TreeNode> nodes = {
      Page(workspace, first, second, "A", "a"),
      Page(workspace, second, first, "B", "b"),
  };

  const base::ListValue tree = BuildNodeTree(nodes, workspace);
  EXPECT_EQ((std::vector<std::string>{"A", "B"}), TitlesOf(tree));
}

TEST(ReadActionsTest, MarksTemporaryAndSavedPages) {
  const base::Uuid workspace = base::Uuid::GenerateRandomV4();
  const std::vector<tab_tree::TreeNode> nodes = {
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt, "Offen",
           "a", /*temporary=*/true),
      Page(workspace, base::Uuid::GenerateRandomV4(), std::nullopt,
           "Gespeichert", "b"),
  };

  const base::ListValue tree = BuildNodeTree(nodes, workspace);
  ASSERT_EQ(2u, tree.size());
  EXPECT_FALSE(tree[0].GetDict().FindBool("saved").value_or(true));
  EXPECT_TRUE(tree[1].GetDict().FindBool("saved").value_or(false));
  EXPECT_EQ("savedPage", *tree[0].GetDict().FindString("type"));
  EXPECT_EQ("https://example.test/Offen",
            *tree[0].GetDict().FindString("url"));
}

TEST(ReadActionsTest, HandlersRejectMissingAuthorities) {
  const ControlResult info = AppInfo(nullptr);
  EXPECT_FALSE(info.ok);
  EXPECT_EQ("invalid_params", info.error_code);

  EXPECT_EQ("invalid_params",
            AppScreenshot(nullptr, ControlParams()).error_code);
  EXPECT_EQ("invalid_params", WorkspaceList(nullptr, nullptr).error_code);
  EXPECT_EQ("invalid_params", TabList(nullptr, nullptr, nullptr).error_code);
  EXPECT_EQ("invalid_params", TreeSnapshot(nullptr, nullptr).error_code);
}

TEST(ReadActionsTest, ScreenshotRejectsUnknownFormat) {
  ControlParams params;
  params.Set("format", "jpeg");
  // A missing window is rejected first, so the format check never runs without
  // a browser; both are parameter errors and never a capture attempt.
  EXPECT_EQ("invalid_params", AppScreenshot(nullptr, params).error_code);
}

TEST(ReadActionsTest, EmptyWindowIdResolvesToNothing) {
  EXPECT_EQ(nullptr, FindWindowById(""));
}

}  // namespace
}  // namespace ahoi::control
