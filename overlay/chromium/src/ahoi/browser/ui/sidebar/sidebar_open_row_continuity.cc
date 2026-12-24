// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_open_row_continuity.h"

#include <algorithm>

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "base/auto_reset.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

// Rows of this device track the pointer themselves; those of another device
// are buttons.
bool HasHoveredRow(views::View& view) {
  if (const auto* row = views::AsViewClass<OpenTabRowView>(&view)) {
    return row->hovered();
  }
  if (const auto* row = views::AsViewClass<views::Button>(&view)) {
    return row->GetState() == views::Button::STATE_HOVERED;
  }
  return std::ranges::any_of(
      view.children(), [](views::View* child) { return HasHoveredRow(*child); });
}

views::View* ActiveRow(views::View& rows) {
  for (views::View* const child : rows.children()) {
    const auto* row = views::AsViewClass<OpenTabRowView>(child);
    if (row && row->active()) {
      return child;
    }
  }
  return nullptr;
}

}  // namespace

SidebarOpenRowContinuity::SidebarOpenRowContinuity(views::View& rows)
    : rows_(rows), hovered_(HasHoveredRow(rows)) {}

SidebarOpenRowContinuity::~SidebarOpenRowContinuity() = default;

void SidebarOpenRowContinuity::Restore(bool& restoring_hover) {
  SidebarSelectionSlide* const slide = OpenTabsSelectionSlide(&*rows_);
  views::Widget* const widget = rows_->GetWidget();
  const bool sliding = slide && slide->is_moving();
  if (!widget || (!hovered_ && !sliding)) {
    return;
  }
  // Both need the final bounds of the new rows before the next frame.
  widget->LayoutRootViewIfNecessary();
  if (sliding) {
    slide->ContinueOn(ActiveRow(*rows_));
  }
  if (hovered_) {
    const base::AutoReset<bool> restoring(&restoring_hover, true);
    widget->SynthesizeMouseMoveEvent();
  }
}

}  // namespace ahoi::sidebar
