// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// #79 Z3 from the dropped exchange data to the saved tree, as the saved-tree
// drop hook in sidebar_tab_list_host.cc runs it: read the drop, turn every
// bookmark folder into an imported node and create it at the drop slot.
//
// K4: a bookmark folder (bookmark bar, manager or another profile) becomes a
// saved folder with its pages.
// K1: a link from another app opens like a link from a page; only another
// app or the Finder may also hand over a local file.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_import.h"
#include "base/files/file_path.h"
#include "base/files/scoped_temp_dir.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "components/bookmarks/browser/bookmark_node_data.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ahoi::sidebar {
namespace {

using Element = bookmarks::BookmarkNodeData::Element;
using Result = tab_tree::TabTreeStore::Result;

Element UrlElement(const char* url, std::u16string title) {
  Element element;
  element.is_url = true;
  element.url = GURL(url);
  element.title = std::move(title);
  return element;
}

Element FolderElement(std::u16string title, std::vector<Element> children) {
  Element element;
  element.is_url = false;
  element.title = std::move(title);
  element.children = std::move(children);
  return element;
}

class SidebarExternalDropChainTest : public testing::Test {
 public:
  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    ASSERT_TRUE(
        store_.Initialize(temp_dir_.GetPath().AppendASCII("Drop.sqlite")));
    workspace_.id = base::Uuid::GenerateRandomV4();
    workspace_.name = u"Hafen";
    workspace_.icon = u"folder";
    workspace_.sort_key = "a";
    workspace_.created_at = base::Time::UnixEpoch() + base::Seconds(1);
    workspace_.modified_at = workspace_.created_at;
    ASSERT_EQ(Result::kOk, store_.CreateWorkspace(workspace_));
  }

 protected:
  // The saved-tree drop hook: every page, then every folder, each right
  // after the previous root.
  size_t DropOnTreeRoot(const ui::OSExchangeData& data,
                        SidebarTreeController* controller) {
    const std::optional<drag::ExternalTabDrop> drop =
        drag::ReadExternalTabDrop(data);
    if (!drop.has_value()) {
      return 0;
    }
    std::vector<SidebarImportedNode> roots;
    for (const drag::ExternalDropPage& page : drop->pages) {
      roots.emplace_back(page.title, page.url);
    }
    for (const drag::ExternalDropFolder& folder : drop->folders) {
      roots.push_back(ImportedNodeFromDroppedFolder(folder));
    }
    SidebarTreeController::DropTarget slot{
        .workspace_id = workspace_.id,
        .target_node_id = std::nullopt,
        .position = SidebarTreeController::DropPosition::kInside};
    size_t created = 0;
    for (const SidebarImportedNode& root : roots) {
      base::Uuid root_id;
      if (controller->CreateImportedNodeAtDrop(slot, root, Now(), &root_id) !=
          Result::kOk) {
        break;
      }
      ++created;
      slot = {.workspace_id = workspace_.id,
              .target_node_id = root_id,
              .position = SidebarTreeController::DropPosition::kAfter};
    }
    return created;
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

// K4: the bookmark data a bookmark folder drag writes becomes one saved
// folder whose pages and subfolder keep their order; ⌘Z removes it again.
TEST_F(SidebarExternalDropChainTest, BookmarkFolderBecomesSavedFolder) {
  bookmarks::BookmarkNodeData bookmarks;
  bookmarks.elements = {FolderElement(
      u"Hafenamt",
      {UrlElement("https://hafen.example/liegeplaetze", u"Liegeplätze"),
       FolderElement(u"Wetter",
                     {UrlElement("https://wetter.example/", u"Wind")}),
       UrlElement("javascript:alert(1)", u"Skript"),
       UrlElement("https://hafen.example/gebuehren", u"Gebühren")})};
  ui::OSExchangeData data;
  bookmarks.Write(base::FilePath(), &data);
  ASSERT_TRUE(drag::HasExternalTabDropData(data));

  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));
  ASSERT_EQ(1u, DropOnTreeRoot(data, &controller));

