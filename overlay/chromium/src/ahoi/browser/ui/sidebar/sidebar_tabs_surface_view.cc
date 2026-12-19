// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"

#include <algorithm>

#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

class SidebarTabsSurfaceView final : public views::View {
 public:
  SidebarTabsSurfaceView() = default;
  SidebarTabsSurfaceView(const SidebarTabsSurfaceView&) = delete;
  SidebarTabsSurfaceView& operator=(const SidebarTabsSurfaceView&) = delete;
  ~SidebarTabsSurfaceView() override = default;

  void Layout(PassKey) override {
    // ScrollView::Layout() speculatively narrows its viewport by a classic
    // vertical scrollbar width before checking whether scrolling is required,
    // then immediately lays out again once the final viewport width is known
    // (guaranteed because horizontal scrolling is disabled). Skipping that
    // speculative pass keeps folder/tree row animations from bouncing widths
    // on every height tick without reserving a permanent empty right gutter.
    if (IsSpeculativeScrollbarPass()) {
      return;
    }
    LayoutSuperclass<views::View>(this);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size preferred = views::View::CalculatePreferredSize(available_size);
    if (available_size.width().is_bounded()) {
      int width = available_size.width().value();
      // With layered scrolling + SetUseContentsPreferredSize(true), ScrollView
      // queries preferred size with its full contents bounds even after placing
      // a visible classic vertical scrollbar. Subtract the scrollbar width only
      // when that scrollbar is actually visible; when hidden or in overlay mode
      // tabs keep the full width so left and right sidebar margins stay equal.
      if (const views::ScrollView* scroll = OwningScrollView();
          scroll && scroll->vertical_scroll_bar() &&
          scroll->vertical_scroll_bar()->GetVisible()) {
        const int scrollbar_width = scroll->GetScrollBarLayoutWidth();
        if (scrollbar_width > 0 &&
            width == scroll->GetContentsBounds().width()) {
          width = std::max(0, width - scrollbar_width);
        }
      }
      preferred.set_width(width);
    }
    return preferred;
  }

 private:
  const views::ScrollView* OwningScrollView() const {
    const auto* scroll =
        parent() && parent()->parent()
            ? views::AsViewClass<views::ScrollView>(parent()->parent())
            : nullptr;
    return scroll && scroll->contents() == this ? scroll : nullptr;
  }

  bool IsSpeculativeScrollbarPass() const {
    const views::ScrollView* scroll = OwningScrollView();
    if (!scroll || !scroll->GetUseContentsPreferredSize() ||
        scroll->GetHorizontalScrollBarMode() !=
            views::ScrollView::ScrollBarMode::kDisabled) {
      return false;
    }
    const int scrollbar_width = scroll->GetScrollBarLayoutWidth();
    const views::ScrollBar* vertical_bar = scroll->vertical_scroll_bar();
    if (scrollbar_width <= 0 || !vertical_bar || vertical_bar->GetVisible()) {
      return false;
    }
    const int scroll_width = scroll->GetContentsBounds().width();
    return parent()->width() < scroll_width &&
           parent()->width() == std::max(0, scroll_width - scrollbar_width);
  }
};

}  // namespace

std::unique_ptr<views::View> CreateSidebarTabsSurfaceView() {
  return std::make_unique<SidebarTabsSurfaceView>();
}

}  // namespace ahoi::sidebar
