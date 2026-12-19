// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_domain_pill_view.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_edge_hint_style.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_targeter.h"

namespace ahoi {
namespace {

constexpr int kIconSize = 13;
constexpr int kIconTextGap = 6;
constexpr int kLeadingPadding = 11;
constexpr int kTrailingPadding = 12;
constexpr int kCopyButtonSize = 24;
// Room for the seam's glow around it, inside the seam's own view.
constexpr int kSeamGlowMargin = 5;
constexpr int kSeamGlowBlur = 4;

bool UsesGerman() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

float Lerp(float from, float to, double k) {
  return from + (to - from) * static_cast<float>(k);
}

SkColor MixColors(SkColor from, SkColor to, double k) {
  // Signed: a channel that falls (seam alpha 0xd9 to glass 0xc7) must not
  // wrap around.
  const auto channel = [k = std::clamp(k, 0.0, 1.0)](int a, int b) {
    return static_cast<U8CPU>(std::lround(a + (b - a) * k));
  };
  return SkColorSetARGB(channel(SkColorGetA(from), SkColorGetA(to)),
                        channel(SkColorGetR(from), SkColorGetR(to)),
                        channel(SkColorGetG(from), SkColorGetG(to)),
                        channel(SkColorGetB(from), SkColorGetB(to)));
}

}  // namespace

// The seam in a layer of its own: only it stretches into the row, the badge
// keeps its shape while it fades.
class NavigationDomainPillView::SeamView final : public views::View {
  METADATA_HEADER(SeamView, views::View)

 public:
  explicit SeamView(const NavigationDomainPillView* pill) : pill_(pill) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetCanProcessEventsWithinSubtree(false);
    SetProperty(views::kViewIgnoredByLayoutKey, true);
  }

  // The seam itself, in this view's coordinates.
  gfx::RectF Shape() const {
    return gfx::RectF(kSeamGlowMargin, kSeamGlowMargin, kDomainPillSeamWidth,
                      kDomainPillSeamHeight);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const ui::ColorProvider* provider = GetColorProvider();
    if (!provider) {
      return;
    }
    // A quiet light in the Space colour. It keeps the collapsed navigation
    // discoverable without competing with the page below.
    const double m = pill_->reduced_motion_ ? 0.0 : pill_->morph();
    const SkColor accent =
        sidebar::EdgeHintColor(provider->GetColor(visual_style::kAccent));
    const SkColor glass = SkColorSetA(provider->GetColor(pill_->glass_color_),
                                      pill_->glass_alpha_);
    const SkColor glow =
        SkColorSetA(accent, static_cast<U8CPU>(std::lround(0x36 * (1.0 - m))));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(MixColors(SkColorSetA(accent, 0xd9), glass, m));
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(), kSeamGlowBlur, glow)}));
    const gfx::RectF shape = Shape();
    const float radius = shape.height() / 2.0f;
    canvas->sk_canvas()->drawRRect(
        SkRRect::MakeRectXY(gfx::RectFToSkRect(shape), radius, radius), flags);
  }

 private:
  const raw_ptr<const NavigationDomainPillView> pill_;
};

BEGIN_METADATA(NavigationDomainPillView, SeamView)
END_METADATA

