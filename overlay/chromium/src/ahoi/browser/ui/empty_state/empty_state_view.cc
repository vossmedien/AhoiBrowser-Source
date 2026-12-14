// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/empty_state/empty_state_view.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "ahoi/browser/ui/appearance/ambient_motion_policy.h"
#include "ahoi/browser/ui/empty_state/sail_scene_body.h"
#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#include "ahoi/browser/ui/empty_state/sail_lit_lines.h"
#include "ahoi/browser/ui/empty_state/scene_cover.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/scoped_observation.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_image.h"
#include "cc/paint/paint_shader.h"
#include "chrome/grit/chrome_unscaled_resources.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkPixmap.h"
#include "third_party/skia/include/core/SkRect.h"
#include "third_party/skia/include/core/SkSamplingOptions.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/native_theme/os_settings_provider.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

#if BUILDFLAG(IS_MAC)
#include "ahoi/browser/ui/empty_state/sail_scene_host.h"
#endif

namespace ahoi::empty_state {
namespace {

// Where the drawing lands in the view: centred, scaled to fit.
struct Placement {
  gfx::Rect image_bounds;
  float scale_x = 0.0f;
  float scale_y = 0.0f;

  gfx::PointF MapPoint(float x, float y) const {
    return gfx::PointF(static_cast<float>(image_bounds.x()) + x * scale_x,
                       static_cast<float>(image_bounds.y()) + y * scale_y);
  }
};

SkColor4f ToSkColor(sail::Rgb color, float alpha) {
  return {color.r, color.g, color.b, alpha};
}

// ambient motion is allowed, and hides again at rest; see
// docs/design/2026-11-17-segel-hintergrund-lebendig.md.
class EmptyStateView final : public views::View, public views::WidgetObserver {
 public:
  explicit EmptyStateView(PrefService* prefs)
      : low_power_observer_(base::BindRepeating(&EmptyStateView::UpdateMotion,
                                                base::Unretained(this))) {
    SetFocusBehavior(FocusBehavior::NEVER);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kPane);
    GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_AHOI_EMPTY_WORKSPACE_ACCESSIBLE_NAME));

