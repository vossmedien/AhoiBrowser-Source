// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_NAVIGATION_DOMAIN_PILL_VIEW_H_
#define AHOI_BROWSER_UI_SHELL_NAVIGATION_DOMAIN_PILL_VIEW_H_

#include <optional>
#include <string>

#include "ahoi/browser/ui/appearance/appearance_policy.h"
#include "ahoi/browser/ui/shell/navigation_page_identity.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/color/color_id.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/masked_targeter_delegate.h"

namespace ui {
class Layer;
}  // namespace ui

namespace views {
class ImageButton;
class ImageView;
class Label;
}  // namespace views

namespace ahoi {

// A site change briefly shows the identity. Warnings stay legible at rest.
inline constexpr base::TimeDelta kDomainPillPeekDelay = base::Milliseconds(160);
inline constexpr base::TimeDelta kDomainPillIdleDelay = base::Seconds(4);
inline constexpr float kDomainPillRestingOpacity = 0.7f;
inline constexpr base::TimeDelta kDomainPillDimDuration =
    base::Milliseconds(300);
// The seam of light at the card's top edge (#108, board direction B
// "Lichtnaht"), the counterpart of the sidebar's light edge.
inline constexpr int kDomainPillSeamWidth = 112;
inline constexpr int kDomainPillSeamHeight = 3;
inline constexpr int kDomainPillTopInset = 4;
// The badge below it (#106 A): the page's lock or warning and its registrable
// domain on the row's glass, and the longest domain it shows.
inline constexpr int kDomainPillBadgeGap = 4;
inline constexpr int kDomainPillBadgeHeight = 26;
inline constexpr int kDomainPillMaxTextWidth = 240;
// Glow and shadow get a margin on the sides and below, inside the view, so
// nothing cuts them (#107). Only seam and badge take events.
inline constexpr int kDomainPillShadowMargin = 8;
inline constexpr int kDomainPillFrameHeight =
    kDomainPillTopInset + kDomainPillSeamHeight + kDomainPillBadgeGap;
inline constexpr int kDomainPillHoverHeight =
    kDomainPillFrameHeight + kDomainPillBadgeHeight;
inline constexpr int kDomainPillViewHeight =
    kDomainPillHoverHeight + kDomainPillShadowMargin;
// Shares of the row's 200 ms reveal (#123) on its ease-out: the seam has
// turned into the row by 0.6 (about 55 ms), the badge has faded by 0.75 (the
// first 80 ms). Hiding runs the mirrored curve, so the badge returns below
// 0.1 (its last 80 ms).
inline constexpr double kDomainPillMorphFadeEnd = 0.6;
inline constexpr double kDomainPillBadgeRevealFadeEnd = 0.75;
inline constexpr double kDomainPillBadgeHideFadeStart = 0.1;

// The collapsed form of the hidden navigation row: a seam of light at the top
// of the content card with the page's badge below it. The edge reveals the row,
// and the seam turns into it in one motion, without a stop on the way (#124):
// it stretches to the row's width and centre line, takes on the row's glass
// and dissolves in it while the badge fades out in the reveal's first 80 ms.
// Hiding runs the other way. A click focuses the address field. With reduced
// motion both only fade.
class NavigationDomainPillView final : public views::Button,
                                       public views::MaskedTargeterDelegate {
  METADATA_HEADER(NavigationDomainPillView, views::Button)

 public:
  // Runs the existing browser-owned safe link copy operation. The compact
  // pill never reads a URL or writes the clipboard itself.
  using CopyLinkCallback = base::RepeatingCallback<bool()>;

  // `entered_callback` runs when the pointer or focus arrives, and
  // `exited_callback` when the pointer leaves.
  NavigationDomainPillView(PressedCallback pressed_callback,
                           base::RepeatingClosure entered_callback,
                           base::RepeatingClosure exited_callback,
                           std::u16string reveal_accessible_name);
  NavigationDomainPillView(const NavigationDomainPillView&) = delete;
  NavigationDomainPillView& operator=(const NavigationDomainPillView&) =
      delete;
  ~NavigationDomainPillView() override;

  void SetIdentity(const NavigationPageIdentity& identity);
  const NavigationPageIdentity& identity() const { return identity_; }
  void SetCopyLinkCallback(CopyLinkCallback callback);

  // The navigation row's material: the badge's glass, and the seam's on its
  // way into the row.
  void SetMaterial(const appearance::SurfaceAppearance& appearance);

  // Where the row lies, in this view's coordinates: the end of the morph.
  void SetMorphTarget(const gfx::RectF& row_bounds);
  // `navigation_visibility` runs from 0 (row hidden, seam and badge shown)
  // to 1 (row shown); `revealing` tells which way it runs.
  void SetMorphProgress(double navigation_visibility,
                        bool reduced_motion,
                        bool revealing);
  // How far the seam has turned into the row: 0 at rest, 1 once dissolved.
  double morph() const;
  // The badge's opacity from the morph, before its idle dimming.
  float badge_opacity() const;
  // The badge's opacity on the curve of the current direction alone.
  float DirectionalBadgeOpacity() const;
  bool has_badge() const;
  // The seam's own layer: its fade and stretch.
  const ui::Layer* seam_layer() const;

  // Full opacity now, resting opacity after `kDomainPillIdleDelay`.
  void WakeUp();
  bool is_resting() const { return resting_; }
  float dim_factor() const;

  // From the pointer's arrival until it leaves or clicks, the pill keeps its
  // hit area while the row it revealed is shown, so the click that follows
  // the hover still reaches it. After the click the row gets its events.
  bool is_engaged() const { return engaged_; }
  void Disengage();
  void SetFrameHeight(int height);
  void UpdatePagePointer(const gfx::Point& point_in_host);

  views::ImageView* security_icon_for_testing() const {
    return security_icon_;
  }
  views::Label* domain_label_for_testing() const { return domain_label_; }
  views::ImageButton* copy_button_for_testing() const { return copy_button_; }

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void OnFocus() override;
  void OnThemeChanged() override;
  void StateChanged(ButtonState old_state) override;
  void AnimationProgressed(const gfx::Animation* animation) override;
  void OnPaintBackground(gfx::Canvas* canvas) override;

  // views::MaskedTargeterDelegate:
  bool GetHitTestMask(SkPath* mask) const override;

  // The seam at rest and the badge, in local coordinates.
  gfx::RectF SeamBounds() const;
  gfx::RectF BadgeBounds() const;

 private:
  class SeamView;

  void PeekFromFrame();
  bool HasBadgeFocus() const;
  void Rest();
  void ApplyIdentity();
  void UpdateSecurityIcon();
  void UpdateAccessibleName();
  void ApplyMorph();
  void OnCopyPressed();

  base::RepeatingClosure entered_callback_;
  base::RepeatingClosure exited_callback_;
  const std::u16string reveal_accessible_name_;
  NavigationPageIdentity identity_;
  raw_ptr<SeamView> seam_ = nullptr;
  raw_ptr<views::ImageView> security_icon_ = nullptr;
  raw_ptr<views::Label> domain_label_ = nullptr;
  raw_ptr<views::ImageButton> copy_button_ = nullptr;
  CopyLinkCallback copy_link_callback_;
  gfx::RectF morph_target_;
  double navigation_visibility_ = 0.0;
  bool reduced_motion_ = false;
  bool revealing_ = true;
  // Where a motion turned round while the badge was partly faded.
  struct Turn {
    double visibility = 0.0;
    float opacity = 1.0f;
  };
  std::optional<Turn> turn_;
  bool resting_ = false;
  bool engaged_ = false;
  int frame_height_ = 0;
  bool peeking_ = false;
  bool clearing_page_ = false;
  base::OneShotTimer peek_timer_;
  // The navigation row's material.
  ui::ColorId glass_color_ = ui::kColorSysSurface4;
  SkAlpha glass_alpha_ = 0xff;
  gfx::SlideAnimation dim_animation_{this};
  base::OneShotTimer idle_timer_;
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_NAVIGATION_DOMAIN_PILL_VIEW_H_