NavigationDomainPillView::NavigationDomainPillView(
    PressedCallback pressed_callback,
    base::RepeatingClosure entered_callback,
    base::RepeatingClosure exited_callback,
    std::u16string reveal_accessible_name)
    : views::Button(std::move(pressed_callback)),
      entered_callback_(std::move(entered_callback)),
      exited_callback_(std::move(exited_callback)),
      reveal_accessible_name_(std::move(reveal_accessible_name)) {
  // Icon and domain sit in the badge below the seam; the margin beside and
  // below it holds its shadow.
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(
          kDomainPillTopInset + kDomainPillSeamHeight + kDomainPillBadgeGap,
          kDomainPillShadowMargin + kLeadingPadding, kDomainPillShadowMargin,
          kDomainPillShadowMargin + kTrailingPadding),
      kIconTextGap));
  layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  security_icon_ = AddChildView(std::make_unique<views::ImageView>());
  security_icon_->SetCanProcessEventsWithinSubtree(false);
  domain_label_ = AddChildView(std::make_unique<views::Label>());
  domain_label_->SetCanProcessEventsWithinSubtree(false);
  domain_label_->SetAutoColorReadabilityEnabled(false);
  // Icon and domain fade with the badge.
  for (views::View* content :
       {static_cast<views::View*>(security_icon_.get()),
        static_cast<views::View*>(domain_label_.get())}) {
    content->SetPaintToLayer();
    content->layer()->SetFillsBoundsOpaquely(false);
  }
  domain_label_->SetSubpixelRenderingEnabled(false);
  domain_label_->SetEnabledColor(visual_style::kText);
  domain_label_->SetFontList(domain_label_->font_list()
                                 .DeriveWithSizeDelta(-1)
                                 .DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  // A long domain keeps its registrable end, which is the part that matters.
  domain_label_->SetElideBehavior(gfx::ELIDE_HEAD);
  // A domain reads left to right like the address field, even when a label
  // of it is written right to left.
  domain_label_->SetDirectionalityMode(gfx::DIRECTIONALITY_AS_URL);
  domain_label_->SetMaximumWidthSingleLine(kDomainPillMaxTextWidth);
  copy_button_ = AddChildView(std::make_unique<views::ImageButton>(
      base::BindRepeating(&NavigationDomainPillView::OnCopyPressed,
                          base::Unretained(this))));
  views::ConfigureVectorImageButton(copy_button_);
  copy_button_->SetImageModel(
      STATE_NORMAL, ui::ImageModel::FromVectorIcon(vector_icons::kLinkIcon,
                                                    visual_style::kMutedText,
                                                    kIconSize));
  copy_button_->SetImageModel(
      STATE_HOVERED, ui::ImageModel::FromVectorIcon(vector_icons::kLinkIcon,
                                                     visual_style::kText,
                                                     kIconSize));
  copy_button_->SetImageModel(
      STATE_PRESSED, ui::ImageModel::FromVectorIcon(vector_icons::kLinkIcon,
                                                     visual_style::kText,
                                                     kIconSize));
  copy_button_->SetPreferredSize(gfx::Size(kCopyButtonSize, kCopyButtonSize));
  copy_button_->SetFocusBehavior(FocusBehavior::ALWAYS);
  const std::u16string copy_label =
      l10n_util::GetStringUTF16(IDS_AHOI_COPY_ACTIVE_PAGE_LINK);
  copy_button_->SetAccessibleName(copy_label);
  copy_button_->SetTooltipText(copy_label);
  copy_button_->SetVisible(false);
  copy_button_->SetPaintToLayer();
  copy_button_->layer()->SetFillsBoundsOpaquely(false);
  seam_ = AddChildView(std::make_unique<SeamView>(this));

  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  appearance::SurfaceAppearance initial;
  initial.border_thickness = 0;
  SetMaterial(initial);
  SetFocusBehavior(FocusBehavior::ALWAYS);
  // Only seam and badge take the pointer, not the margin that holds the glow
  // and shadow over the page.
  SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
  dim_animation_.SetSlideDuration(kDomainPillDimDuration);
  dim_animation_.SetTweenType(gfx::Tween::EASE_IN_OUT);
  ApplyIdentity();
  ApplyMorph();
}

NavigationDomainPillView::~NavigationDomainPillView() = default;

void NavigationDomainPillView::SetIdentity(
    const NavigationPageIdentity& identity) {
  // Every toolbar update reports the identity; only a change relayouts.
  if (identity == identity_) {
    return;
  }
  identity_ = identity;
  ApplyIdentity();
  PreferredSizeChanged();
  // A new site is shown at full strength, so its domain is noticed.
  WakeUp();
}

void NavigationDomainPillView::SetCopyLinkCallback(CopyLinkCallback callback) {
  copy_link_callback_ = std::move(callback);
  // A visible action is available only when its browser-owned operation is
  // wired. This keeps a disabled child from falling through to the parent
  // address-field action.
  ApplyIdentity();
  PreferredSizeChanged();
}

void NavigationDomainPillView::ApplyIdentity() {
  copy_button_->SetVisible(identity_.web_page && copy_link_callback_ &&
                           !identity_.domain.empty());
  domain_label_->SetText(identity_.domain);
  domain_label_->SetVisible(!identity_.domain.empty());
  UpdateSecurityIcon();
  UpdateAccessibleName();
  SchedulePaint();
}

