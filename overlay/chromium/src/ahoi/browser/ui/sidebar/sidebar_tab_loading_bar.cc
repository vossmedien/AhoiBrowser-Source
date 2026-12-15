// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"

#include <algorithm>

#include "ahoi/browser/ui/visual_style.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/progress_bar.h"

namespace ahoi::sidebar {

namespace {

constexpr int kLoadingBarHeight = 2;
// Inside the row's rounded surface, clear of its corner radius.
constexpr int kLoadingBarInset = visual_style::kSidebarTabRowHorizontalInset + 8;

}  // namespace

std::unique_ptr<views::ProgressBar> CreateSidebarTabLoadingBar() {
  auto bar = std::make_unique<views::ProgressBar>();
  bar->SetPreferredHeight(kLoadingBarHeight);
  bar->SetForegroundColor(visual_style::kAccent);
  bar->SetBackgroundColor(SK_ColorTRANSPARENT);
  bar->SetCanProcessEventsWithinSubtree(false);
  bar->GetViewAccessibility().SetName(
      SidebarTabListText(u"Seite lädt", u"Page is loading"));
  bar->SetVisible(false);
  return bar;
}

void UpdateSidebarTabLoadingBar(views::ProgressBar* bar,
                                bool loading,
                                const gfx::Rect& row_bounds) {
  if (!bar) {
    return;
  }
  if (bar->GetVisible() != loading) {
    bar->SetVisible(loading);
    // Indeterminate while moving; a still, full line for reduced motion.
    bar->SetValue(loading && !gfx::Animation::PrefersReducedMotion() ? -1.0
                                                                     : 1.0);
  }
  bar->SetBounds(kLoadingBarInset,
                 std::max(0, row_bounds.height() - kLoadingBarHeight - 3),
                 std::max(0, row_bounds.width() - 2 * kLoadingBarInset),
                 kLoadingBarHeight);
}

std::u16string SidebarTabListText(std::u16string_view german,
                                  std::u16string_view english) {
  return std::u16string(
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? german
                                                                  : english);
}

}  // namespace ahoi::sidebar
