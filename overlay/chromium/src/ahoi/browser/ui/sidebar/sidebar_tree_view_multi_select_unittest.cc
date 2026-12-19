// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <vector>

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"

namespace ahoi::sidebar {
namespace {

class RuntimeSelectionDelegate : public RecordingDelegate {
 public:
  std::vector<base::Uuid> GetMultiSelectionRowOrder() const override {
    return order;
  }
  std::optional<base::Uuid> GetMultiSelectionActiveNode() const override {
    return active;
  }
  void OnMultiSelectionChanged() override { ++changes; }
  bool DeleteMultiSelectedNodes(std::vector<base::Uuid> node_ids,
                                uint64_t selection_revision) override {
    if (!handle_multi_delete) {
      return false;
    }
    deleted_ids = std::move(node_ids);
    deleted_revision = selection_revision;
    return true;
  }
  void ShowNodeContextMenu(std::optional<base::Uuid> node_id,
                           const gfx::Point&,
                           ui::mojom::MenuSourceType) override {
    context_menu_node = std::move(node_id);
  }
  std::vector<base::Uuid> order;
  std::optional<base::Uuid> active;
  int changes = 0;
  bool handle_multi_delete = false;
  std::vector<base::Uuid> deleted_ids;
  uint64_t deleted_revision = 0;
  std::optional<base::Uuid> context_menu_node;
};

void Click(SidebarTreeView& view, const base::Uuid& node_id, int modifiers) {
  SidebarTreeRowView* row = view.GetMaterializedRowForTesting(node_id);
  ASSERT_NE(nullptr, row);
  const gfx::Point point(80, SidebarTreeRowView::kRowHeight / 2);
  const int flags = ui::EF_LEFT_MOUSE_BUTTON | modifiers;
  ui::MouseEvent press(ui::EventType::kMousePressed, point, point,
                       base::TimeTicks::Now(), flags, ui::EF_LEFT_MOUSE_BUTTON);
  ui::MouseEvent release(ui::EventType::kMouseReleased, point, point,
                         base::TimeTicks::Now(), flags,
                         ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(row->OnMousePressed(press));
  row->OnMouseReleased(release);
}

TEST_F(SidebarTreeViewTest, CommandAndShiftClickBuildAMultiSelection) {
  tab_tree::Workspace workspace = MakeWorkspace();
  tab_tree::TreeNode a = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  tab_tree::TreeNode b = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  tab_tree::TreeNode c = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"C", "c");
  auto view = NewTreeView();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {a, b, c}));
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));

  // ⌘-click adds to the selected row and does not activate anything.
  Click(*view, c.id, ui::EF_COMMAND_DOWN);
  EXPECT_EQ((std::vector<base::Uuid>{a.id, c.id}), view->multi_selection());
  EXPECT_FALSE(delegate_.activated_node.has_value());

  // ⇧-click replaces it with the range from the anchor (c) to b.
  Click(*view, b.id, ui::EF_SHIFT_DOWN);
  EXPECT_EQ((std::vector<base::Uuid>{b.id, c.id}), view->multi_selection());

  // ⌘-click on a selected row removes it.
  Click(*view, c.id, ui::EF_COMMAND_DOWN);
  EXPECT_EQ((std::vector<base::Uuid>{b.id}), view->multi_selection());

  // A plain click clears the multi-selection and activates as before.
  Click(*view, a.id, 0);
  EXPECT_TRUE(view->multi_selection().empty());
  EXPECT_EQ(a.id, delegate_.activated_node);
}

TEST_F(SidebarTreeViewTest, EscapeClearsTheMultiSelection) {
  tab_tree::Workspace workspace = MakeWorkspace();
  tab_tree::TreeNode a = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  tab_tree::TreeNode b = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  auto view = NewTreeView();
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {a, b}));
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));

  Click(*view, b.id, ui::EF_COMMAND_DOWN);
  ASSERT_EQ(2u, view->multi_selection().size());
  ui::KeyEvent escape(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE,
                      ui::EF_NONE);
  EXPECT_TRUE(view->OnKeyPressed(escape));
  EXPECT_TRUE(view->multi_selection().empty());
}