    if (const gfx::ImageSkia* image =
            ui::ResourceBundle::GetSharedInstance().GetImageSkiaNamed(
                IDR_AHOI_EMPTY_WORKSPACE_BACKGROUND)) {
      source_ = *image;
    }
    // "Reduce motion" arrives as an OS settings change.
    os_settings_subscription_ =
        ui::OsSettingsProvider::RegisterOsSettingsChangedCallback(
            base::BindRepeating(&EmptyStateView::OnOsSettingsChanged,
                                base::Unretained(this)));
    // The level under Darstellung applies at once, without a restart (#120).
    if (prefs && prefs->FindPreference(appearance::kBackgroundMotionPref)) {
      motion_registrar_.Init(prefs);
      motion_registrar_.Add(
          appearance::kBackgroundMotionPref,
          base::BindRepeating(&EmptyStateView::OnBackgroundMotionChanged,
                              base::Unretained(this)));
    }
  }

  EmptyStateView(const EmptyStateView&) = delete;
  EmptyStateView& operator=(const EmptyStateView&) = delete;
  ~EmptyStateView() override = default;

  // views::View:
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    mask_ = gfx::ImageSkia();
    lit_lines_ = gfx::ImageSkia();
    UpdateColors();
    UpdateSceneDrawing();
    SchedulePaint();
  }

  void Layout(PassKey) override {
    UpdatePlacement();
    UpdateSceneBounds();
    UpdateMotion();
  }

  // The native scene follows the view's place in the window, not only its
  // size (for example when the sidebar is resized).
  bool GetNeedsNotificationWhenVisibleBoundsChange() const override {
    return true;
  }
  void OnVisibleBoundsChanged() override { UpdateSceneBounds(); }

  void OnPaint(gfx::Canvas* canvas) override {
    if (!GetColorProvider()) {
      return;
    }
    UpdateColors();
    cc::PaintFlags background;
    background.setStyle(cc::PaintFlags::kFill_Style);
    background.setColor(surface_);
    canvas->DrawRect(GetLocalBounds(), background);

    if (mask_.isNull() || placement_.image_bounds.IsEmpty()) {
      return;
    }
    const sail::Palette& palette = CurrentPalette();
    PaintSkyGradient(canvas, palette);
    PaintSky(canvas, palette);
    cc::PaintFlags flags;
    flags.setAlphaf(palette.drawing_alpha);
    const gfx::Rect& dst = placement_.image_bounds;
    canvas->DrawImageInt(mask_, 0, 0, mask_.width(), mask_.height(), dst.x(),
                         dst.y(), dst.width(), dst.height(), /*filter=*/true,
                         flags);
    PaintLitLines(canvas);
    PaintGlitter(canvas, palette);
  }

  void VisibilityChanged(views::View* starting_from, bool is_visible) override {
    UpdateMotion();
  }

  void AddedToWidget() override {
    widget_observation_.Reset();
    widget_observation_.Observe(GetWidget());
    covers_subscription_ = SubscribeToSceneCovers(
        GetWidget(), base::BindRepeating(&EmptyStateView::OnSceneCoversChanged,
                                         base::Unretained(this)));
#if BUILDFLAG(IS_MAC)
    scene_ = std::make_unique<SailSceneHost>(
        GetWidget()->GetNativeWindow(),
        base::BindRepeating(&EmptyStateView::UpdateMotion,
                            base::Unretained(this)));
    UpdateMotionStyle();
    UpdateSceneDrawing();
    UpdateSceneBounds();
#endif
    UpdateMotion();
  }

  void RemovedFromWidget() override { DetachFromWidget(); }

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override {
    UpdateMotion();
  }

  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    UpdateMotion();
  }

  // Leaving the Dock arrives only as a show state change on macOS: activation
  // and the occlusion change come while the window still reports minimized.
  void OnWidgetShowStateChanged(views::Widget* widget) override {
    UpdateMotion();
  }

  void OnWidgetDestroying(views::Widget* widget) override {
    DetachFromWidget();
  }

 private:
  void DetachFromWidget() {
    widget_observation_.Reset();
    covers_subscription_ = {};
#if BUILDFLAG(IS_MAC)
    scene_.reset();
#endif
  }

  void UpdateColors() {
    const ui::ColorProvider* colors = GetColorProvider();
    if (!colors) {
      return;
    }
    surface_ = colors->GetColor(visual_style::kChromeSurface);
    // Use only the asset's alpha; its RGB must not tint the native theme.
    ink_ = colors->GetColor(visual_style::kMutedText);
    // Night with the moon on dark surfaces, a sunset on light ones.
    dark_ = color_utils::IsDark(surface_);
    if (mask_.isNull() && !source_.isNull()) {
      mask_ = gfx::ImageSkiaOperations::CreateColorMask(source_, ink_);
    }
    if (lit_lines_.isNull() && !source_.isNull()) {
      lit_lines_ = CreateLitLines(source_.GetRepresentation(1.0f).GetBitmap(),
                                  CurrentPalette().lit, &lit_lines_region_);
    }
  }

  const sail::Palette& CurrentPalette() const {
    return sail::PaletteFor(dark_);
  }

  void UpdatePlacement() {
    const gfx::Rect bounds = GetLocalBounds();
    const int source_width = source_.width();
    const int source_height = source_.height();
    if (bounds.IsEmpty() || source_width <= 0 || source_height <= 0) {
      placement_ = Placement();
      return;
    }
    // The stage of design D: the drawing with sky above it for the moon's
    // halo, the stars and the shooting star, fitted and centred.
    const float stage_height = source_height + sail::kStageSky;
    const float scale =
        std::min(static_cast<float>(bounds.width()) / source_width,
                 static_cast<float>(bounds.height()) / stage_height);
    const int width = std::max(1, static_cast<int>(source_width * scale));
    const int height = std::max(1, static_cast<int>(source_height * scale));
    const float top =
        (bounds.height() - stage_height * scale) / 2 + sail::kStageSky * scale;
    placement_.image_bounds = gfx::Rect(
        bounds.x() + (bounds.width() - width) / 2,
        bounds.y() + static_cast<int>(std::round(top)), width, height);
    placement_.scale_x = static_cast<float>(width) / source_width;
    placement_.scale_y = static_cast<float>(height) / source_height;
  }

  // Soft light as in the native scene (sail::Glow, CAGradientLayer).
  void PaintGlow(gfx::Canvas* canvas,
                 const sail::Glow& glow,
                 sail::Rgb color) const {
    const gfx::PointF center =
        placement_.MapPoint(glow.center.x, glow.center.y);
    const float radius_x = glow.rx * placement_.scale_x;
    const float radius_y = glow.ry * placement_.scale_y;
    if (radius_x <= 0 || radius_y <= 0) {
      return;
    }
    std::vector<SkColor4f> colors;
    std::vector<SkScalar> positions;
    for (const auto& [at, factor] : sail::GlowStops(glow.core)) {
      colors.push_back(ToSkColor(color, glow.alpha * factor));
      positions.push_back(at);
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    SkMatrix matrix = SkMatrix::Scale(1.0f, radius_y / radius_x);
    matrix.postTranslate(center.x(), center.y());
    flags.setShader(cc::PaintShader::MakeRadialGradient(
        SkPoint::Make(0, 0), radius_x, colors.data(), positions.data(),
        static_cast<int>(colors.size()), SkTileMode::kClamp,
        SkGradient::Interpolation(), /*flags=*/0, &matrix));
    canvas->DrawRect(gfx::RectF(center.x() - radius_x, center.y() - radius_y,
                                2 * radius_x, 2 * radius_y),
                     flags);
  }

  // The night or sunset sky over the whole view: the palette's stops on the
  // drawing's rows, held above and below them.
  void PaintSkyGradient(gfx::Canvas* canvas,
                        const sail::Palette& palette) const {
    std::vector<SkColor4f> colors;
    std::vector<SkScalar> positions;
    const float top = placement_.MapPoint(0, palette.sky.front().y).y();
    const float bottom = placement_.MapPoint(0, palette.sky.back().y).y();
    if (bottom <= top) {
      return;
    }
    for (const sail::SkyStop& stop : palette.sky) {
      colors.push_back(ToSkColor(stop.color, stop.alpha));
      positions.push_back((placement_.MapPoint(0, stop.y).y() - top) /
                          (bottom - top));
    }
    const SkPoint points[2] = {SkPoint::Make(0, top), SkPoint::Make(0, bottom)};
    cc::PaintFlags flags;
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors.data(), positions.data(),
        static_cast<int>(colors.size()), SkTileMode::kClamp));
    canvas->DrawRect(GetLocalBounds(), flags);
  }

  // The disc of the moon or sun, sharp, from the image the moving scene
  // shows too (sail_scene_body.h).
  void PaintDisc(gfx::Canvas* canvas, const sail::Palette& palette) {
    const gfx::PointF center =
        placement_.MapPoint(palette.body_center.x, palette.body_center.y);
    const float half =
        sail::BodyImageHalfSide(palette.body_radius) * placement_.scale_y;
    if (half <= 0) {
      return;
    }
    if (!body_ || body_dark_ != dark_) {
      sail::BodyImage image =
          sail::RenderBody(palette.moon, palette.disc_alpha, dark_);
      SkBitmap bitmap;
      bitmap.allocPixels(SkImageInfo::Make(
          image.size, image.size, kRGBA_8888_SkColorType, kPremul_SkAlphaType));
      bitmap.writePixels(SkPixmap(bitmap.info(), image.rgba.data(),
                                  static_cast<size_t>(image.size) * 4));
      bitmap.setImmutable();
      body_ = cc::PaintImage::CreateFromBitmap(std::move(bitmap));
      body_dark_ = dark_;
    }
    canvas->sk_canvas()->drawImageRect(
        body_, SkRect::MakeWH(body_.width(), body_.height()),
        SkRect::MakeXYWH(center.x() - half, center.y() - half, 2 * half,
                         2 * half),
        SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear),
        nullptr, SkCanvas::kStrict_SrcRectConstraint);
  }

  // Moon or sun with halo and glow, its path of light, and the stars, at
  // rest.
  void PaintSky(gfx::Canvas* canvas, const sail::Palette& palette) {
    const sail::Point body = palette.body_center;
    if (palette.halo_alpha > 0) {
      PaintGlow(canvas,
                {body, palette.halo_radius, palette.halo_radius,
                 palette.halo_alpha, 0.0f},
                palette.halo);
    }
    PaintGlow(canvas,
              {body, palette.glow_radius, palette.glow_radius,
               palette.glow_alpha, sail::kMoonGlowCore},
              palette.light);
    PaintDisc(canvas, palette);
    const float scale = placement_.scale_y;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    for (size_t i = 0; i < 2; ++i) {
      PaintGlow(canvas, sail::PathGlow(i, palette.path_alpha), palette.light);
    }
    if (palette.star_alpha <= 0) {
      return;
    }
    flags.setStyle(cc::PaintFlags::kFill_Style);
    const double level = sail::kStarRestLevel;
    flags.setColor(
        ToSkColor(palette.light, palette.star_alpha * (0.25 + 0.75 * level)));
    for (const sail::Star& star : sail::Stars()) {
      const gfx::PointF at = placement_.MapPoint(star.x, star.y);
      SkPathBuilder path;
      const auto corners =
          sail::SparkleCorners(star.size * (0.6f + 0.4f * level) * scale);
      path.moveTo(at.x() + corners[0].x, at.y() + corners[0].y);
      for (size_t i = 1; i < corners.size(); ++i) {
        path.lineTo(at.x() + corners[i].x, at.y() + corners[i].y);
      }
      path.close();
      canvas->DrawPath(path.detach(), flags);
    }
  }

  // The same lines in the colour of the light under the moon's path.
  void PaintLitLines(gfx::Canvas* canvas) const {
    if (lit_lines_.isNull()) {
      return;
    }
    // Placed in fractional DIPs, exactly over the drawn lines.
    const gfx::Rect& region = lit_lines_region_;
    const gfx::PointF origin = placement_.MapPoint(region.x(), region.y());
    gfx::ScopedCanvas scoped(canvas);
    canvas->sk_canvas()->translate(origin.x(), origin.y());
    canvas->sk_canvas()->scale(placement_.scale_x, placement_.scale_y);
    canvas->DrawImageInt(lit_lines_, 0, 0, region.width(), region.height(), 0,
                         0, region.width(), region.height(),
                         /*filter=*/true);
  }

  // At rest every third speck of glitter stays, at half strength.
  void PaintGlitter(gfx::Canvas* canvas, const sail::Palette& palette) const {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    for (const sail::Speck& speck : sail::Specks()) {
      if (!speck.tone) {
        continue;
      }
      flags.setColor(ToSkColor(palette.speck[1],
                               static_cast<float>(sail::kSpeckRestLevel *
                                                  sail::SpeckWeight(speck))));
      const gfx::PointF at = placement_.MapPoint(speck.x, speck.y);
      const float rx = speck.len * placement_.scale_x;
      const float ry = speck.thick * placement_.scale_y;
      canvas->sk_canvas()->drawOval(
          SkRect::MakeLTRB(at.x() - rx, at.y() - ry, at.x() + rx, at.y() + ry),
          flags);
    }
  }

  void UpdateSceneDrawing() {
#if BUILDFLAG(IS_MAC)
    if (!scene_ || source_.isNull() || !GetColorProvider()) {
      return;
    }
    UpdateColors();
    scene_->SetDrawing(source_.GetRepresentation(1.0f).GetBitmap(), surface_,
                       ink_, dark_);
#endif
  }

  void UpdateSceneBounds() {
#if BUILDFLAG(IS_MAC)
    if (!scene_ || !GetWidget()) {
      return;
    }
    // Same corners as the content card, which clips this view's layer.
    gfx::RoundedCornersF radii;
    if (layer()) {
      radii = layer()->rounded_corner_radii();
    }
    scene_->SetBounds(ConvertRectToWidget(GetLocalBounds()),
                      placement_.image_bounds,
                      std::max(radii.upper_left(), radii.upper_right()),
                      std::max(radii.lower_left(), radii.lower_right()));
    // What Views draws over the card (sidebar card, navigation row, pill,
    // edge hint) stays visible through the scene.
    scene_->SetCutouts(
        GetSceneCutouts(GetWidget(), ConvertRectToWidget(GetLocalBounds())));
#endif
  }

  void OnSceneCoversChanged() {
    // Tabs hide the empty state; it lays out again when it returns.
    if (IsDrawn()) {
      UpdateSceneBounds();
    }
  }

  void OnOsSettingsChanged(bool force_notify) {
    gfx::Animation::UpdatePrefersReducedMotion();
    UpdateMotion();
  }

  appearance::BackgroundMotion GetBackgroundMotion() const {
    const PrefService* prefs = motion_registrar_.prefs();
    return prefs ? appearance::BackgroundMotionFromPref(
                       prefs->GetInteger(appearance::kBackgroundMotionPref))
                 : appearance::kDefaultBackgroundMotion;
  }

  void OnBackgroundMotionChanged() {
    UpdateMotionStyle();
    UpdateMotion();
  }

  // The level's rate and camera (appearance::MotionStyleFor).
  void UpdateMotionStyle() {
#if BUILDFLAG(IS_MAC)
    if (scene_) {
      const appearance::MotionStyle style =
          appearance::MotionStyleFor(GetBackgroundMotion());
      scene_->SetMotionStyle(style.frame_rate, style.camera_drift);
    }
#endif
  }

  void UpdateMotion() {
#if BUILDFLAG(IS_MAC)
    if (!scene_) {
      return;
    }
    views::Widget* widget = GetWidget();
    const bool drawn = widget && widget->IsVisible() && IsDrawn() &&
                       !placement_.image_bounds.IsEmpty();
    const bool minimized = widget && widget->IsMinimized();
    const bool occluded = scene_->IsWindowOccluded();
    const bool reduced_motion = !gfx::Animation::ShouldRenderRichAnimation();
    const bool low_power = appearance::IsLowPowerModeEnabled();
    const bool off =
        GetBackgroundMotion() == appearance::BackgroundMotion::kOff;
    const bool active = widget && widget->IsActive();
    const bool allowed = appearance::AllowsAmbientMotion({
        .drawn = drawn,
        // The key window only: an own panel (command bar with its in-window
        // scrim) or another window or app in front pauses the scene.
        .window_active = active,
        .window_minimized = minimized,
        .window_occluded = occluded,
        .reduced_motion = reduced_motion,
        .low_power_mode = low_power,
        .motion_off = off,
    });
    // Pause and Stop are cheap when already applied; they always run, so a
    // scene held on screen hides as soon as a tab covers it.
    if (allowed && scene_->IsRunning()) {
      return;
    }
    if (allowed) {
      UpdateSceneBounds();
      scene_->Start();
    } else if (reduced_motion || low_power || off) {
      // Back to the still image: glide to rest while it is on screen, vanish
      // at once when tabs, hiding, minimizing or covering take it away.
      scene_->Stop(/*glide=*/drawn && !minimized && !occluded);
    } else {
      // Hold the scene where it is, so a tab switch or another window in
      // front continues it rather than starting over (#94, 22 Nov). Off
      // screen while a tab covers the empty state, and while the window is
      // not key: the native scene lies above everything Views draws, so an
      // own panel's in-window scrim must not find it there. The still image
      // shows meanwhile; the held scene then fades back in over it.
      scene_->Pause(/*hide=*/!drawn || !active, /*fade_back=*/drawn);
    }
#endif
  }

  gfx::ImageSkia source_;
  // `source_` tinted with `ink_` for the current theme.
  gfx::ImageSkia mask_;
  // The lit lines under the moon's path and where they lie in the drawing.
  gfx::ImageSkia lit_lines_;
  gfx::Rect lit_lines_region_;
  // The moon or sun disc for `body_dark_`.
  cc::PaintImage body_;
  bool body_dark_ = false;
  SkColor surface_ = SK_ColorTRANSPARENT;
  SkColor ink_ = SK_ColorTRANSPARENT;
  bool dark_ = true;
  Placement placement_;
#if BUILDFLAG(IS_MAC)
  std::unique_ptr<SailSceneHost> scene_;
#endif
  appearance::LowPowerModeObserver low_power_observer_;
  base::CallbackListSubscription os_settings_subscription_;
  PrefChangeRegistrar motion_registrar_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::CallbackListSubscription covers_subscription_;
};

}  // namespace

std::unique_ptr<views::View> CreateEmptyStateView(PrefService* prefs) {
  return std::make_unique<EmptyStateView>(prefs);
}

}  // namespace ahoi::empty_state