void NavigationDomainPillView::SetMaterial(
    const appearance::SurfaceAppearance& appearance) {
  const auto alpha = static_cast<SkAlpha>(std::lround(
      std::clamp(appearance.uses_glass() ? appearance.opacity : 1.0f, 0.0f,
                 1.0f) *
      255.0f));
  glass_color_ = appearance.uses_glass() ? appearance.background_color
                                         : visual_style::kSelectedSurface;
  glass_alpha_ = alpha;
  SchedulePaint();
  if (seam_) {
    seam_->SchedulePaint();
  }
}

void NavigationDomainPillView::SetMorphTarget(const gfx::RectF& row_bounds) {
  morph_target_ = row_bounds;
}

void NavigationDomainPillView::SetMorphProgress(double navigation_visibility,
                                                bool reduced_motion,
                                                bool revealing) {
  const float opacity_before = badge_opacity();
  const bool turned = revealing != revealing_;
  navigation_visibility_ = std::clamp(navigation_visibility, 0.0, 1.0);
  reduced_motion_ = reduced_motion;
  revealing_ = revealing;
  // A motion that turns round mid-way carries the badge on from where it
  // is instead of jumping to the other direction's curve (#124 review).
  if (reduced_motion_ || navigation_visibility_ <= 0.0 ||
      navigation_visibility_ >= 1.0) {
    turn_.reset();
  } else if (turned) {
    turn_.reset();
    if (std::abs(DirectionalBadgeOpacity() - opacity_before) > 0.001f) {
      turn_ = Turn{navigation_visibility_, opacity_before};
    }
  }
  ApplyMorph();
}

float NavigationDomainPillView::DirectionalBadgeOpacity() const {
  // Gone in the reveal's first 80 ms, back in the hide's last 80 ms.
  const double gone =
      navigation_visibility_ / (revealing_ ? kDomainPillBadgeRevealFadeEnd
                                           : kDomainPillBadgeHideFadeStart);
  return static_cast<float>(1.0 - std::clamp(gone, 0.0, 1.0));
}

double NavigationDomainPillView::morph() const {
  return std::clamp(navigation_visibility_ / kDomainPillMorphFadeEnd, 0.0, 1.0);
}

float NavigationDomainPillView::badge_opacity() const {
  if (reduced_motion_) {
    return static_cast<float>(1.0 - morph());
  }
  if (!turn_) {
    return DirectionalBadgeOpacity();
  }
  // After a turn: straight from the turning point to the direction's end,
  // fully gone where the reveal's fade ends, fully back at rest.
  const double from = turn_->visibility;
  if (revealing_) {
    const double end = std::max(kDomainPillBadgeRevealFadeEnd, from + 0.01);
    const double k = std::clamp((navigation_visibility_ - from) / (end - from),
                                0.0, 1.0);
    return static_cast<float>(turn_->opacity * (1.0 - k));
  }
  if (from <= 0.0) {
    return 1.0f;
  }
  const double k = std::clamp((from - navigation_visibility_) / from, 0.0, 1.0);
  return static_cast<float>(turn_->opacity + (1.0 - turn_->opacity) * k);
}

const ui::Layer* NavigationDomainPillView::seam_layer() const {
  return seam_->layer();
}

bool NavigationDomainPillView::has_badge() const {
  return !identity_.domain.empty() ||
         identity_.security != NavigationPageIdentity::Security::kNone;
}

gfx::RectF NavigationDomainPillView::SeamBounds() const {
  return gfx::RectF((width() - kDomainPillSeamWidth) / 2.0f,
                    kDomainPillTopInset, kDomainPillSeamWidth,
                    kDomainPillSeamHeight);
}

gfx::RectF NavigationDomainPillView::BadgeBounds() const {
  const float w = std::max(0.0f, width() - 2.0f * kDomainPillShadowMargin);
  return gfx::RectF(
      (width() - w) / 2.0f,
      kDomainPillTopInset + kDomainPillSeamHeight + kDomainPillBadgeGap, w,
      kDomainPillBadgeHeight);
}

bool NavigationDomainPillView::GetHitTestMask(SkPath* mask) const {
  // Seam and badge, at least as wide as the seam.
  const float w =
      std::max(BadgeBounds().width(), static_cast<float>(kDomainPillSeamWidth));
  *mask = SkPath::Rect(gfx::RectFToSkRect(
      gfx::RectF((width() - w) / 2.0f, 0, w, kDomainPillHoverHeight)));
  return true;
}

