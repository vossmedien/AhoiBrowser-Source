// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_support.h"

#include <algorithm>
#include <optional>
#include <string>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "cc/paint/paint_flags.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

bool CanDetachRuntimeSplitPaneOnSelfDrop(bool source_is_split,
                                         OpenTabDropPosition position) {
  // Only the ordinary before/after bands of the pane's own segment detach it.
  // Pane-directed zones stay inside the split and reorder/arrange it instead.
  return source_is_split && (position == OpenTabDropPosition::kBefore ||
                             position == OpenTabDropPosition::kAfter);
}

void WriteOpenTabDragPayload(ui::OSExchangeData* data,
                             std::optional<base::Uuid> saved_node_id,
                             int runtime_tab_handle,
                             const std::u16string& fallback_title) {
  if (saved_node_id.has_value()) {
    drag::WriteSavedSidebarTabDragPayload(data, *saved_node_id, fallback_title);
    return;
  }
  drag::WriteRuntimeSidebarTabDragPayload(data, runtime_tab_handle,
                                          fallback_title);
}

ui::ImageModel GetLiveTabFavicon(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  favicon::ContentFaviconDriver* driver =
      contents ? favicon::ContentFaviconDriver::FromWebContents(contents)
               : nullptr;
  return driver ? ui::ImageModel::FromImage(driver->GetFavicon())
                : ui::ImageModel();
}

ui::ImageModel GetLoadedTabFavicon(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  favicon::ContentFaviconDriver* driver =
      contents ? favicon::ContentFaviconDriver::FromWebContents(contents)
               : nullptr;
  return driver && driver->FaviconIsValid()
             ? ui::ImageModel::FromImage(driver->GetFavicon())
             : ui::ImageModel();
}

namespace internal {

void PaintSleepingTabStatus(gfx::Canvas* canvas,
                            const views::View& row,
                            const gfx::Rect& status_bounds) {
  const gfx::Point center = status_bounds.CenterPoint();
  cc::PaintFlags sleep_stroke;
  sleep_stroke.setAntiAlias(true);
  sleep_stroke.setColor(row.GetColorProvider()->GetColor(visual_style::kAccent));
  sleep_stroke.setStrokeWidth(1.4f);
  sleep_stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
  sleep_stroke.setStrokeJoin(cc::PaintFlags::kRound_Join);
  sleep_stroke.setStyle(cc::PaintFlags::kStroke_Style);
  SkPathBuilder moon;
  moon.moveTo(center.x() + 3.5f, center.y() - 5.5f);
  moon.cubicTo(center.x() - 3.5f, center.y() - 5.5f, center.x() - 4.5f,
               center.y() + 4.5f, center.x() + 3.5f, center.y() + 5.5f);
  moon.cubicTo(center.x() - 0.5f, center.y() + 3.5f, center.x() - 0.5f,
               center.y() - 3.5f, center.x() + 3.5f, center.y() - 5.5f);
  canvas->DrawPath(moon.detach(), sleep_stroke);
}

void PaintUnreadTabBadge(gfx::Canvas* canvas,
                         const views::View& row,
                         const gfx::Rect& status_bounds,
                         const std::u16string& text) {
  constexpr int kBadgeHeight = 16;
  constexpr int kBadgeTextInset = 5;
  constexpr int kBadgeTightTextInset = 2;
  const gfx::FontList font =
      gfx::FontList().DeriveWithSizeDelta(-2).DeriveWithWeight(
          gfx::Font::Weight::SEMIBOLD);
  const int text_width = gfx::GetStringWidth(text, font);
  // The slot borders the title or a media indicator, so "99+" tightens its
  // padding before it grows out of the slot.
  const int width = std::max(
      kBadgeHeight,
      std::min(text_width + 2 * kBadgeTextInset,
               std::max(status_bounds.width(),
                        text_width + 2 * kBadgeTightTextInset)));
  const int x = std::min(status_bounds.CenterPoint().x() - width / 2,
                         status_bounds.right() - width);
  const gfx::Rect badge(x, status_bounds.CenterPoint().y() - kBadgeHeight / 2,
                        width, kBadgeHeight);
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setStyle(cc::PaintFlags::kFill_Style);
  fill.setColor(row.GetColorProvider()->GetColor(visual_style::kAccent));
  canvas->DrawRoundRect(gfx::RectF(badge), kBadgeHeight / 2.0f, fill);
  canvas->DrawStringRectWithFlags(
      text, font, row.GetColorProvider()->GetColor(ui::kColorSysOnPrimary),
      badge, gfx::Canvas::TEXT_ALIGN_CENTER);
}

void PaintOpenTabFocusOutline(gfx::Canvas* canvas,
                              const views::View& row,
                              bool split_segment) {
  cc::PaintFlags ring;
  ring.setAntiAlias(true);
  ring.setColor(row.GetColorProvider()->GetColor(visual_style::kFocusRing));
  ring.setStrokeWidth(2.0f);
  ring.setStyle(cc::PaintFlags::kStroke_Style);
  const gfx::InsetsF surface_insets = gfx::InsetsF::VH(
      appearance::GetSidebarDensityMetricsForView(&row).row_vertical_inset,
      visual_style::kSidebarTabRowHorizontalInset);
  gfx::RectF outline(row.GetLocalBounds());
  if (split_segment && row.parent()) {
    // The split row clips its panes to the shared rounded surface; keep the
    // ring inside the part of that surface this pane covers.
    gfx::RectF group(row.parent()->GetContentsBounds());
    group.Inset(surface_insets);
    group.Offset(-row.GetMirroredX(), -row.y());
    outline.Intersect(group);
  } else {
    outline.Inset(surface_insets);
  }
  outline.Inset(1.0f);
  canvas->DrawRoundRect(outline, visual_style::kSidebarTabCornerRadius - 1.0f, ring);
}

bool IsNewTabPage(tabs::TabInterface* tab) {
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents) {
    return false;
  }
  GURL url = contents->GetVisibleURL();
  if (!url.is_valid() || url.is_empty()) {
    url = contents->GetLastCommittedURL();
  }
  return url == GURL(chrome::kChromeUINewTabURL);
}