TEST_F(SidebarTreeViewTest, RuntimeSelectionUsesVisibleOrderAndSharedActiveNode) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const auto saved = MakeNode(workspace, std::nullopt,
                             tab_tree::TreeNodeType::kSavedPage, u"Saved", "a");
  const auto alpha = base::Uuid::GenerateRandomV4();
  const auto gamma = base::Uuid::GenerateRandomV4();
  RuntimeSelectionDelegate runtime;
  // Runtime identities need no materialized saved row; visible order wins.
  runtime.order = {saved.id, gamma, alpha};
  runtime.active = alpha;
  auto view = std::make_unique<SidebarTreeView>(
      controller_.get(), &runtime, u"Tabs", u"Split with");
  view->SetBounds(0, 0, 240, 320);
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(std::nullopt, {saved}));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));
  const gfx::Point point(80, 18);
  ui::MouseEvent command(ui::EventType::kMouseReleased, point, point,
                         base::TimeTicks::Now(),
                         ui::EF_LEFT_MOUSE_BUTTON | ui::EF_COMMAND_DOWN,
                         ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(gamma, command));
  EXPECT_EQ((std::vector<base::Uuid>{gamma, alpha}), view->multi_selection());
  EXPECT_FALSE(runtime.activated_node);
  // The saved-row caller uses the same order and the runtime anchor.
  Click(*view, saved.id, ui::EF_SHIFT_DOWN);
  EXPECT_EQ((std::vector<base::Uuid>{saved.id, gamma}), view->multi_selection());
  EXPECT_FALSE(runtime.activated_node);
  view->ClearMultiSelection();
  EXPECT_EQ(3, runtime.changes);
}

TEST_F(SidebarTreeViewTest, HiddenRuntimeRowsLoseSelectionWhenGroupCollapses) {
  const auto workspace = MakeWorkspace();
  const auto alpha = base::Uuid::GenerateRandomV4();
  const auto gamma = base::Uuid::GenerateRandomV4();
  RuntimeSelectionDelegate runtime;
  runtime.order = {alpha, gamma};
  runtime.active = alpha;
  auto view = std::make_unique<SidebarTreeView>(
      controller_.get(), &runtime, u"Tabs", u"Split with");
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ui::MouseEvent command(ui::EventType::kMouseReleased, gfx::Point(),
                         gfx::Point(), base::TimeTicks::Now(),
                         ui::EF_LEFT_MOUSE_BUTTON | ui::EF_COMMAND_DOWN,
                         ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(gamma, command));
  ASSERT_EQ((std::vector<base::Uuid>{alpha, gamma}), view->multi_selection());
  runtime.order = {alpha};
  view->PruneMultiSelectionToVisibleRows();
  EXPECT_FALSE(view->IsMultiSelected(gamma));
  EXPECT_EQ((std::vector<base::Uuid>{alpha}), view->multi_selection());
  runtime.order = {alpha, gamma};
  EXPECT_FALSE(view->IsMultiSelected(gamma));
  runtime.order.clear();
  view->PruneMultiSelectionToVisibleRows();
  EXPECT_FALSE(view->has_multi_selection());
}