void NavigationDomainPillView::Layout(PassKey) {
  LayoutSuperclass<views::Button>(this);
  const gfx::RectF seam = SeamBounds();
  seam_->SetBounds(static_cast<int>(std::lround(seam.x())) - kSeamGlowMargin,
                   kDomainPillTopInset - kSeamGlowMargin,
                   kDomainPillSeamWidth + 2 * kSeamGlowMargin,
                   kDomainPillSeamHeight + 2 * kSeamGlowMargin);
  ApplyMorph();
}

void NavigationDomainPillView::OnPaintBackground(gfx::Canvas* canvas) {
  const ui::ColorProvider* provider = GetColorProvider();
  const float opacity = badge_opacity() * dim_factor();
  if (!provider || !has_badge() || opacity <= 0.0f) {
    return;
  }
  // Keep the badge close to the native toolbar material. A neutral rim gives
  // it a clear edge on both bright and dark pages without turning it into a
  // decorative gradient or a second accent surface.
  const gfx::RectF shape = BadgeBounds();
  const float radius = shape.height() / 2.0f;
  const bool dark =
      color_utils::IsDark(provider->GetColor(visual_style::kChromeSurface));
  const bool emphasized = HasFocus() || GetState() == STATE_HOVERED ||
                           GetState() == STATE_PRESSED;
  const auto scaled = [opacity](int alpha) {
    return static_cast<U8CPU>(std::lround(alpha * opacity));
  };
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(
      SkColorSetA(provider->GetColor(glass_color_), scaled(glass_alpha_)));
  flags.setLooper(gfx::CreateShadowDrawLooper(
      {gfx::ShadowValue(gfx::Vector2d(0, 2), 6,
                        SkColorSetA(SK_ColorBLACK,
                                    scaled(dark ? 0x48 : 0x1c)))}));
  SkRRect badge =
      SkRRect::MakeRectXY(gfx::RectFToSkRect(shape), radius, radius);
  canvas->sk_canvas()->drawRRect(badge, flags);
  badge.inset(0.5f, 0.5f);
  cc::PaintFlags rim;
  rim.setAntiAlias(true);
  rim.setStyle(cc::PaintFlags::kStroke_Style);
  rim.setStrokeWidth(1.0f);
  rim.setColor(SkColorSetA(dark ? SK_ColorWHITE : SK_ColorBLACK,
                           scaled(emphasized ? 0x3c : 0x20)));
  canvas->sk_canvas()->drawRRect(badge, rim);
}

void NavigationDomainPillView::WakeUp() {
  resting_ = false;
  if (reduced_motion_) {
    dim_animation_.Reset(0.0);
  } else {
    dim_animation_.Hide();
  }
  ApplyMorph();
  idle_timer_.Start(FROM_HERE, kDomainPillIdleDelay,
                    base::BindOnce(&NavigationDomainPillView::Rest,
                                   base::Unretained(this)));
}

float NavigationDomainPillView::dim_factor() const {
  return 1.0f - (1.0f - kDomainPillRestingOpacity) *
                    static_cast<float>(dim_animation_.GetCurrentValue());
}

gfx::Size NavigationDomainPillView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  const gfx::Size content = views::Button::CalculatePreferredSize(
      views::SizeBounds(views::SizeBound(), available_size.height()));
  // Never narrower than the seam (or the notch's hit area it replaces).
  return gfx::Size(std::max({content.width(),
                             kDomainPillSeamWidth + 2 * kDomainPillShadowMargin,
                             visual_style::kNavigationRevealNotchWidth}),
                   kDomainPillViewHeight);
}

void NavigationDomainPillView::OnMouseEntered(const ui::MouseEvent& event) {
  views::Button::OnMouseEntered(event);
  WakeUp();
  // Keep the badge stable while the pointer approaches the copy button.
  // The seam and the top edge still reveal the full navigation row.
  if (!copy_button_->GetVisible() || event.y() < BadgeBounds().y()) {
    engaged_ = true;
    entered_callback_.Run();
  }
}

void NavigationDomainPillView::OnMouseMoved(const ui::MouseEvent& event) {
  views::Button::OnMouseMoved(event);
  if (!engaged_ && event.y() < BadgeBounds().y()) {
    engaged_ = true;
    entered_callback_.Run();
  }
}

void NavigationDomainPillView::OnMouseExited(const ui::MouseEvent& event) {
  views::Button::OnMouseExited(event);
  engaged_ = false;
  exited_callback_.Run();
}

