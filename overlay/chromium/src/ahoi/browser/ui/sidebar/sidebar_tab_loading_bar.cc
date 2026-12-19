// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"

#include <algorithm>

#include "ahoi/browser/ui/visual_style.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/time/time.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/paint_throbber.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/progress_bar.h"

namespace ahoi::sidebar {

namespace {

// Keep the native progress role and animation clock. Only the small area
// around the favicon repaints. A quick navigation never flashes a spinner.
class TabLoadingRing final : public views::ProgressBar {
  METADATA_HEADER(TabLoadingRing, views::ProgressBar)

 public:
  void VisibilityChanged(views::View*, bool visible) override {
    const bool animate = visible && GetVisible() &&
                         !gfx::Animation::PrefersReducedMotion();
    if (animate && GetValue() >= 0) {
      started_ = base::TimeTicks::Now();
    }
    SetValue(animate ? -1.0 : 0.0);
    // A stationary arc is still indeterminate. Never announce a percentage.
    GetViewAccessibility().RemoveValue();
  }

  void AddedToWidget() override {
    GetViewAccessibility().RemoveValue();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    constexpr float kStroke = 1.65f;
    if (GetValue() >= 0) {
      gfx::PaintThrobberSpinning(canvas, GetLocalBounds(), GetForegroundColor(),
                                 base::Milliseconds(160), kStroke);
      return;
    }
    const auto elapsed = base::TimeTicks::Now() - started_ -
                         base::Milliseconds(120);
    if (elapsed.is_negative()) {
      return;
    }
    gfx::PaintThrobberSpinningWithSweepEasedIn(
        canvas, GetLocalBounds(), GetForegroundColor(), elapsed, kStroke);
  }

 private:
  base::TimeTicks started_;
};

BEGIN_METADATA(TabLoadingRing)
END_METADATA

}  // namespace

std::unique_ptr<views::ProgressBar> CreateSidebarTabLoadingBar() {
  auto bar = std::make_unique<TabLoadingRing>();
  bar->SetForegroundColor(visual_style::kAccent);
  bar->SetCanProcessEventsWithinSubtree(false);
  bar->GetViewAccessibility().SetName(
      SidebarTabListText(u"Seite lädt", u"Page is loading"));
  bar->SetVisible(false);
  return bar;
}

void UpdateSidebarTabLoadingBar(views::ProgressBar* bar,
                                bool loading,
                                const gfx::Rect& icon_bounds) {
  if (!bar) {
    return;
  }
  // Runtime icons follow sidebar density. Saved pages use a 24 DIP slot
  // with tree indentation. Keep both centered without changing title bounds.
  if (!loading || icon_bounds.width() < 12 || icon_bounds.height() < 12) {
    bar->SetVisible(false);
    return;
  }
  const int diameter = std::min(28, icon_bounds.width() + 10);
  const gfx::Point center = icon_bounds.CenterPoint();
  bar->SetBounds(center.x() - diameter / 2, center.y() - diameter / 2,
                 diameter, diameter);
  bar->SetVisible(true);
}

std::u16string SidebarTabListText(std::u16string_view german,
                                  std::u16string_view english) {
  return std::u16string(
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? german
                                                                  : english);
}

}  // namespace ahoi::sidebar
