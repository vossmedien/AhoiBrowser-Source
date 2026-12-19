// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"

#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/visual_style.h"
#include "cc/paint/paint_flags.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/border.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

// Paint in the trailing slot without changing the row's content bounds.
class RemoteSelectionDot final : public views::Border {
 public:
  void Paint(const views::View& view, gfx::Canvas* canvas) override {
    constexpr int kRadius = 2;
    constexpr int kInset = visual_style::kSidebarTabRowHorizontalInset + 6;
    const auto* colors = view.GetColorProvider();
    if (!colors || view.width() < 2 * kInset || view.height() < 2 * kRadius) {
      return;
    }
    cc::PaintFlags dot;
    dot.setAntiAlias(true);
    dot.setColor(colors->GetColor(visual_style::kAccent));
    const int x = view.GetMirroredXInView(view.width() - kInset);
    // A tight split can use the entire right margin for a status or close
    // glyph. Keep the dot above that slot even when audio comes and goes.
    const auto slots = GetSidebarTabTrailingLayout(
        view.width(), view.height(), /*has_media_indicator=*/true,
        /*overlay_hover_action=*/false);
    const bool tight = slots.hover_action.right() >=
                       view.width() - kInset - kRadius;
    const float y = tight ? 5.0f : view.height() * 0.5f;
    canvas->DrawCircle(gfx::PointF(x, y), kRadius, dot);
  }

  gfx::Insets GetInsets() const override { return {}; }
  gfx::Size GetMinimumSize() const override { return {}; }
};

}  // namespace

std::unique_ptr<views::Border> CreateRemoteSelectionDot() {
  return std::make_unique<RemoteSelectionDot>();
}

void PaintSidebarMultiSelection(gfx::Canvas* canvas,
                                const ui::ColorProvider* colors,
                                const gfx::Rect& bounds,
                                const gfx::Rect& badge) {
  const SkColor accent = colors->GetColor(visual_style::kAccent);
  gfx::RectF outline(bounds);
  outline.Inset(gfx::InsetsF::VH(visual_style::kSidebarTabRowVerticalInset + 0.5f,
                                visual_style::kSidebarTabRowHorizontalInset + 0.5f));
  cc::PaintFlags stroke;
  stroke.setAntiAlias(true);
  stroke.setColor(accent);
  stroke.setStyle(cc::PaintFlags::kStroke_Style);
  stroke.setStrokeWidth(1.0f);
  canvas->DrawRoundRect(outline, visual_style::kSidebarTabCornerRadius - 0.5f, stroke);
  if (!badge.IsEmpty()) {
    canvas->DrawImageInt(
        gfx::CreateVectorIcon(vector_icons::kCheckCircleFilledIcon, 16, accent),
        badge.CenterPoint().x() - 8, badge.CenterPoint().y() - 8);
  }
}
}  // namespace ahoi::sidebar