std::u16string StableTabTitle(tabs::TabInterface* tab) {
  // A loading tab has no title yet; the menu string carries a mnemonic
  // ("Neuer &Tab") that must not show in the row.
  return !tab || tab->GetTitle().empty()
             ? gfx::RemoveAccelerator(l10n_util::GetStringUTF16(IDS_NEW_TAB))
             : tab->GetTitle();
}

void SetOpenTabAccessibility(views::View* row,
                            const std::u16string& title,
                            bool sleeping,
                            const std::u16string& status_text) {
  row->GetViewAccessibility().SetRole(ax::mojom::Role::kTab);
  std::u16string accessible_name = title;
  std::u16string tooltip;
  if (sleeping) {
    const std::u16string sleeping_text =
        l10n_util::GetStringUTF16(IDS_AHOI_TAB_SLEEPING_TOOLTIP);
    accessible_name += u" — ";
    accessible_name += sleeping_text;
    tooltip = sleeping_text;
  }
  if (!status_text.empty()) {
    accessible_name += u" — ";
    accessible_name += status_text;
    if (!tooltip.empty()) {
      tooltip += u" — ";
    }
    tooltip += status_text;
  }
  row->SetTooltipText(tooltip);
  row->GetViewAccessibility().SetName(accessible_name);
}

}  // namespace internal

void ClearOpenTabRowDropTargetPresentation(views::View* root,
                                           views::View* except) {
  if (!root) {
    return;
  }
  if (root != except) {
    internal::ClearOpenTabRowDropTargetPresentationForView(root);
  }
  // Known row cleanup changes paint/layout state only; it never mutates this
  // hierarchy, so traversing composite split containers remains stable.
  for (views::View* child : root->children()) {
    ClearOpenTabRowDropTargetPresentation(child, except);
  }
}

}  // namespace ahoi::sidebar
