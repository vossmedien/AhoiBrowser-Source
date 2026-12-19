// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"

#include <memory>

#include "ahoi/browser/ui/visual_style.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/border.h"
#include "ui/views/controls/scroll_view.h"
#import "ui/views/controls/scrollbar/cocoa_scroll_bar.h"
#include "ui/views/view_class_properties.h"

namespace ahoi::sidebar {
namespace {

// Keep Cocoa's native thumb, drag tracking, system visibility preference and
// fade. Even an always-visible thumb fits in the tab list's existing margin.
class SidebarTabScrollBar final : public views::CocoaScrollBar {
  METADATA_HEADER(SidebarTabScrollBar, views::CocoaScrollBar)

 public:
  SidebarTabScrollBar() : CocoaScrollBar(Orientation::kVertical) {
    layer()->SetFillsBoundsOpaquely(false);
  }

  void OnBoundsChanged(const gfx::Rect& previous) override {
    CocoaScrollBar::OnBoundsChanged(previous);
    if (!width() || previous.width() == width()) {
      return;
    }
    // The outermost 10 DIP belong to the frame's resize handle. Transform
    // the whole bar (including hit testing) into the strip before it. Cocoa
    // still animates its native width and owns vertical scrolling.
    constexpr int grip = visual_style::kSidebarResizeAreaWidth;
    constexpr int available = visual_style::kSidebarHorizontalInset +
                              visual_style::kSidebarTabRowHorizontalInset - grip;
    static_assert(available > 0);
    gfx::Transform transform;
    transform.Translate(width() - grip - available, 0);
    transform.Scale(static_cast<float>(available) / width(), 1.f);
    SetTransform(transform);
  }

  bool OverlapsContent() const override { return true; }
  void OnPaint(gfx::Canvas*) override {}  // No opaque scroller track.
};

BEGIN_METADATA(SidebarTabScrollBar)
END_METADATA

}  // namespace

void ConfigureSidebarTabScroll(views::ScrollView& scroll,
                               views::View& viewport,
                               views::View* discovery) {
  constexpr int inset = visual_style::kSidebarHorizontalInset;
  const auto padding = gfx::Insets::VH(0, inset);
  // Extend only the scrolling area into the host BoxLayout's side insets.
  // Put the padding back inside the viewport so the scroller never
  // covers the close button, search field or media controls.
  auto& outer = discovery ? *discovery : viewport;
  outer.SetProperty(views::kMarginsKey, gfx::Insets::VH(0, -inset));
  if (discovery) {
    for (views::View* child : discovery->children()) {
      if (child != &viewport) {
        child->SetProperty(views::kMarginsKey, padding);
      }
    }
  }
  viewport.SetBorder(views::CreateEmptyBorder(padding));
  scroll.contents()->SetBorder(views::CreateEmptyBorder(padding));
  scroll.SetVerticalScrollBar(std::make_unique<SidebarTabScrollBar>());
}

}  // namespace ahoi::sidebar