TEST_F(SidebarTreeViewTest, DelayedClosePreservesANewerSelectionAndAnchor) {
  const auto workspace = MakeWorkspace();
  const auto a = base::Uuid::GenerateRandomV4();
  const auto b = base::Uuid::GenerateRandomV4();
  const auto c = base::Uuid::GenerateRandomV4();
  const auto d = base::Uuid::GenerateRandomV4();
  RuntimeSelectionDelegate runtime;
  runtime.order = {a, b, c, d};
  runtime.active = a;
  auto view = std::make_unique<SidebarTreeView>(controller_.get(), &runtime,
                                                u"Tabs", u"Split with");
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ui::MouseEvent command(ui::EventType::kMouseReleased, gfx::Point(),
                         gfx::Point(), base::TimeTicks::Now(),
                         ui::EF_LEFT_MOUSE_BUTTON | ui::EF_COMMAND_DOWN,
                         ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(b, command));
  const uint64_t closing_revision = view->multi_selection_revision();
  runtime.order = {c, d};
  view->PruneMultiSelectionToVisibleRows();
  runtime.active = c;
  ASSERT_TRUE(view->HandleMultiSelectClick(d, command));
  view->ClearMultiSelectionIfUnchanged(closing_revision);
  EXPECT_EQ((std::vector<base::Uuid>{c, d}), view->multi_selection());
  // Removing c with Command makes it the new anchor. The old completion
  // must also preserve that anchor for the following Shift range.
  ASSERT_TRUE(view->HandleMultiSelectClick(c, command));
  view->ClearMultiSelectionIfUnchanged(closing_revision);
  ui::MouseEvent shift(ui::EventType::kMouseReleased, gfx::Point(),
                       gfx::Point(), base::TimeTicks::Now(),
                       ui::EF_LEFT_MOUSE_BUTTON | ui::EF_SHIFT_DOWN,
                       ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(d, shift));
  EXPECT_EQ((std::vector<base::Uuid>{c, d}), view->multi_selection());
  const uint64_t current_revision = view->multi_selection_revision();
  runtime.order = {c};
  view->PruneMultiSelectionToVisibleRows();
  view->ClearMultiSelectionIfUnchanged(current_revision);
  EXPECT_FALSE(view->has_multi_selection());
}

TEST_F(SidebarTreeViewTest, AXSelectionDescribesTheRangeWithoutChangingActivePage) {
  const auto workspace = MakeWorkspace();
  const auto a = MakeNode(workspace, std::nullopt,
                         tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const auto b = MakeNode(workspace, std::nullopt,
                         tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  const auto c = MakeNode(workspace, std::nullopt,
                         tab_tree::TreeNodeType::kSavedPage, u"C", "c");
  auto view = NewTreeView();
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(std::nullopt, {a, b, c}));
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));
  const auto ax_selected = [&](const base::Uuid& id) {
    ui::AXNodeData data;
    view->GetMaterializedRowForTesting(id)->GetViewAccessibility()
        .GetAccessibleNodeData(&data);
    return data.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected);
  };
  Click(*view, c.id, ui::EF_COMMAND_DOWN);
  Click(*view, b.id, ui::EF_SHIFT_DOWN);
  EXPECT_FALSE(ax_selected(a.id));
  EXPECT_TRUE(ax_selected(b.id));
  EXPECT_TRUE(ax_selected(c.id));
  EXPECT_EQ(a.id, controller_->view_model().selected_node_id());
  EXPECT_FALSE(delegate_.activated_node);
  view->ClearMultiSelection();
  EXPECT_TRUE(ax_selected(a.id));
  EXPECT_FALSE(ax_selected(b.id));
  EXPECT_FALSE(ax_selected(c.id));
}

TEST_F(SidebarTreeViewTest, DeleteAndBackspaceRemoveAllMultiSelectedPages) {
  const auto workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  const auto a = MakeNode(workspace, std::nullopt,
                          tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const auto b = MakeNode(workspace, std::nullopt,
                          tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  const auto c = MakeNode(workspace, std::nullopt,
                          tab_tree::TreeNodeType::kSavedPage, u"C", "c");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(a));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(b));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(c));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  auto view = NewTreeView();
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));

  // Select a + c via ⌘-click and delete with Delete key.
  Click(*view, c.id, ui::EF_COMMAND_DOWN);
  ASSERT_EQ((std::vector<base::Uuid>{a.id, c.id}), view->multi_selection());
  EXPECT_TRUE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DELETE, ui::EF_NONE)));
  EXPECT_FALSE(view->has_multi_selection());
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(a.id));
  EXPECT_NE(nullptr, controller_->view_model().GetNode(b.id));
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(c.id));

  // Atomic undo restores both deleted pages in one step.
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->UndoLastMutation());
  EXPECT_NE(nullptr, controller_->view_model().GetNode(a.id));
  EXPECT_NE(nullptr, controller_->view_model().GetNode(c.id));

  // Backspace deletes a Shift-selected range cleanly as well.
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));
  Click(*view, b.id, ui::EF_SHIFT_DOWN);
  ASSERT_EQ((std::vector<base::Uuid>{a.id, b.id}), view->multi_selection());
  EXPECT_TRUE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_FALSE(view->has_multi_selection());
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(a.id));
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(b.id));
  EXPECT_NE(nullptr, controller_->view_model().GetNode(c.id));
}

