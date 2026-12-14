// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_edge_reveal_view.h"

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/empty_state/scene_cover.h"
#include "ahoi/browser/ui/sidebar/sidebar_edge_hint_style.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_palette.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

class SidebarEdgeRevealView final : public views::View,
                                    public ui::EventObserver,
                                    public gfx::AnimationDelegate {
  METADATA_HEADER(SidebarEdgeRevealView, views::View)

 public:
  explicit SidebarEdgeRevealView(base::RepeatingClosure reveal_callback)
      : reveal_callback_(std::move(reveal_callback)) {
    CHECK(reveal_callback_);
    SetFocusBehavior(FocusBehavior::NEVER);
    GetViewAccessibility().SetRole(ax::mojom::Role::kNone);
    GetViewAccessibility().SetIsIgnored(true);
    // The page's own layer lies at the window edge; the hint paints above it.
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    approach_.SetSlideDuration(kEdgeHintGlowDuration);
    approach_.SetTweenType(gfx::Tween::EASE_OUT);
    presence_.SetSlideDuration(kEdgeHintFadeDuration);
    presence_.SetTweenType(gfx::Tween::EASE_OUT);
    presence_.Reset(1.0);
  }

  SidebarEdgeRevealView(const SidebarEdgeRevealView&) = delete;
  SidebarEdgeRevealView& operator=(const SidebarEdgeRevealView&) = delete;
  ~SidebarEdgeRevealView() override = default;

  void SetAppearance(std::optional<SkColor> accent, bool reduced_motion) {
    if (accent_ == accent && reduced_motion_ == reduced_motion) {
      return;
    }
    accent_ = accent;
    reduced_motion_ = reduced_motion;
    SchedulePaint();
  }

  void SetCardShown(bool shown) {
    const bool fullscreen = IsFullscreen();
    if (fullscreen != fullscreen_) {
      fullscreen_ = fullscreen;
      SchedulePaint();
    }
    if (card_shown_ == shown) {
      return;
    }
    card_shown_ = shown;
    if (shown) {
      SetApproaching(false);
      presence_.Hide();
    } else {
      presence_.Show();
    }
  }

  void UpdatePointer(const gfx::Point& screen_point) {
    if (!IsDrawn() || card_shown_) {
      SetApproaching(false);
      return;
    }
    gfx::Point point = screen_point;
    views::View::ConvertPointFromScreen(this, &point);
    SetApproaching(
        IsPointerApproachingEdgeHint(point, size(), IsOnTrailingEdge()));
  }

  SidebarEdgeHintStateForTesting GetStateForTesting() {
    approach_.Reset(approach_.IsShowing() ? 1.0 : 0.0);
    presence_.Reset(presence_.IsShowing() ? 1.0 : 0.0);
    const EdgeHintLine line = CurrentLine();
    return {.approaching = approaching_,
            .card_shown = card_shown_,
            .monitoring_pointer = static_cast<bool>(event_monitor_),
            .opacity = line.opacity,
            .color = LineColor(),
            .line = line.line};
  }

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override {
    reveal_callback_.Run();
  }

  void OnMouseMoved(const ui::MouseEvent& event) override {
    reveal_callback_.Run();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const EdgeHintLine line = CurrentLine();
    if (line.opacity <= 0.0f || line.line.IsEmpty()) {
      return;
    }
    const SkColor color = LineColor();
    PaintBand(canvas, line.glow, color, line.opacity * kEdgeHintGlowOpacity);
    PaintBand(canvas, line.line, color, line.opacity);
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  void AddedToWidget() override {
    UpdatePointerMonitor();
    // The line lies on the content card: the empty window's sail scene
    // leaves it out.
    empty_state::AddSceneCover(this);
  }

  void RemovedFromWidget() override {
    event_monitor_.reset();
    SetApproaching(false);
  }

  void VisibilityChanged(views::View* starting_from, bool is_visible) override {
    views::View::VisibilityChanged(starting_from, is_visible);
    UpdatePointerMonitor();
  }

  // ui::EventObserver; views::View keeps its ui::EventHandler overload.
  using views::View::OnEvent;
  void OnEvent(const ui::Event& event) override {
    if (event.type() == ui::EventType::kMouseExited) {
      SetApproaching(false);
      return;
    }
    UpdatePointer(display::Screen::Get()->GetCursorScreenPoint());
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    SchedulePaint();
  }

  void AnimationEnded(const gfx::Animation* animation) override {
    SchedulePaint();
  }

 private:
  bool IsOnTrailingEdge() const { return parent() && x() > 0; }

  bool IsFullscreen() const {
    return GetWidget() && GetWidget()->IsFullscreen();
  }

  EdgeHintLine CurrentLine() const {
    return ComputeEdgeHintLine(
        size(), IsOnTrailingEdge(), IsFullscreen(),
        static_cast<float>(approach_.GetCurrentValue()),
        static_cast<float>(presence_.GetCurrentValue()), reduced_motion_);
  }

  SkColor LineColor() const {
    if (accent_) {
      return EdgeHintColor(*accent_);
    }
    const ui::ColorProvider* const provider = GetColorProvider();
    return EdgeHintColor(provider ? provider->GetColor(visual_style::kAccent)
                                  : gfx::kPlaceholderColor);
  }

  // A vertical band that fades in from both ends, so the line reads as light
  // rather than a bar.
  static void PaintBand(gfx::Canvas* canvas,
                        const gfx::RectF& band,
                        SkColor color,
                        float opacity) {
    if (band.IsEmpty() || opacity <= 0.0f) {
      return;
    }
    SkColor4f solid = SkColor4f::FromColor(color);
    solid.fA = opacity;
    SkColor4f clear = solid;
    clear.fA = 0.0f;
    const SkPoint points[2] = {{band.x(), band.y()},
                               {band.x(), band.bottom()}};
    const SkColor4f colors[4] = {clear, solid, solid, clear};
    const SkScalar positions[4] = {0.0f, 0.25f, 0.75f, 1.0f};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, 4, SkTileMode::kClamp));
    canvas->sk_canvas()->drawRect(gfx::RectFToSkRect(band), flags);
  }

  void SetApproaching(bool approaching) {
    if (approaching_ == approaching) {
      return;
    }
    approaching_ = approaching;
    if (approaching) {
      approach_.Show();
    } else {
      approach_.Hide();
    }
  }

  // Watches the pointer only while the hint is on screen. The monitor sees
  // moves over the page without taking them, so the page keeps every event
  // outside the 5 pt zone.
  void UpdatePointerMonitor() {
    if (!GetWidget() || !IsDrawn()) {
      event_monitor_.reset();
      SetApproaching(false);
      return;
    }
    if (!event_monitor_) {
      event_monitor_ = views::EventMonitor::CreateWindowMonitor(
          this, GetWidget()->GetNativeWindow(),
          {ui::EventType::kMouseMoved, ui::EventType::kMouseDragged,
           ui::EventType::kMouseExited});
    }
  }

  base::RepeatingClosure reveal_callback_;
  std::optional<SkColor> accent_;
  // Until the window's sidebar reports its policy, follow the system.
  bool reduced_motion_ = gfx::Animation::PrefersReducedMotion();
  bool card_shown_ = false;
  bool fullscreen_ = false;
  bool approaching_ = false;
  gfx::SlideAnimation approach_{this};
  gfx::SlideAnimation presence_{this};
  std::unique_ptr<views::EventMonitor> event_monitor_;
};

