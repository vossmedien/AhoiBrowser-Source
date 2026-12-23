// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPLIT_PAINT_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPLIT_PAINT_H_

#include <vector>

#include "ui/color/color_id.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"

namespace gfx {
class Canvas;
}
namespace views {
class View;
}

namespace ahoi::sidebar {

// Saved and runtime splits share this look: one surface for the whole group, a
// soft raised cell for the pane in use and short hairlines between resting
// panes. No outline, so a split never reads as two boxed buttons.

struct SidebarSplitPane {
  gfx::Rect bounds;
  bool active = false;
};

// The rounded surface of a group: `bounds` without the row's outer margins.
gfx::RectF GetSidebarSplitSurfaceBounds(const views::View& view,
                                        const gfx::Rect& bounds);

// The raised cell of one pane inside `surface`, in the same coordinates.
gfx::RectF GetSidebarSplitPaneBounds(const gfx::RectF& surface,
                                     const gfx::Rect& pane);

// Paints the group surface below its panes. The split on screen uses the same
// surface as an ordinary active tab, a resting one a faint tint.
void PaintSidebarSplitSurface(gfx::Canvas* canvas,
                              const views::View& view,
                              const gfx::RectF& surface,
                              const std::vector<SidebarSplitPane>& panes);

// Tints one pane, for example below the pointer or as a drop target.
void PaintSidebarSplitPane(gfx::Canvas* canvas,
                           const views::View& view,
                           const gfx::RectF& pane,
                           ui::ColorId color);

// The focus ring of one pane, inside its cell.
void PaintSidebarSplitPaneFocus(gfx::Canvas* canvas,
                                const views::View& view,
                                const gfx::RectF& pane);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SPLIT_PAINT_H_
