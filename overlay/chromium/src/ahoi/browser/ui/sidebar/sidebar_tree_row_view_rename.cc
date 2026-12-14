// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"

#include "ahoi/browser/ui/visual_style.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/border.h"
#include "ui/views/controls/textfield/textfield.h"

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

}  // namespace ahoi::sidebar
