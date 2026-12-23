// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_site_group_views.h"

#include <algorithm>
#include <array>
#include <utility>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_builders.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/i18n/rtl.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"

namespace ahoi::sidebar {
namespace {

constexpr auto kColors =
    std::to_array<std::pair<std::string_view, tab_groups::TabGroupColorId>>(
        {{"grey", tab_groups::TabGroupColorId::kGrey},
         {"blue", tab_groups::TabGroupColorId::kBlue},
         {"red", tab_groups::TabGroupColorId::kRed},
         {"yellow", tab_groups::TabGroupColorId::kYellow},
         {"green", tab_groups::TabGroupColorId::kGreen},
         {"pink", tab_groups::TabGroupColorId::kPink},
         {"purple", tab_groups::TabGroupColorId::kPurple},
         {"cyan", tab_groups::TabGroupColorId::kCyan},
         {"orange", tab_groups::TabGroupColorId::kOrange}});

constexpr int kGap = 6;
constexpr int kArrowSize = 14;
constexpr int kEndHeight = 13;
constexpr SkAlpha kLineAlpha = 0x66;

gfx::FontList NameFont() {
  return gfx::FontList().Derive(-1, gfx::Font::NORMAL,
                                gfx::Font::Weight::SEMIBOLD);
}

void PaintLine(gfx::Canvas* canvas, const gfx::Rect& bounds, SkColor color) {
  // One physical pixel, on a pixel row.
  const float scale = std::max(canvas->image_scale(), 1.0f);
  cc::PaintFlags flags;
  flags.setColor(color);
  canvas->DrawRect(
      gfx::RectF(bounds.x(),
                 std::floor(bounds.CenterPoint().y() * scale) / scale,
                 bounds.width(), 1.0f / scale),
      flags);
}

}  // namespace

tab_groups::TabGroupColorId SiteGroupColorId(std::string_view name) {
  const auto entry = std::ranges::find(
      kColors, name, [](const auto& color) { return color.first; });
  return entry == kColors.end() ? tab_groups::TabGroupColorId::kGrey
                                : entry->second;
}

std::string_view SiteGroupColorName(tab_groups::TabGroupColorId color) {
  const auto entry = std::ranges::find(
      kColors, color, [](const auto& entry) { return entry.second; });
  return entry == kColors.end() ? "grey" : entry->first;
}

SkColor SiteGroupColor(const ui::ColorProvider& colors,
                       std::string_view name,
                       SkColor neutral) {
  if (SiteGroupColorId(name) == tab_groups::TabGroupColorId::kGrey) {
    return neutral;
  }
  return color_utils::BlendForMinContrast(
             colors.GetColor(
                 GetTabGroupTabStripColorId(SiteGroupColorId(name), true)),
             colors.GetColor(visual_style::kChromeSurface))
      .color;
}

SidebarSiteGroupHeader::SidebarSiteGroupHeader(PressedCallback toggle,
                                               std::string key,
                                               std::u16string name,
                                               std::string color,
                                               size_t tab_count,
                                               bool collapsed)
    : views::Button(std::move(toggle)),
      key_(std::move(key)),
      name_(std::move(name)),
      color_(std::move(color)),
      tab_count_(tab_count),
      collapsed_(collapsed) {
  SetFocusBehavior(FocusBehavior::ALWAYS);
  views::InstallRoundRectHighlightPathGenerator(
      this, gfx::Insets::VH(0, visual_style::kSidebarTabRowHorizontalInset),
      visual_style::kRowCornerRadius);
  views::FocusRing::Get(this)->SetColorId(visual_style::kFocusRing);
  SetHasInkDropActionOnClick(false);
  SetShowInkDropWhenHotTracked(false);
  SetTooltipText(name_);
  const std::u16string count = base::NumberToString16(tab_count_);
  GetViewAccessibility().SetName(base::StrCat(
      {name_, SidebarMenuText(u", Gruppe, ", u", group, "), count,
       tab_count_ == 1 ? u" Tab" : SidebarMenuText(u" Tabs", u" tabs")}));
  GetViewAccessibility().SetRole(ax::mojom::Role::kDisclosureTriangle);
  UpdateAccessibleState();
}

SidebarSiteGroupHeader::~SidebarSiteGroupHeader() = default;

void SidebarSiteGroupHeader::SetCollapsed(bool collapsed) {
  if (collapsed_ == collapsed) {
    return;
  }
  collapsed_ = collapsed;
  UpdateAccessibleState();
  SchedulePaint();
}

void SidebarSiteGroupHeader::UpdateAccessibleState() {
  if (collapsed_) {
    GetViewAccessibility().SetIsCollapsed();
  } else {
    GetViewAccessibility().SetIsExpanded();
  }
}

gfx::Size SidebarSiteGroupHeader::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return {
      0,
      appearance::GetSidebarDensityMetricsForView(this).section_divider_height};
}