void NavigationDomainPillView::OnFocus() {
  views::Button::OnFocus();
  WakeUp();
  entered_callback_.Run();
}

void NavigationDomainPillView::OnThemeChanged() {
  views::Button::OnThemeChanged();
  UpdateSecurityIcon();
  SchedulePaint();
}

void NavigationDomainPillView::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  // Hover and press only change the restrained rim. Repainting this small
  // view is cheaper and more predictable than adding another animation layer.
  SchedulePaint();
}

void NavigationDomainPillView::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation != &dim_animation_) {
    views::Button::AnimationProgressed(animation);
    return;
  }
  ApplyMorph();
}

void NavigationDomainPillView::Rest() {
  resting_ = true;
  if (reduced_motion_) {
    dim_animation_.Reset(1.0);
  } else {
    dim_animation_.Show();
  }
  ApplyMorph();
}

void NavigationDomainPillView::UpdateSecurityIcon() {
  switch (identity_.security) {
    case NavigationPageIdentity::Security::kSecure:
      security_icon_->SetImage(ui::ImageModel::FromVectorIcon(
          vector_icons::kLockIcon, visual_style::kMutedText, kIconSize));
      security_icon_->SetVisible(true);
      break;
    case NavigationPageIdentity::Security::kWarning:
      security_icon_->SetImage(ui::ImageModel::FromVectorIcon(
          vector_icons::kWarningIcon, ui::kColorSysError, kIconSize));
      security_icon_->SetVisible(true);
      break;
    case NavigationPageIdentity::Security::kNone:
      security_icon_->SetVisible(false);
      break;
  }
}

void NavigationDomainPillView::UpdateAccessibleName() {
  std::u16string name = identity_.domain;
  if (identity_.security != NavigationPageIdentity::Security::kNone) {
    const bool german = UsesGerman();
    const std::u16string security =
        identity_.security == NavigationPageIdentity::Security::kSecure
            ? (german ? u"Sichere Verbindung" : u"Secure connection")
            : (german ? u"Nicht sicher" : u"Not secure");
    name = name.empty() ? security : name + u", " + security;
  }
  name = name.empty() ? reveal_accessible_name_
                      : name + u" – " + reveal_accessible_name_;
  GetViewAccessibility().SetName(name);
  SetTooltipText(name);
}

void NavigationDomainPillView::OnCopyPressed() {
  if (!copy_button_->GetVisible() || !copy_link_callback_) {
    return;
  }
  // The callback validates the active page, applies clean-link preferences,
  // protects OTR clipboard writes, and provides the success feedback.
  WakeUp();
  copy_link_callback_.Run();
}

void NavigationDomainPillView::ApplyMorph() {
  if (!seam_) {
    return;
  }
  // The badge and its contents fade; the idle dimming applies to it alone.
  const float badge = badge_opacity() * dim_factor();
  copy_button_->SetEnabled(badge > 0.35f);
  for (views::View* content :
       {static_cast<views::View*>(security_icon_.get()),
        static_cast<views::View*>(domain_label_.get()),
        static_cast<views::View*>(copy_button_.get())}) {
    content->layer()->SetOpacity(badge);
  }
  SchedulePaint();

  const double m = morph();
  seam_->layer()->SetOpacity(static_cast<float>(1.0 - m));
  gfx::Transform transform;
  // One motion from the seam into the row (#124): it stretches to the row's
  // width and moves to its centre line, and is gone when it gets there. Once
  // dissolved it returns to its own size.
  if (!reduced_motion_ && m > 0.0 && m < 1.0 && !morph_target_.IsEmpty()) {
    const gfx::PointF from = seam_->Shape().CenterPoint();
    gfx::RectF target = morph_target_;
    target.Offset(-seam_->x(), -seam_->y());
    const gfx::PointF to = target.CenterPoint();
    const float stretch = std::max(
        1.0f, target.width() / static_cast<float>(kDomainPillSeamWidth));
    transform.Translate(Lerp(from.x(), to.x(), m), Lerp(from.y(), to.y(), m));
    transform.Scale(Lerp(1.0f, stretch, m), 1.0f);
    transform.Translate(-from.x(), -from.y());
  }
  seam_->layer()->SetTransform(transform);
  seam_->SchedulePaint();
}

BEGIN_METADATA(NavigationDomainPillView)
END_METADATA

}  // namespace ahoi
