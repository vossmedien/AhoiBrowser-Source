// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/surface_edge.h"

#include <memory>

#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/decoration/decoration.h"
#include "ui/decoration/highlight_border.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

namespace ahoi::appearance {

// Owned by its view through kSurfaceEdgeKey.
class SurfaceEdge : public views::ViewObserver {
 public:
  SurfaceEdge(views::View* view, const gfx::RoundedCornersF& corners)
      : view_(view),
        decoration_(
            ui::Decoration::CreateHighlightBorder(SK_ColorTRANSPARENT,
                                                  SK_ColorTRANSPARENT)) {
    if (!view_->layer()) {
      view_->SetPaintToLayer();
    }
    view_->AddLayerToRegion(decoration_->layer(), views::LayerRegion::kBelow);
    decoration_->SetRoundedCorners(corners);
    decoration_->SetContentBounds(view_->layer()->bounds());
    view_observation_.Observe(view_);
    UpdateColors();
    UpdateVisibility();
  }

  SurfaceEdge(const SurfaceEdge&) = delete;
  SurfaceEdge& operator=(const SurfaceEdge&) = delete;

  ~SurfaceEdge() override {
    if (view_) {
      OnViewIsDeleting(view_);
    }
  }

  void SetOpacity(float opacity) {
    if (opacity_ == opacity) {
      return;
    }
    opacity_ = opacity;
    UpdateVisibility();
  }

 private:
  // views::ViewObserver:
  void OnViewLayerBoundsSet(views::View* view) override {
    decoration_->SetContentBounds(view_->layer()->bounds());
    UpdateVisibility();
  }

  void OnViewAddedToWidget(views::View* view) override { UpdateVisibility(); }

  void OnViewThemeChanged(views::View* view) override { UpdateColors(); }

  void OnViewIsDeleting(views::View* view) override {
    decoration_.reset();
    view_observation_.Reset();
    view_ = nullptr;
  }

  // Fullscreen keeps the window's floating surfaces (#113), so the edge
  // stays there too. Only the owner's opacity (a floating sidebar card that
  // slides in or a docked one that is part of the window) decides.
  void UpdateVisibility() {
    if (!decoration_) {
      return;
    }
    decoration_->layer()->SetOpacity(opacity_);
    decoration_->layer()->SetVisible(opacity_ > 0.0f);
  }

  void UpdateColors() {
    const ui::ColorProvider* colors = view_->GetColorProvider();
    if (!colors || !decoration_) {
      return;
    }
    const bool dark =
        color_utils::IsDark(colors->GetColor(visual_style::kChromeSurface));
    auto* border = decoration_->GetSourceAs<ui::decoration::HighlightBorder>();
    CHECK(border);
    // The inner ring lies under the surface's own fill; only the outer edge
    // shows.
    border->SetColors(ResolveGlassHairline(dark),
                      ResolveSurfaceEdgeColor(dark));
  }

  raw_ptr<views::View> view_;
  float opacity_ = 1.0f;
  std::unique_ptr<ui::Decoration> decoration_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

}  // namespace ahoi::appearance

DEFINE_UI_CLASS_PROPERTY_TYPE(ahoi::appearance::SurfaceEdge*)

namespace ahoi::appearance {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SurfaceEdge, kSurfaceEdgeKey)

}  // namespace

void AttachSurfaceEdge(views::View* view, const gfx::RoundedCornersF& corners) {
  // Clear first, so the old edge leaves the view's layer regions before the
  // new one is added.
  view->ClearProperty(kSurfaceEdgeKey);
  view->SetProperty(kSurfaceEdgeKey,
                    std::make_unique<SurfaceEdge>(view, corners));
}

void SetSurfaceEdgeOpacity(views::View* view,
                           const gfx::RoundedCornersF& corners,
                           float opacity) {
  SurfaceEdge* edge = view->GetProperty(kSurfaceEdgeKey);
  if (!edge) {
    if (opacity <= 0.0f) {
      return;
    }
    AttachSurfaceEdge(view, corners);
    edge = view->GetProperty(kSurfaceEdgeKey);
  }
  edge->SetOpacity(opacity);
}

SkColor ResolveSurfaceEdgeColor(bool dark) {
  return dark
             ? SkColorSetA(SK_ColorWHITE, glass_tokens::kSurfaceEdgeDarkAlpha)
             : SkColorSetA(SK_ColorBLACK, glass_tokens::kSurfaceEdgeLightAlpha);
}

}  // namespace ahoi::appearance