bool SidebarSiteGroupHeader::OnKeyPressed(const ui::KeyEvent& event) {
  if (event.key_code() == ui::VKEY_RETURN) {
    // macOS does not map Return to a focused control's click.
    NotifyClick(event);
    return true;
  }
  return views::Button::OnKeyPressed(event);
}

void SidebarSiteGroupHeader::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  SchedulePaint();
}

void SidebarSiteGroupHeader::OnThemeChanged() {
  views::Button::OnThemeChanged();
  SchedulePaint();
}

void SidebarSiteGroupHeader::PaintButtonContents(gfx::Canvas* canvas) {
  const ui::ColorProvider* const colors = GetColorProvider();
  const bool emphasized =
      GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  const SkColor muted = colors->GetColor(visual_style::kMutedText);
  const SkColor text = colors->GetColor(visual_style::kText);
  const bool high_contrast = appearance::GetSidebarHighContrastForView(this);
  const SkColor color =
      high_contrast ? text : SiteGroupColor(*colors, color_, muted);

  const int right = width() - visual_style::kSidebarTabStatusInset;
  const gfx::FontList font = NameFont();
  const gfx::FontList count_font = gfx::FontList().DeriveWithSizeDelta(-1);
  const std::u16string count = base::NumberToString16(tab_count_);
  const int count_width = gfx::GetStringWidth(count, count_font);
  int x = visual_style::kSidebarNewTabRowLeadingInset;
  const int name_room =
      std::max(0, right - x - 2 * kGap - count_width - kArrowSize);
  const std::u16string name =
      gfx::ElideText(name_, font, name_room, gfx::ELIDE_TAIL);
  // The sidebar is translucent, so text uses greyscale antialiasing (#91).
  const auto draw_text = [&](const std::u16string& value,
                             const gfx::FontList& value_font,
                             SkColor value_color, int value_width) {
    canvas->DrawStringRectWithFlags(
        value, value_font, value_color,
        GetMirroredRect(gfx::Rect(x, 0, value_width, height())),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    x += value_width + kGap;
  };
  draw_text(name, font,
            emphasized && !high_contrast
                ? color_utils::AlphaBlend(text, color, 0.35f)
                : color,
            std::min(name_room, gfx::GetStringWidth(name, font)));
  draw_text(count, count_font, muted, count_width);

  {
    const gfx::Rect arrow =
        GetMirroredRect(gfx::Rect(x, 0, kArrowSize, height()));
    const gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(arrow.CenterPoint().OffsetFromOrigin());
    if (collapsed_) {
      canvas->sk_canvas()->rotate(base::i18n::IsRTL() ? 90 : -90);
    }
    canvas->Translate({-kArrowSize / 2, -kArrowSize / 2});
    gfx::PaintVectorIcon(canvas, vector_icons::kKeyboardArrowDownIcon,
                         kArrowSize, emphasized || HasFocus() ? text : muted);
    x += kArrowSize + kGap;
  }
  if (x < right) {
    PaintLine(canvas, GetMirroredRect(gfx::Rect(x, 0, right - x, height())),
              high_contrast ? color : SkColorSetA(color, kLineAlpha));
  }
}

BEGIN_METADATA(SidebarSiteGroupHeader)
END_METADATA

SidebarSiteGroupEnd::SidebarSiteGroupEnd() {
  SetCanProcessEventsWithinSubtree(false);
  GetViewAccessibility().SetIsIgnored(true);
}

SidebarSiteGroupEnd::~SidebarSiteGroupEnd() = default;

gfx::Size SidebarSiteGroupEnd::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return {0, kEndHeight};
}

void SidebarSiteGroupEnd::OnPaint(gfx::Canvas* canvas) {
  views::View::OnPaint(canvas);
  gfx::Rect bounds = GetLocalBounds();
  bounds.Inset(gfx::Insets::TLBR(0, visual_style::kSidebarNewTabRowLeadingInset,
                                 0, visual_style::kSidebarTabStatusInset));
  PaintLine(
      canvas, GetMirroredRect(bounds),
      SkColorSetA(GetColorProvider()->GetColor(visual_style::kText), 0x26));
}

BEGIN_METADATA(SidebarSiteGroupEnd)
END_METADATA

}  // namespace ahoi::sidebar
