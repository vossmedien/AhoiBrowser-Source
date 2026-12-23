// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"

#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace ahoi::sidebar {

// Hover repaints only this row. Hover side effects in the host (recent-links
// favicons, preview thumbnails) re-synchronize every visible row; Bind()
// leaves unchanged rows and their titles unpainted (#138).
void SidebarTreeRowView::OnMouseEntered(const ui::MouseEvent& /*event*/) {
  hovered_ = true;
  UpdateSplitTitleBounds();
  owner_->OnRowHoverChanged(this, true);
  SchedulePaint();
}

void SidebarTreeRowView::OnMouseExited(const ui::MouseEvent& /*event*/) {
  hovered_ = false;
  UpdateSplitTitleBounds();
  owner_->OnRowHoverChanged(this, false);
  SchedulePaint();
}

void SidebarTreeRowView::UpdateSplitTitleBounds() {
  if (is_split_segment()) {
    UpdateTitleBounds();
  }
}

void SidebarTreeRowView::SetSelected(bool selected) {
  if (selected_ == selected) {
    return;
  }
  selected_ = selected;
  title_label_->SetEnabledColor(visual_style::kText);
  GetViewAccessibility().SetIsSelected(
      owner_->has_multi_selection() ? multi_selected_ : selected_);
  SchedulePaint();
}

// Runs for every visible row on each synchronization; an unchanged state must
// not repaint the row or its title.
void SidebarTreeRowView::SetMultiSelected(bool multi_selected) {
  const bool changed = multi_selected_ != multi_selected;
  multi_selected_ = multi_selected;
  GetViewAccessibility().SetIsSelected(
      owner_->has_multi_selection() ? multi_selected_ : selected_);
  if (changed) {
    UpdateSplitTitleBounds();
    SchedulePaint();
  }
}

void SidebarTreeRowView::OnDidSchedulePaint(const gfx::Rect& rect) {
  views::View::OnDidSchedulePaint(rect);
  ++paint_requests_;
}

}  // namespace ahoi::sidebar
