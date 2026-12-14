// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <ranges>

#include "ahoi/browser/ui/sidebar/sidebar_tree_view_test_support.h"
#include "ahoi/browser/ui/visual_style.h"
#include "ui/color/color_id.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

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
  const auto editor = std::ranges::find_if(
      row->children(), [](views::View* child) {
        return views::IsViewClass<views::Textfield>(child);
      });
  ASSERT_NE(row->children().end(), editor);
  const auto* const textfield = views::AsViewClass<views::Textfield>(*editor);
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

}  // namespace

}  // namespace ahoi::sidebar