  const std::vector<tab_tree::TreeNode> root = Children(std::nullopt);
  ASSERT_EQ(1u, root.size());
  EXPECT_EQ(tab_tree::TreeNodeType::kFolder, root[0].type);
  EXPECT_EQ(u"Hafenamt", root[0].title);

  // The script bookmark is left out; everything else keeps its order.
  const std::vector<tab_tree::TreeNode> inside = Children(root[0].id);
  ASSERT_EQ(3u, inside.size());
  EXPECT_EQ(tab_tree::TreeNodeType::kSavedPage, inside[0].type);
  EXPECT_EQ(GURL("https://hafen.example/liegeplaetze"), inside[0].url);
  EXPECT_EQ(u"Liegeplätze", inside[0].title);
  EXPECT_EQ(tab_tree::TreeNodeType::kFolder, inside[1].type);
  EXPECT_EQ(u"Wetter", inside[1].title);
  EXPECT_EQ(GURL("https://hafen.example/gebuehren"), inside[2].url);
  const std::vector<tab_tree::TreeNode> weather = Children(inside[1].id);
  ASSERT_EQ(1u, weather.size());
  EXPECT_EQ(GURL("https://wetter.example/"), weather[0].url);

  ASSERT_EQ(Result::kOk, controller.UndoLastMutation());
  EXPECT_TRUE(Children(std::nullopt).empty());
}

// K4: an untitled bookmark folder still becomes a folder.
TEST_F(SidebarExternalDropChainTest, UntitledBookmarkFolderGetsAName) {
  drag::ExternalDropFolder folder;
  drag::ExternalDropFolder::Entry entry;
  entry.page =
      drag::ExternalDropPage{.url = GURL("https://a.example/"), .title = u"A"};
  folder.entries.push_back(std::move(entry));
  const SidebarImportedNode node = ImportedNodeFromDroppedFolder(folder);
  EXPECT_TRUE(node.is_folder());
  EXPECT_FALSE(node.title.empty());
  ASSERT_EQ(1u, node.children.size());
  EXPECT_EQ(GURL("https://a.example/"), node.children[0].url);
}

// K1: a link dragged from another app (no renderer taint) becomes a saved
// page at the drop slot, exactly like a link from a page.
TEST_F(SidebarExternalDropChainTest, LinkFromAnotherAppBecomesSavedPage) {
  ui::OSExchangeData data;
  data.SetURL(GURL("https://hafen.example/fahrplan"), u"Fahrplan");
  ASSERT_FALSE(data.IsRendererTainted());

  SidebarTreeController controller(&store_);
  ASSERT_EQ(Result::kOk, controller.ActivateWorkspace(workspace_.id));
  ASSERT_EQ(1u, DropOnTreeRoot(data, &controller));
  const std::vector<tab_tree::TreeNode> root = Children(std::nullopt);
  ASSERT_EQ(1u, root.size());
  EXPECT_EQ(tab_tree::TreeNodeType::kSavedPage, root[0].type);
  EXPECT_EQ(GURL("https://hafen.example/fahrplan"), root[0].url);
}

// K1: only another app or the Finder may hand over a local file; the same
// file link dragged out of a page opens nothing.
TEST_F(SidebarExternalDropChainTest, OnlyAnotherAppMayDropALocalFile) {
  const GURL file("file:///Users/test/Seekarte.html");
  ui::OSExchangeData from_app;
  from_app.SetURL(file, u"Seekarte");
  const std::optional<drag::ExternalTabDrop> app_drop =
      drag::ReadExternalTabDrop(from_app);
  ASSERT_TRUE(app_drop.has_value());
  ASSERT_EQ(1u, app_drop->pages.size());
  EXPECT_TRUE(app_drop->pages[0].url.SchemeIsFile());

  ui::OSExchangeData from_page;
  from_page.SetURL(file, u"Seekarte");
  from_page.MarkRendererTaintedFromOrigin(
      url::Origin::Create(GURL("https://fremd.example/")));
  EXPECT_FALSE(drag::ReadExternalTabDrop(from_page).has_value());
}

}  // namespace
}  // namespace ahoi::sidebar
