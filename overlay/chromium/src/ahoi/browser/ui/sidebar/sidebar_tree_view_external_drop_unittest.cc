// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tab_list_hooks.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "base/functional/bind.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "url/gurl.h"

namespace ahoi::sidebar {
namespace {

// #79: a link from a page or another app lands at the pointed slot of the
// saved tree and only ever reaches the host's import; no row is rewritten.
class SidebarTreeViewExternalDropTest : public SidebarTreeViewTest {
 protected:
  SidebarTabListHooks RecordingHooks() {
    SidebarTabListHooks hooks;
    hooks.drop_external = base::BindRepeating(
        [](std::vector<SidebarTreeController::DropTarget>* drops,
           const ui::OSExchangeData&,
           const SidebarTreeController::DropTarget& target) {
          drops->push_back(target);
          return true;
        },
        &drops_);
    return hooks;
  }

  std::vector<SidebarTreeController::DropTarget> drops_;
};

TEST_F(SidebarTreeViewExternalDropTest, LinkOnFolderLandsInside) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode folder =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kFolder,
               u"Lesen", "a");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));

  auto view = NewTreeView();
  ui::OSExchangeData data;
  data.SetURL(GURL("https://example.org/artikel"), u"Artikel");
  // Without the host's hooks the tree keeps its sidebar-only contract.
  EXPECT_FALSE(view->CanDrop(data));

  view->SetTabListHooks(RecordingHooks());
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  EXPECT_TRUE(view->CanDrop(data));
  const gfx::PointF inside(120, SidebarTreeRowView::kRowHeight / 2);
  ui::DropTargetEvent event(data, inside, inside,
                            ui::DragDropTypes::DRAG_COPY);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kCopy),
            view->OnDragUpdated(event));
  views::View::DropCallback drop = view->GetDropCallback(event);
  ASSERT_TRUE(drop);
  ui::mojom::DragOperation output = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, output, /*drag_image_layer_owner=*/nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kCopy, output);
  ASSERT_EQ(1u, drops_.size());
  EXPECT_EQ(folder.id, drops_[0].target_node_id);
  EXPECT_EQ(SidebarTreeController::DropPosition::kInside, drops_[0].position);
}

TEST_F(SidebarTreeViewExternalDropTest, LinkOnSavedPageNeverReplacesIt) {
  tab_tree::Workspace workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  tab_tree::TreeNode page =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Seite", "a");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(page));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));

  auto view = NewTreeView();
  view->SetTabListHooks(RecordingHooks());
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  ui::OSExchangeData data;
  data.SetURL(GURL("https://example.org/neu"), u"Neu");
  // The row's center would be a split for a tab; a foreign link takes the
  // nearer slot beside the page instead.
  const gfx::PointF center(120, SidebarTreeRowView::kRowHeight / 2 + 1);
  ui::DropTargetEvent event(data, center, center,
                            ui::DragDropTypes::DRAG_COPY);
  EXPECT_EQ(static_cast<int>(ui::mojom::DragOperation::kCopy),
            view->OnDragUpdated(event));
  views::View::DropCallback drop = view->GetDropCallback(event);
  ASSERT_TRUE(drop);
  ui::mojom::DragOperation output = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, output, /*drag_image_layer_owner=*/nullptr);
  ASSERT_EQ(1u, drops_.size());
  EXPECT_EQ(page.id, drops_[0].target_node_id);
  EXPECT_NE(SidebarTreeController::DropPosition::kInside, drops_[0].position);
}

}  // namespace
}  // namespace ahoi::sidebar
