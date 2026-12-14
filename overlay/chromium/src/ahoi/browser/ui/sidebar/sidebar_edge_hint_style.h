// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_HINT_STYLE_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_HINT_STYLE_H_

#include "base/time/time.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"

namespace ahoi::sidebar {

// The "Lichtkante" (#106): a line of light in the Space colour at the window
// edge where a hidden sidebar waits. It is drawn inside the existing reveal hot
// zone and never takes layout space.
//
// The user could not see the hint the design board proposed (2 pt, 55 %).
// Over every Space colour on white and black pages, 55 % falls to 1.8:1 and
// 70 % to 2.4:1, below the 3:1 that WCAG 1.4.11 asks of a visible control. The
// line is therefore 3 pt wide, rests at 85 % and takes a tone of the Space
// colour that keeps 4:1 against both white and black when opaque; together
// that keeps at least 3:1 on any page (docs/design/2026-11-19-seitenleiste-
// eingeklappt/README.md, "Kontrast der Lichtkante").
inline constexpr int kEdgeHintLineWidth = 3;
// In fullscreen the line keeps clear of the display's edge.
inline constexpr int kEdgeHintFullscreenInset = 2;
// From this distance to the window edge the line brightens and stretches.
inline constexpr int kEdgeHintApproachDistance = 24;
inline constexpr float kEdgeHintRestHeightFraction = 0.42f;
inline constexpr float kEdgeHintApproachHeightFraction = 1.0f;
inline constexpr float kEdgeHintRestOpacity = 0.85f;
inline constexpr float kEdgeHintApproachOpacity = 1.0f;
// The soft shine beside the line, relative to the line's opacity.
inline constexpr float kEdgeHintGlowOpacity = 0.35f;
inline constexpr float kEdgeHintMinimumOpaqueContrast = 4.0f;
inline constexpr base::TimeDelta kEdgeHintGlowDuration =
    base::Milliseconds(160);
inline constexpr base::TimeDelta kEdgeHintFadeDuration =
    base::Milliseconds(160);

// The line's colour: `accent` moved in lightness only as far as needed to keep
// `kEdgeHintMinimumOpaqueContrast` against white and against black.
SkColor EdgeHintColor(SkColor accent);

struct EdgeHintLine {
  gfx::RectF line;
  gfx::RectF glow;
  float opacity = 0.0f;
};

// The line inside a hot zone of `zone` size. `approach` and `presence` run
// from 0 to 1: the pointer's approach, and the hint's presence (0 while the
// sidebar card is shown). With reduced motion the line never stretches.
EdgeHintLine ComputeEdgeHintLine(const gfx::Size& zone,
                                 bool trailing_edge,
                                 bool fullscreen,
                                 float approach,
                                 float presence,
                                 bool reduced_motion);

// Whether a pointer at `point` (hot zone coordinates) approaches the edge:
// within `kEdgeHintApproachDistance` of it and level with the zone.
bool IsPointerApproachingEdgeHint(const gfx::Point& point,
                                  const gfx::Size& zone,
                                  bool trailing_edge);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_EDGE_HINT_STYLE_H_
