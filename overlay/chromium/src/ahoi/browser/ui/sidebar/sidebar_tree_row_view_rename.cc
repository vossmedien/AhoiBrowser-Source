// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"

#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/border.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

void SidebarTreeRowView::ConfigureRenameEditor() {
  // Renaming stays part of the selected tree row. The default Textfield
  // border is a separate rounded focus control, which showed up as the pink
  // pill reported in #136. Keep the editor flush with the row and use the
  // sidebar's semantic accent for the selected text instead.
  editor_->SetUseDefaultBorder(false);
  editor_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
  editor_->SetBackgroundEnabled(false);
  editor_->SetTextColorId(visual_style::kText);
  editor_->SetSelectionTextColorId(ui::kColorSysOnPrimary);
  editor_->SetSelectionBackgroundColorId(visual_style::kAccent);
}

void SidebarTreeRowView::StartEditing() {
  if (!is_bound() || is_editing_) {
    return;
  }
  is_editing_ = true;
  editor_->SetText(title_);
  editor_->SetVisible(true);
  title_label_->SetVisible(false);
  editor_->SelectAll(/*reversed=*/false);
  editor_observation_.Observe(editor_);
  editor_->RequestFocus();
}

void SidebarTreeRowView::StopEditing(bool restore_model_title) {
  if (!is_editing_) {
    return;
  }
  editor_observation_.Reset();
  is_editing_ = false;
  if (restore_model_title) {
    editor_->SetText(title_);
  }
  title_label_->SetText(title_);
  editor_->SetVisible(false);
  title_label_->SetVisible(!dragging_);
}

void SidebarTreeRowView::OnViewBlurred(views::View* /*observed_view*/) {
  // macOS stores focus on window deactivation and restores it on return.
  if (GetWidget() && !GetWidget()->IsActive()) {
    return;
  }
  // A click in WebContents or in the temporary list bypasses OnRowPressed.
  // Leave focus at its new destination and never commit an unfinished title.
  owner_->DismissRename();
}

}  // namespace ahoi::sidebar
