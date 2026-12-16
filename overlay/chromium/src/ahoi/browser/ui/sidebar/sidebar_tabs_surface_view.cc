// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"

#include <algorithm>

#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view_utils.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

namespace {

class SidebarTabsSurfaceView final : public views::View {
 public:
  SidebarTabsSurfaceView() = default;
  SidebarTabsSurfaceView(const SidebarTabsSurfaceView&) = delete;
  SidebarTabsSurfaceView& operator=(const SidebarTabsSurfaceView&) = delete;
  ~SidebarTabsSurfaceView() override = default;

  gfx::Insets GetInsets() const override {
    gfx::Insets insets = views::View::GetInsets();
    // ScrollView tries the narrower viewport first on each height tick.
    // Keep a stable trailing gutter for classic scrollbars, counting only
    // space the viewport has not already reserved. Overlay bars cost zero.
    const auto* scroll = parent() && parent()->parent()
                             ? views::AsViewClass<views::ScrollView>(parent()->parent())
                             : nullptr;
    if (scroll && scroll->contents() == this) {
      const int gutter = scroll->GetScrollBarLayoutWidth();
      const int used = scroll->GetContentsBounds().width() - width();
      insets.set_right(insets.right() + std::clamp(gutter - used, 0, gutter));
    }
    return insets;
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size preferred = views::View::CalculatePreferredSize(available_size);
    if (available_size.width().is_bounded()) {
      preferred.set_width(available_size.width().value());
    }
    return preferred;
  }
};

}  // namespace

std::unique_ptr<views::View> CreateSidebarTabsSurfaceView() {
  return std::make_unique<SidebarTabsSurfaceView>();
}

}  // namespace ahoi::sidebar