TEST_F(SidebarTreeViewTest, DeleteMultiSelectionDeduplicatesFolderAndChild) {
  const auto workspace = MakeWorkspace();
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  const auto folder = MakeNode(workspace, std::nullopt,
                               tab_tree::TreeNodeType::kFolder, u"Folder", "a");
  const auto child = MakeNode(workspace, folder.id,
                              tab_tree::TreeNodeType::kSavedPage, u"Child", "a");
  const auto sibling = MakeNode(
      workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage, u"Sib", "b");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(child));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(sibling));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ExpandNode(folder.id));

  // Pure helper reduces overlapping parent+child+duplicate to disjoint roots.
  EXPECT_EQ((std::vector<base::Uuid>{folder.id, sibling.id}),
            FilterTopmostSelectedNodes(controller_->view_model(),
                                       {folder.id, child.id, sibling.id,
                                        folder.id}));

  auto view = NewTreeView();
  ASSERT_TRUE(controller_->SelectNode(folder.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));
  Click(*view, sibling.id, ui::EF_SHIFT_DOWN);
  ASSERT_EQ((std::vector<base::Uuid>{folder.id, child.id, sibling.id}),
            view->multi_selection());

  EXPECT_TRUE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DELETE, ui::EF_NONE)));
  EXPECT_FALSE(view->has_multi_selection());
  EXPECT_FALSE(delegate_.last_error.has_value());
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(folder.id));
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(child.id));
  EXPECT_EQ(nullptr, controller_->view_model().GetNode(sibling.id));
}

TEST_F(SidebarTreeViewTest,
       DeleteMultiSelectionDelegatesToHostAndSkipsDuringInlineRename) {
  const auto workspace = MakeWorkspace();
  const auto saved = MakeNode(workspace, std::nullopt,
                              tab_tree::TreeNodeType::kSavedPage, u"Saved", "a");
  const auto open_tab = base::Uuid::GenerateRandomV4();
  RuntimeSelectionDelegate runtime;
  runtime.order = {saved.id, open_tab};
  runtime.active = open_tab;
  runtime.handle_multi_delete = true;
  auto view = std::make_unique<SidebarTreeView>(
      controller_.get(), &runtime, u"Tabs", u"Split with");
  view->SetBounds(0, 0, 240, 320);
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(std::nullopt, {saved}));
  ASSERT_TRUE(controller_->SelectNode(saved.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));

  ui::MouseEvent command(ui::EventType::kMouseReleased, gfx::Point(),
                         gfx::Point(), base::TimeTicks::Now(),
                         ui::EF_LEFT_MOUSE_BUTTON | ui::EF_COMMAND_DOWN,
                         ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(saved.id, command));
  ASSERT_EQ((std::vector<base::Uuid>{saved.id, open_tab}),
            view->multi_selection());
  const uint64_t expected_revision = view->multi_selection_revision();

  // While renaming, Delete/Backspace must not delete the multi-selection.
  view->BeginRenameSelectedNode();
  EXPECT_FALSE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_TRUE(runtime.deleted_ids.empty());
  view->CancelRename();

  // Outside rename, Backspace delegates all selected runtime+saved IDs to host.
  EXPECT_TRUE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_BACK, ui::EF_NONE)));
  EXPECT_EQ((std::vector<base::Uuid>{saved.id, open_tab}), runtime.deleted_ids);
  EXPECT_EQ(expected_revision, runtime.deleted_revision);
}

