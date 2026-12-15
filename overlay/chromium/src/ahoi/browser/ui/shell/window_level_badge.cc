// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/window_level_badge.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/shell/window_level.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/raw_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/label.h"
#include "ui/views/widget/widget.h"

namespace ahoi::window_level {
namespace {

// Inset from the content card's top right corner and the pill's own padding.
constexpr int kCardInset = 8;
constexpr int kHorizontalPadding = 8;
constexpr int kVerticalPadding = 2;
constexpr float kCornerRadius = 9.0f;

bool IsGermanUi() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

class WindowLevelBadge final : public views::Label {
  METADATA_HEADER(WindowLevelBadge, views::Label)

 public:
  WindowLevelBadge() : views::Label(WindowLevelBadgeLabel(IsGermanUi())) {
    GetViewAccessibility().SetName(WindowLevelBadgeTooltip(IsGermanUi()));
    SetBorder(views::CreateEmptyBorder(
        gfx::Insets::VH(kVerticalPadding, kHorizontalPadding)));
    SetBackground(views::CreateRoundedRectBackground(
        ui::kColorSysTonalContainer, kCornerRadius));
    SetAutoColorReadabilityEnabled(false);
    SetEnabledColor(ui::kColorSysOnTonalContainer);
    // It paints into the page overlay's transparent layer, where subpixel
    // text has no opaque pixels to blend with (and DCHECKs in Label).
    SetSubpixelRenderingEnabled(false);
    // A mark, not a control: it lies over the page, so clicks and hovers go
    // to the page below. The Window menu and Control+Command+A release it.
    SetCanProcessEventsWithinSubtree(false);
    // Hidden until its own widget floats.
    SetVisible(false);
    subscription_ = window_level::AddObserver(base::BindRepeating(
        &WindowLevelBadge::OnWindowLevelChanged, base::Unretained(this)));
  }
  WindowLevelBadge(const WindowLevelBadge&) = delete;
  WindowLevelBadge& operator=(const WindowLevelBadge&) = delete;
  ~WindowLevelBadge() override = default;

  // views::View:
  void AddedToWidget() override {
    views::Label::AddedToWidget();
    Refresh();
  }

 private:
  void OnWindowLevelChanged(views::Widget* widget) {
    if (widget && widget == GetTopLevel()) {
      Refresh();
    }
  }

  views::Widget* GetTopLevel() {
    views::Widget* widget = GetWidget();
    return widget ? widget->GetTopLevelWidget() : nullptr;
  }

  void Refresh() { SetVisible(IsAlwaysOnTop(GetTopLevel())); }

  base::CallbackListSubscription subscription_;
};

BEGIN_METADATA(WindowLevelBadge)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateWindowLevelBadge() {
  return std::make_unique<WindowLevelBadge>();
}

gfx::Rect WindowLevelBadgeBounds(const gfx::Rect& content_card_bounds,
                                 const views::View& badge) {
  const gfx::Size preferred = badge.GetPreferredSize();
  const int width =
      std::min(preferred.width(),
               std::max(0, content_card_bounds.width() - 2 * kCardInset));
  return gfx::Rect(content_card_bounds.right() - kCardInset - width,
                   content_card_bounds.y() + kCardInset, width,
                   preferred.height());
}

std::u16string WindowLevelBadgeLabel(bool german) {
  return german ? u"Im Vordergrund" : u"On top";
}

std::u16string WindowLevelBadgeTooltip(bool german) {
  return german ? u"Fenster bleibt im Vordergrund – lösen mit Control-Befehl-A"
                : u"Window stays on top – release with Control-Command-A";
}

}  // namespace ahoi::window_level
