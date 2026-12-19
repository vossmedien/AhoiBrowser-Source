// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <ranges>

#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/test/run_until.h"
#include "ui/color/color_id.h"
#include "ui/events/event.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

namespace {

views::Textfield* RenameEditor(SidebarTreeRowView* row) {
  const auto editor = std::ranges::find_if(
      row->children(), [](views::View* child) {
        return views::IsViewClass<views::Textfield>(child);
      });
  return editor == row->children().end()
             ? nullptr
             : views::AsViewClass<views::Textfield>(*editor);
}

TEST_F(SidebarTreeViewTest, RenameEditorStaysFlushWithTheSelectedRow) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode folder =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kFolder,
               u"API", "a");
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            store_.CreateWorkspace(workspace));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk, store_.CreateNode(folder));
  ASSERT_EQ(tab_tree::TabTreeStore::Result::kOk,
            controller_->ActivateWorkspace(workspace.id));
  ASSERT_TRUE(controller_->SelectNode(folder.id));

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  view->BeginRenameSelectedNode();
  SidebarTreeRowView* const row = view->GetMaterializedRowForTesting(folder.id);
  ASSERT_NE(nullptr, row);
  const auto* const textfield = RenameEditor(row);
  ASSERT_NE(nullptr, textfield);
  EXPECT_TRUE(textfield->GetVisible());
  EXPECT_FALSE(textfield->GetUseDefaultBorder());
  EXPECT_FALSE(textfield->GetBackgroundEnabled());
  ASSERT_TRUE(textfield->selection_background_color_id().has_value());
  EXPECT_EQ(visual_style::kAccent,
            *textfield->selection_background_color_id());
  ASSERT_TRUE(textfield->selection_text_color_id().has_value());
  EXPECT_EQ(ui::kColorSysOnPrimary, *textfield->selection_text_color_id());
}

TEST_F(SidebarTreeViewTest, RenameEditorClosesWhenTheTreeResets) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode page =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Page", "a");
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {page}));
  ASSERT_TRUE(controller_->SelectNode(page.id));

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  SidebarTreeRowView* const row = view->GetMaterializedRowForTesting(page.id);
  ASSERT_NE(nullptr, row);
  view->BeginRenameSelectedNode();
  ASSERT_TRUE(row->is_editing());
  ASSERT_TRUE(RenameEditor(row)->GetVisible());

  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  EXPECT_FALSE(row->is_editing());
  EXPECT_FALSE(RenameEditor(row)->GetVisible());
  EXPECT_FALSE(view->editing_node_id_for_testing().has_value());
}

TEST_F(SidebarTreeViewTest, RenameEditorClosesWhenSelectionChanges) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode first =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"First", "a");
  const tab_tree::TreeNode second =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Second", "b");
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {first, second}));
  ASSERT_TRUE(controller_->SelectNode(first.id));

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 96));
  SidebarTreeRowView* const first_row =
      view->GetMaterializedRowForTesting(first.id);
  ASSERT_NE(nullptr, first_row);
  view->BeginRenameSelectedNode();
  ASSERT_TRUE(first_row->is_editing());

  ASSERT_TRUE(controller_->SelectNode(second.id));
  EXPECT_FALSE(first_row->is_editing());
  EXPECT_FALSE(RenameEditor(first_row)->GetVisible());
  EXPECT_FALSE(view->editing_node_id_for_testing().has_value());
}

TEST_F(SidebarTreeViewTest, RenameEditorClosesWhenAnotherViewTakesFocus) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode page =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Page", "a");
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {page}));
  ASSERT_TRUE(controller_->SelectNode(page.id));

  auto root = std::make_unique<views::View>();
  auto view = NewTreeView();
  SidebarTreeView* const tree = root->AddChildView(std::move(view));
  auto other = std::make_unique<views::Textfield>();
  other->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  views::Textfield* const other_field = root->AddChildView(std::move(other));
  auto widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetBounds(gfx::Rect(0, 0, 240, 120));
  widget->SetContentsView(std::move(root));
  widget->Show();

  tree->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  SidebarTreeRowView* const row = tree->GetMaterializedRowForTesting(page.id);
  ASSERT_NE(nullptr, row);
  tree->BeginRenameSelectedNode();
  ASSERT_TRUE(row->is_editing());
  ASSERT_TRUE(RenameEditor(row)->HasFocus());

  RenameEditor(row)->SetText(u"Draft");
  auto second = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  second->SetBounds(gfx::Rect(0, 0, 240, 120));
  second->Show();
  second->Activate();
  ASSERT_TRUE(base::test::RunUntil([&] { return second->IsActive(); }));
  ASSERT_FALSE(widget->IsActive());
  EXPECT_TRUE(row->is_editing());
  widget->Activate();
  ASSERT_TRUE(base::test::RunUntil([&] { return widget->IsActive(); }));
  EXPECT_EQ(u"Draft", RenameEditor(row)->GetText());

  other_field->RequestFocus();
  EXPECT_TRUE(other_field->HasFocus());
  EXPECT_FALSE(row->is_editing());
  EXPECT_FALSE(RenameEditor(row)->GetVisible());
  EXPECT_FALSE(tree->editing_node_id_for_testing().has_value());
}

TEST_F(SidebarTreeViewTest, TabClicksSelectBeforeTheyCanRename) {
  const tab_tree::Workspace workspace = MakeWorkspace();
  const tab_tree::TreeNode page =
      MakeNode(workspace, std::nullopt, tab_tree::TreeNodeType::kSavedPage,
               u"Page", "a");
  auto& model = controller_->view_model();
  ASSERT_TRUE(model.ResetWorkspace(workspace.id));
  ASSERT_TRUE(model.ReplaceChildren(std::nullopt, {page}));

  auto view = NewTreeView();
  view->SynchronizeRowsForTesting(gfx::Rect(0, 0, 240, 64));
  SidebarTreeRowView* const row = view->GetMaterializedRowForTesting(page.id);
  ASSERT_NE(nullptr, row);
  const gfx::Point title_point(80, SidebarTreeRowView::kRowHeight / 2);
  const base::TimeTicks now = base::TimeTicks::Now();
  const ui::MouseEvent hover(ui::EventType::kMouseEntered, title_point,
                             title_point, now, 0, 0);
  row->OnMouseEntered(hover);
  EXPECT_FALSE(row->is_editing());
  const ui::MouseEvent single_press(
      ui::EventType::kMousePressed, title_point, title_point, now,
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);
  const ui::MouseEvent single_release(
      ui::EventType::kMouseReleased, title_point, title_point, now,
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);

  ASSERT_TRUE(row->OnMousePressed(single_press));
  row->OnMouseReleased(single_release);
  EXPECT_EQ(page.id, model.selected_node_id());
  EXPECT_EQ(page.id, delegate_.activated_node);
  EXPECT_FALSE(row->is_editing());

  // Clicking the already active tab once must still only activate it.
  ASSERT_TRUE(row->OnMousePressed(single_press));
  row->OnMouseReleased(single_release);
  EXPECT_FALSE(row->is_editing());

  const ui::MouseEvent double_press(
      ui::EventType::kMousePressed, title_point, title_point, now,
      ui::EF_LEFT_MOUSE_BUTTON | ui::EF_IS_DOUBLE_CLICK,
      ui::EF_LEFT_MOUSE_BUTTON);
  EXPECT_TRUE(row->OnMousePressed(double_press));
  EXPECT_TRUE(row->is_editing());
  EXPECT_TRUE(RenameEditor(row)->GetVisible());
}

}  // namespace

}  // namespace ahoi::sidebar