BEGIN_METADATA(SidebarEdgeRevealView)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateSidebarEdgeRevealView(
    base::RepeatingClosure reveal_callback) {
  return std::make_unique<SidebarEdgeRevealView>(
      std::move(reveal_callback));
}

void SetSidebarEdgeHintCardShown(views::View* edge_view, bool shown) {
  if (auto* const hint = views::AsViewClass<SidebarEdgeRevealView>(edge_view)) {
    hint->SetCardShown(shown);
  }
}

void SetSidebarEdgeHintAppearance(views::View* view,
                                  std::optional<SkColor> accent,
                                  bool reduced_motion) {
  for (views::View* ancestor = view; ancestor; ancestor = ancestor->parent()) {
    for (views::View* child : ancestor->children()) {
      if (auto* const hint = views::AsViewClass<SidebarEdgeRevealView>(child)) {
        hint->SetAppearance(accent, reduced_motion);
        return;
      }
    }
  }
}

void UpdateSidebarEdgeHintPointer(views::View* edge_view,
                                  const gfx::Point& screen_point) {
  if (auto* const hint = views::AsViewClass<SidebarEdgeRevealView>(edge_view)) {
    hint->UpdatePointer(screen_point);
  }
}

SidebarEdgeHintStateForTesting GetSidebarEdgeHintStateForTesting(
    views::View* edge_view) {
  auto* const hint = views::AsViewClass<SidebarEdgeRevealView>(edge_view);
  CHECK(hint);
  return hint->GetStateForTesting();
}

}  // namespace ahoi::sidebar
