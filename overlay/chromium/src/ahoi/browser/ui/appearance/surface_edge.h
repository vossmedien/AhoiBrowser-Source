// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SURFACE_EDGE_H_
#define AHOI_BROWSER_UI_APPEARANCE_SURFACE_EDGE_H_

#include "third_party/skia/include/core/SkColor.h"

namespace gfx {
class RoundedCornersF;
}

namespace views {
class View;
}

namespace ahoi::appearance {

// The fine edge that frames a raised surface (the content card next to the
// sidebar, the floating navigation row) in place of a heavy shadow (#112):
// one ring in the edge colour hugging the surface from outside, as macOS 26
// frames its cards. Floating row and sidebar cast no shadow (user decision
// 22 Nov); the content card keeps its elevation-1 ViewDecoration.
// ui::Decoration draws the edge in a layer below the view's own, so it never
// covers the page or the controls and follows the view's layer bounds and
// corners.
//
// The view owns its edge; attaching again replaces it. The colours follow the
// view's theme (light or dark surface). Fullscreen keeps the window's
// surfaces (#113) and with them the edge.
void AttachSurfaceEdge(views::View* view, const gfx::RoundedCornersF& corners);

// Fades `view`'s edge (attaching it on first use) with a surface that is not
// always raised: the floating sidebar card shows it while it is revealed,
// the docked sidebar not at all (opacity 0).
void SetSurfaceEdgeOpacity(views::View* view,
                           const gfx::RoundedCornersF& corners,
                           float opacity);

// The edge ring's colour on a light or dark surface.
SkColor ResolveSurfaceEdgeColor(bool dark);

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SURFACE_EDGE_H_
