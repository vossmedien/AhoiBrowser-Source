// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_split_paint.h"

#include <algorithm>
#include <cmath>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/visual_style.h"
#include "cc/paint/paint_flags.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

constexpr float kPaneInset = 3.0f;
constexpr float kPaneCornerRadius =
    visual_style::kSidebarTabCornerRadius - kPaneInset;
constexpr float kSeparatorLength = 14.0f;

void FillRounded(gfx::Canvas* canvas,
                 const gfx::RectF& bounds,
                 float corner_radius,
                 SkColor color) {
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setStyle(cc::PaintFlags::kFill_Style);
  fill.setColor(color);
  canvas->DrawRoundRect(bounds, corner_radius, fill);
}

// The raised cell already separates the active pane from its neighbours.
bool TouchesActivePane(const SidebarSplitSeparator& separator,
                       const std::vector<SidebarSplitPane>& panes) {
  const gfx::PointF middle((separator.start.x() + separator.end.x()) / 2.0f,
                           (separator.start.y() + separator.end.y()) / 2.0f);
  return std::ranges::any_of(panes, [&](const SidebarSplitPane& pane) {
    gfx::RectF reach(pane.bounds);
    reach.Outset(visual_style::kSidebarSplitPaneGap);
    return pane.active && reach.Contains(middle);
  });
}

void PaintSeparator(gfx::Canvas* canvas,
                    const SidebarSplitSeparator& separator,
                    SkColor color) {
  const bool vertical = separator.start.x() == separator.end.x();
  const float length = vertical ? separator.end.y() - separator.start.y()
                                : separator.end.x() - separator.start.x();
  const float trim = std::max(0.0f, (std::abs(length) - kSeparatorLength) / 2);
  gfx::PointF start = separator.start;
  gfx::PointF end = separator.end;
  start.Offset(vertical ? 0.0f : trim, vertical ? trim : 0.0f);
  end.Offset(vertical ? 0.0f : -trim, vertical ? -trim : 0.0f);
  cc::PaintFlags stroke;
  stroke.setAntiAlias(true);
  stroke.setStyle(cc::PaintFlags::kStroke_Style);
  stroke.setStrokeWidth(1.0f);
  stroke.setColor(color);
  canvas->DrawLine(start, end, stroke);
}

}  // namespace

gfx::RectF GetSidebarSplitSurfaceBounds(const views::View& view,
                                        const gfx::Rect& bounds) {
  gfx::RectF surface(bounds);
  surface.Inset(gfx::InsetsF::VH(
      appearance::GetSidebarDensityMetricsForView(&view).row_vertical_inset,
      visual_style::kSidebarTabRowHorizontalInset));
  return surface;
}

gfx::RectF GetSidebarSplitPaneBounds(const gfx::RectF& surface,
                                     const gfx::Rect& pane) {
  gfx::RectF bounds(pane);
  bounds.Intersect(surface);
  bounds.Inset(kPaneInset);
  return bounds;
}

void PaintSidebarSplitSurface(gfx::Canvas* canvas,
                              const views::View& view,
                              const gfx::RectF& surface,
                              const std::vector<SidebarSplitPane>& panes) {
  const ui::ColorProvider* const colors = view.GetColorProvider();
  if (!colors || surface.IsEmpty()) {
    return;
  }
  if (std::ranges::any_of(panes, &SidebarSplitPane::active)) {
    appearance::PaintSidebarRowSurface(
        canvas, &view, surface, visual_style::kSidebarTabCornerRadius,
        visual_style::kSelectedSurface, /*active_workspace_pill=*/true);
  } else {
    FillRounded(canvas, surface, visual_style::kSidebarTabCornerRadius,
                colors->GetColor(visual_style::kRestingControlSurface));
  }

  std::vector<gfx::Rect> bounds;
  bounds.reserve(panes.size());
  for (const SidebarSplitPane& pane : panes) {
    bounds.push_back(pane.bounds);
    if (pane.active) {
      PaintSidebarSplitPane(canvas, view,
                            GetSidebarSplitPaneBounds(surface, pane.bounds),
                            visual_style::kRestingControlHoverSurface);
    }
  }
  for (const SidebarSplitSeparator& separator :
       GetSidebarSplitSeparators(bounds, surface)) {
    if (!TouchesActivePane(separator, panes)) {
      PaintSeparator(canvas, separator,
                     colors->GetColor(visual_style::kDivider));
    }
  }
}

void PaintSidebarSplitPane(gfx::Canvas* canvas,
                           const views::View& view,
                           const gfx::RectF& pane,
                           ui::ColorId color) {
  if (!pane.IsEmpty()) {
    FillRounded(canvas, pane, kPaneCornerRadius,
                view.GetColorProvider()->GetColor(color));
  }
}

void PaintSidebarSplitPaneFocus(gfx::Canvas* canvas,
                                const views::View& view,
                                const gfx::RectF& pane) {
  if (pane.IsEmpty()) {
    return;
  }
  gfx::RectF outline = pane;
  outline.Inset(0.75f);
  cc::PaintFlags ring;
  ring.setAntiAlias(true);
  ring.setStyle(cc::PaintFlags::kStroke_Style);
  ring.setStrokeWidth(1.5f);
  ring.setColor(view.GetColorProvider()->GetColor(visual_style::kFocusRing));
  canvas->DrawRoundRect(outline, kPaneCornerRadius - 0.75f, ring);
}

}  // namespace ahoi::sidebar