TEST_F(SidebarTreeViewTest,
       RightClickOnMultiSelectedRowPreservesMultiSelectionForContextMenu) {
  const auto workspace = MakeWorkspace();
  const auto a = MakeNode(workspace, std::nullopt,
                          tab_tree::TreeNodeType::kSavedPage, u"A", "a");
  const auto b = MakeNode(workspace, std::nullopt,
                          tab_tree::TreeNodeType::kSavedPage, u"B", "b");
  RuntimeSelectionDelegate runtime;
  auto view = std::make_unique<SidebarTreeView>(
      controller_.get(), &runtime, u"Tabs", u"Split with");
  view->SetBounds(0, 0, 240, 320);
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(std::nullopt, {a, b}));
  ASSERT_TRUE(controller_->SelectNode(a.id));
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));

  Click(*view, b.id, ui::EF_COMMAND_DOWN);
  ASSERT_EQ((std::vector<base::Uuid>{a.id, b.id}), view->multi_selection());

  SidebarTreeRowView* row_b = view->GetMaterializedRowForTesting(b.id);
  ASSERT_NE(nullptr, row_b);
  // Without an owning Widget, ConvertPointFromScreen(view) is a no-op, so pass
  // row_b's center in view coordinates rather than GetBoundsInScreen() (origin 0).
  gfx::Point point_in_view = row_b->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(row_b, view.get(), &point_in_view);
  view->ShowContextMenuForView(row_b, point_in_view,
                               ui::mojom::MenuSourceType::kMouse);

  EXPECT_EQ((std::vector<base::Uuid>{a.id, b.id}), view->multi_selection());
  EXPECT_EQ(a.id, controller_->view_model().selected_node_id());
  EXPECT_EQ(b.id, runtime.context_menu_node);
}

TEST_F(SidebarTreeViewTest,
       MixedRemoteAndLocalTemporaryMultiSelectRangeAndDelete) {
  const auto workspace = MakeWorkspace();
  const auto saved = MakeNode(workspace, std::nullopt,
                              tab_tree::TreeNodeType::kSavedPage, u"Saved",
                              "saved");
  tab_tree::TreeNode remote_a =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Remote A", "remote-a");
  remote_a.is_temporary = true;
  tab_tree::TreeNode remote_b =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Remote B", "remote-b");
  remote_b.is_temporary = true;
  const base::Uuid local_open = base::Uuid::GenerateRandomV4();

  RuntimeSelectionDelegate runtime;
  // Remote temporary rows are suppressed from the saved tree and interleaved
  // with local open temporary tabs in the unified temporary section order.
  runtime.order = {saved.id, remote_a.id, remote_b.id, local_open};
  runtime.active = remote_a.id;
  runtime.handle_multi_delete = true;

  auto view = std::make_unique<SidebarTreeView>(
      controller_.get(), &runtime, u"Tabs", u"Split with");
  view->SetBounds(0, 0, 240, 320);
  ASSERT_TRUE(controller_->view_model().ResetWorkspace(workspace.id));
  ASSERT_TRUE(controller_->view_model().ReplaceChildren(
      std::nullopt, {saved, remote_a, remote_b}));
  view->SetRuntimeCompositeSuppressedNodes({remote_a.id, remote_b.id});
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 144));

  // Shift+Click from remote_a to local_open selects remote_a, remote_b, local.
  ui::MouseEvent shift_click(ui::EventType::kMouseReleased, gfx::Point(),
                             gfx::Point(), base::TimeTicks::Now(),
                             ui::EF_LEFT_MOUSE_BUTTON | ui::EF_SHIFT_DOWN,
                             ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(local_open, shift_click));
  EXPECT_EQ((std::vector<base::Uuid>{remote_a.id, remote_b.id, local_open}),
            view->multi_selection());

  // Cmd+Click toggles remote_b out while preserving remote_a and local_open.
  ui::MouseEvent cmd_click(ui::EventType::kMouseReleased, gfx::Point(),
                           gfx::Point(), base::TimeTicks::Now(),
                           ui::EF_LEFT_MOUSE_BUTTON | ui::EF_COMMAND_DOWN,
                           ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(view->HandleMultiSelectClick(remote_b.id, cmd_click));
  EXPECT_EQ((std::vector<base::Uuid>{remote_a.id, local_open}),
            view->multi_selection());

  // Delete routes the mixed remote+local temporary selection to the host.
  EXPECT_TRUE(view->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_DELETE, ui::EF_NONE)));
  EXPECT_EQ((std::vector<base::Uuid>{remote_a.id, local_open}),
            runtime.deleted_ids);
}

}  // namespace
}  // namespace ahoi::sidebar
