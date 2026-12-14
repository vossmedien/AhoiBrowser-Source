// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_REVEAL_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_REVEAL_VIEW_H_

#include <memory>
#include <optional>

#include "base/functional/callback.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect_f.h"

namespace views {
class View;
}

namespace ahoi::sidebar {

// Creates the client-area hot zone used while the persisted sidebar mode is
// hidden. BrowserView owns its geometry so revealing the overlay never
// reserves renderer viewport width. The zone draws the edge hint
// ("Lichtkante", sidebar_edge_hint_style.h) at the window edge.
std::unique_ptr<views::View> CreateSidebarEdgeRevealView(
    base::RepeatingClosure reveal_callback);

// BrowserView reports whether the sidebar card is revealed over the zone;
// the hint fades out while it is.
void SetSidebarEdgeHintCardShown(views::View* edge_view, bool shown);

// The window's sidebar reports the active Space's accent (none: the system
// accent) and the reduced-motion preference to the hint among the children
// of `view` or of its nearest ancestor that has one, so the sidebar can pass
// itself before the Browser knows its window. Without a hint this does
// nothing.
void SetSidebarEdgeHintAppearance(views::View* view,
                                  std::optional<SkColor> accent,
                                  bool reduced_motion);

// The pointer moved to `screen_point`; the window's event monitor calls this.
void UpdateSidebarEdgeHintPointer(views::View* edge_view,
                                  const gfx::Point& screen_point);

struct SidebarEdgeHintStateForTesting {
  bool approaching = false;
  bool card_shown = false;
  bool monitoring_pointer = false;
  float opacity = 0.0f;
  SkColor color = SK_ColorTRANSPARENT;
  gfx::RectF line;
};

// Returns the settled state; animations are finished first.
SidebarEdgeHintStateForTesting GetSidebarEdgeHintStateForTesting(
    views::View* edge_view);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_REVEAL_VIEW_H_
