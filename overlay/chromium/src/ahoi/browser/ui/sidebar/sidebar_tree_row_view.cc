// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"

#include <algorithm>
#include <memory>
#include <string_view>
#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/i18n/break_iterator.h"
#include "base/i18n/char_iterator.h"
#include "base/numerics/safe_conversions.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "third_party/icu/source/common/unicode/uchar.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/pathops/SkPathOps.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/skia_util.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"

namespace ahoi::sidebar {

namespace {

constexpr int kFolderEmblemSize = 12;
constexpr float kDropStrokeWidth = 2.0f;
constexpr float kSplitPreviewInset = 2.0f;
constexpr float kSplitGlyphWidth = 14.0f;
constexpr float kSplitGlyphHeight = 11.0f;
constexpr float kSelectedDotRadius = 3.0f;

cc::PaintFlags FillFlags(SkColor color) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  flags.setStyle(cc::PaintFlags::kFill_Style);
  return flags;
}

cc::PaintFlags StrokeFlags(SkColor color, float width) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  flags.setStrokeWidth(width);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  return flags;
}

const gfx::VectorIcon* FolderEmblem(std::u16string_view id) {
  if (id == u"star") {
    return &vector_icons::kStarFilledIcon;
  }
  if (id == u"code") {
    return &vector_icons::kCodeIcon;
  }
  if (id == u"lock") {
    return &vector_icons::kLockIcon;
  }
  if (id == u"archive") {
    return &vector_icons::kDatabaseIcon;
  }
  if (id == u"moon") {
    // Keep the identity shown by the existing Personal group icon picker.
    return &vector_icons::kAccountCircleIcon;
  }
  return nullptr;
}

bool IsSingleFolderGlyph(std::u16string_view text) {
  // A custom emoji/monogram is one printable grapheme, never a raw imported
  // asset name. Bound both shaping work and stored presentation data.
  if (text.empty() || text.size() > 32 ||
      !u_isprint(base::i18n::UTF16CharIterator(text).get())) {
    return false;
  }
  base::i18n::BreakIterator glyph(text,
                                  base::i18n::BreakIterator::BREAK_CHARACTER);
  return glyph.Init() && glyph.Advance() && glyph.pos() == text.size();
}

}  // namespace

SidebarTreeRowView::SidebarTreeRowView(SidebarTreeView* owner,
                                       std::u16string split_with_prefix)
    : owner_(owner), split_with_prefix_(std::move(split_with_prefix)) {
  CHECK(owner_);
  CHECK(!split_with_prefix_.empty());
  set_context_menu_controller(owner_);
  SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  SetNotifyEnterExitOnChild(true);

  title_label_ = AddChildView(std::make_unique<SidebarTabTitleLabel>());
  title_label_->SetEnabledColor(visual_style::kText);

  editor_ = AddChildView(std::make_unique<views::Textfield>());
  editor_->SetController(this);
  editor_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_RENAME));
  editor_->SetHorizontalAlignment(gfx::ALIGN_TO_HEAD);
  editor_->SetVisible(false);
  ConfigureRenameEditor();

  GetViewAccessibility().SetRole(ax::mojom::Role::kTreeItem);
}

SidebarTreeRowView::~SidebarTreeRowView() {
  set_context_menu_controller(nullptr);
}

void SidebarTreeRowView::Bind(size_t row_index,
                              const SidebarTreeViewModel::Row& row,
                              const tab_tree::TreeNode& node,
                              bool selected,
                              size_t split_segment_index,
                              size_t split_segment_count,
                              ui::ImageModel page_icon,
                              ui::ImageModel media_indicator,
                              std::u16string status_text,
                              std::vector<gfx::ImageSkia> drag_thumbnails,
                              bool running,
                              bool sleeping,
                              bool bookmarked) {
  CHECK_EQ(row.node_id, node.id);
  CHECK_GT(split_segment_count, 0u);
  CHECK_LT(split_segment_index, split_segment_count);
  const bool same_node = node_id_ == row.node_id;
  const bool title_changed = !same_node || title_ != node.title;
  const bool media_presence_changed =
      media_indicator_.IsEmpty() != media_indicator.IsEmpty();
  const bool folder_navigation_result =
      node.type == tab_tree::TreeNodeType::kFolder &&
      owner_->IsSearchProjectionActiveForRow();
  const bool folder_navigation_changed =
      same_node && folder_navigation_result_ != folder_navigation_result;
  // Density sets the icon size, row inset and title font even when a split
  // row keeps its height; its row height identifies the active density.
  const int density_row_height =
      appearance::GetSidebarDensityMetricsForView(this).row_height;
  const bool layout_changed =
      !same_node || depth_ != row.depth || type_ != row.type ||
      split_segment_index_ != split_segment_index ||
      split_segment_count_ != split_segment_count || title_changed ||
      media_presence_changed || folder_navigation_changed ||
      density_row_height != painted_density_row_height_;
  const bool row_bookmarked =
      bookmarked && row.type == tab_tree::TreeNodeType::kSavedPage;
  // Owner state OnPaintBackground() reads; Bind() was its repaint trigger.
  const bool search_match = owner_->IsExactSearchMatchForRow(row.node_id);
  const bool focus_ring = selected && owner_->HasFocus();
  // #138: hovering any row re-synchronizes every visible row (favicons,
  // thumbnails, previews). Repaint only rows whose painted state changed, so
  // the titles of all other rows stay untouched.
  const bool paint_changed =
      layout_changed || search_match != painted_search_match_ ||
      focus_ring != painted_focus_ring_ || folder_icon_id_ != node.icon ||
      accent_argb_ != node.accent_argb || page_icon_ != page_icon ||
      media_indicator_ != media_indicator || expanded_ != row.expanded ||
      selected_ != selected || running_ != running || sleeping_ != sleeping ||
      bookmarked_ != row_bookmarked;
  row_index_ = row_index;
  node_id_ = row.node_id;
  depth_ = row.depth;
  position_in_parent_ = row.position_in_parent;
  sibling_count_ = row.sibling_count;
  type_ = row.type;
  title_ = node.title;
  if (!same_node || folder_icon_id_ != node.icon) {
    folder_icon_id_ = node.icon;
    folder_emblem_ = ui::ImageModel();
    folder_glyph_.clear();
    if (const auto* emblem = FolderEmblem(folder_icon_id_)) {
      folder_emblem_ = ui::ImageModel::FromVectorIcon(
          *emblem, visual_style::kText, kFolderEmblemSize);
    } else if (IsSingleFolderGlyph(folder_icon_id_)) {
      folder_glyph_ = folder_icon_id_;
    }
  }
  accent_argb_ = node.accent_argb;
  page_icon_ = std::move(page_icon);
  media_indicator_ = std::move(media_indicator);
  status_text_ = std::move(status_text);
  drag_thumbnails_ = std::move(drag_thumbnails);
  expanded_ = row.expanded;
  folder_navigation_result_ = folder_navigation_result;
  selected_ = selected;
  running_ = running;
  sleeping_ = sleeping;
  bookmarked_ = row_bookmarked;
  split_segment_index_ = split_segment_index;
  split_segment_count_ = split_segment_count;
  if (title_changed && !is_editing_) {
    title_label_->SetText(
        split_drop_target_ ? split_with_prefix_ + u" " + title_ : title_);
    editor_->SetText(title_);
  }
  UpdateTabListLoading();
  UpdateAccessibility();
  // Bind() runs from SidebarTreeView::Layout(). Re-invalidating an unchanged
  // recycled row here recursively schedules another full BrowserView layout.
  // Besides wasting a frame for every materialized row, a continuously
  // loading page could keep the browser and GPU in a permanent repaint loop.
  // Only geometry-affecting changes need another child layout pass.
  if (layout_changed) {
    InvalidateLayout();
  }
  painted_density_row_height_ = density_row_height;
  painted_search_match_ = search_match;
  painted_focus_ring_ = focus_ring;
  if (paint_changed) {
    SchedulePaint();
  }
}

void SidebarTreeRowView::Unbind() {
  SetExiting(false);
  if (hovered_ && is_bound()) {
    owner_->OnRowHoverChanged(this, false);
  }
  StopEditing(/*restore_model_title=*/true);
  // A row can be recycled while its source drag tears down a split
  // projection. Reset child visibility explicitly; merely clearing
  // `dragging_` would otherwise leave the next bound title hidden.
  title_label_->SetVisible(true);
  editor_->SetVisible(false);
  node_id_ = base::Uuid();
  UpdateTabListLoading();
  title_.clear();
  folder_icon_id_.clear();
  folder_emblem_ = ui::ImageModel();
  folder_glyph_.clear();
  accent_argb_.reset();
  drop_position_.reset();
  split_drop_target_ = false;
  selected_ = false;
  multi_selected_ = false;
  hovered_ = false;
  running_ = false;
  sleeping_ = false;
  bookmarked_ = false;
  folder_navigation_result_ = false;
  page_icon_ = ui::ImageModel();
  media_indicator_ = ui::ImageModel();
  status_text_.clear();
  drag_thumbnails_.clear();
  dragging_ = false;
  pressed_disclosure_ = false;
  pressed_trailing_action_ = false;
  split_segment_index_ = 0;
  split_segment_count_ = 1;
  split_group_bounds_.reset();
  SetClipPath(SkPath());
  GetViewAccessibility().SetIsInvisible(true);
}

void SidebarTreeRowView::SetExiting(bool exiting) {
  if (exiting_ == exiting) {
    return;
  }
  exiting_ = exiting;
  if (exiting) {
    StopEditing(/*restore_model_title=*/true);
    if (hovered_) {
      owner_->OnRowHoverChanged(this, false);
    }
    hovered_ = false;
    pressed_disclosure_ = false;
    pressed_trailing_action_ = false;
    selected_ = false;
    multi_selected_ = false;
  }
  SetCanProcessEventsWithinSubtree(!exiting);
  SetFocusBehavior(exiting ? FocusBehavior::NEVER
                           : FocusBehavior::ACCESSIBLE_ONLY);
  GetViewAccessibility().SetIsLeaf(exiting);
  GetViewAccessibility().SetIsInvisible(exiting);
  SchedulePaint();
}

bool SidebarTreeRowView::title_visible_for_testing() const {
  return title_label_->GetVisible();
}

bool SidebarTreeRowView::disclosure_visible_for_testing() const {
  return !DisclosureBounds().IsEmpty();
}

gfx::Rect SidebarTreeRowView::title_bounds_for_testing() const {
  return GetMirroredRect(TitleBounds());
}

gfx::Rect SidebarTreeRowView::title_paint_bounds_for_testing() const {
  return title_label_->bounds();
}

gfx::Rect SidebarTreeRowView::title_paint_clip_bounds_for_testing() const {
  return title_label_->paint_clip_bounds_for_testing();
}

void SidebarTreeRowView::SetDropPosition(
    std::optional<SidebarTreeController::DropPosition> position) {
  if (drop_position_ == position) {
    return;
  }
  drop_position_ = position;
  SchedulePaint();
}

void SidebarTreeRowView::SetSplitDropTarget(bool split_drop_target) {
  if (split_drop_target_ == split_drop_target) {
    return;
  }
  split_drop_target_ = split_drop_target;
  title_label_->SetText(split_drop_target_ ? split_with_prefix_ + u" " + title_
                                           : title_);
  UpdateAccessibility();
  // Native AppKit drags run a nested event loop. A deferred Views layout is not
  // guaranteed to run before the next paint in that loop, so updating only the
  // split background could briefly leave the old full-width title above the
  // newly painted divider. Apply the pane-safe bounds synchronously as part of
  // the state transition; Layout() remains the source of truth for later size
  // changes.
  UpdateTitleBounds();
  InvalidateLayout();
  SchedulePaint();
}

void SidebarTreeRowView::SetSplitGroupClipBounds(
    std::optional<gfx::Rect> group_bounds) {
  if (split_group_bounds_ == group_bounds) {
    return;
  }
  split_group_bounds_ = std::move(group_bounds);
  if (!split_group_bounds_.has_value()) {
    SetClipPath(SkPath());
    SchedulePaint();
    return;
  }
  UpdateSplitGroupClipPath();
  SchedulePaint();
}

void SidebarTreeRowView::UpdateSplitGroupClipPath() {
  if (!split_group_bounds_.has_value()) {
    return;
  }
  gfx::RectF local_clip(*split_group_bounds_);
  local_clip.Offset(-x(), -y());
  local_clip.Inset(
      gfx::InsetsF::VH(appearance::GetSidebarDensityMetricsForView(this)
                             .row_vertical_inset,
                       visual_style::kSidebarTabRowHorizontalInset));
  SkPathBuilder clip_builder;
  clip_builder.addRRect(SkRRect::MakeRectXY(gfx::RectFToSkRect(local_clip),
                                            visual_style::kRowCornerRadius,
                                            visual_style::kRowCornerRadius));
  // A shared split bubble can extend beyond this segment. During a fold its
  // changing row height must still clip all glyphs/children to that row, rather
  // than allowing the explicit group path to replace View's ordinary bounds
  // clip and paint over neighbouring rows.
  const SkPath row_clip = SkPath::Rect(gfx::RectToSkRect(GetLocalBounds()));
  SetClipPath(Op(clip_builder.detach(), row_clip, kIntersect_SkPathOp)
                  .value_or(row_clip));
}

gfx::ImageSkia SidebarTreeRowView::GetDragImage() {
  CHECK(is_bound());
  const ui::ColorProvider* const colors = GetColorProvider();
  gfx::ImageSkia favicon;
  // Vector and generator ImageModels require a ColorProvider. A native drag
  // can cross the Views lifecycle boundary before the row is attached to a
  // widget, so rasterize only provider-independent bitmap models in that
  // state. The drag card paints its own neutral fallback icon otherwise.
  if (!page_icon_.IsEmpty() && (colors || page_icon_.IsImage())) {
    favicon = page_icon_.Rasterize(colors);
  }
  std::vector<gfx::ImageSkia> live_thumbnails =
      owner_->GetSavedPageDragThumbnailsForNode(node_id_);
  if (live_thumbnails.empty()) {
    live_thumbnails = drag_thumbnails_;
  }
  return CreateSidebarDragImage(GetWidget(), colors, favicon, title_,
                                live_thumbnails);
}

void SidebarTreeRowView::SetIsDragging(bool dragging) {
  if (dragging_ == dragging) {
    return;
  }
  dragging_ = dragging;
  title_label_->SetVisible(!dragging_ && !is_editing_);
  SchedulePaint();
}

void SidebarTreeRowView::StartEditing() {
  if (!is_bound() || is_editing_) {
    return;
  }
  is_editing_ = true;
  editor_->SetText(title_);
  editor_->SetVisible(true);
  title_label_->SetVisible(false);
  editor_->SelectAll(/*reversed=*/false);
  editor_->RequestFocus();
}

void SidebarTreeRowView::StopEditing(bool restore_model_title) {
  if (!is_editing_) {
    return;
  }
  is_editing_ = false;
  if (restore_model_title) {
    editor_->SetText(title_);
  }
  title_label_->SetText(title_);
  editor_->SetVisible(false);
  title_label_->SetVisible(!dragging_);
}

std::u16string SidebarTreeRowView::editor_text_for_testing() const {
  return std::u16string(editor_->GetText());
}

void SidebarTreeRowView::Layout(PassKey) {
  UpdateTitleBounds();
  UpdateTabListLoading();
}

void SidebarTreeRowView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  views::View::OnBoundsChanged(previous_bounds);
  UpdateSplitGroupClipPath();
}

void SidebarTreeRowView::UpdateTitleBounds() {
  appearance::ApplySidebarDensityFont(title_label_);
  appearance::ApplySidebarDensityFont(editor_);
  const gfx::Rect title_bounds = GetMirroredRect(TitleBounds());
  gfx::Rect title_pane_bounds = GetLocalBounds();
  const bool has_split_separator =
      split_segment_count_ > 1 || split_drop_target_;
  if (split_drop_target_) {
    // The incoming pane occupies the logical trailing half. GetMirroredRect()
    // has already projected the title to the leading side for RTL as well, so
    // intersect against that exact physical half before painting.
    title_pane_bounds =
        GetMirroredRect(gfx::Rect(0, 0, std::max(0, width() / 2), height()));
  }
  title_label_->SetDividerSafeBounds(title_bounds, title_pane_bounds,
                                     has_split_separator);
  editor_->SetBoundsRect(title_label_->bounds());
}

void SidebarTreeRowView::OnPaintBackground(gfx::Canvas* canvas) {
  const ui::ColorProvider* colors = GetColorProvider();
  gfx::RectF background(GetLocalBounds());
  background.Inset(gfx::InsetsF::VH(
      appearance::GetSidebarDensityMetricsForView(this)
                             .row_vertical_inset,
      split_segment_count_ > 1 ? visual_style::kSidebarSplitPaneHorizontalInset
                               : visual_style::kSidebarTabRowHorizontalInset));

  std::optional<ui::ColorId> surface_color;
  if (dragging_) {
    surface_color = visual_style::kHoverSurface;
  } else if (split_drop_target_) {
    // The whole row reads as the future split group; the incoming trailing
    // half is tinted separately below.
    surface_color = visual_style::kHoverSurface;
  } else if (drop_position_ == SidebarTreeController::DropPosition::kInside) {
    surface_color = visual_style::kDropTargetSurface;
  } else if (multi_selected_) {
    surface_color = visual_style::kDropTargetSurface;
  } else if (selected_) {
    surface_color = visual_style::kSelectedSurface;
  } else if (is_bound() && owner_->IsExactSearchMatchForRow(node_id_)) {
    // Keep hierarchy context quiet while making the actual query hits
    // scannable. Selection and hover still take precedence above/below.
    surface_color = visual_style::kHoverSurface;
  } else if (hovered_) {
    surface_color = visual_style::kHoverSurface;
  }
  if (surface_color.has_value()) {
    if (split_segment_count_ > 1 && split_group_bounds_.has_value() &&
        !split_drop_target_) {
      // The parent paints one shared rounded group. Segment state is a calm,
      // flat cell clipped to that group instead of another rounded button.
      gfx::RectF split_surface(GetLocalBounds());
      const gfx::Rect& group = *split_group_bounds_;
      split_surface.Inset(gfx::InsetsF::TLBR(
          y() == group.y() ? 1.0f : 0.0f, x() == group.x() ? 1.0f : 0.0f,
          bounds().bottom() == group.bottom() ? 1.0f : 0.0f,
          bounds().right() == group.right() ? 1.0f : 0.0f));
      canvas->DrawRect(split_surface,
                       FillFlags(colors->GetColor(*surface_color)));
    } else {
      canvas->DrawRoundRect(background, visual_style::kRowCornerRadius,
                            FillFlags(colors->GetColor(*surface_color)));
    }
  }

  // Before/after is painted once by the tree's insertion marker (#99); the
  // row itself stays unchanged so the indicator never doubles.
  if (split_drop_target_) {
    // Preview of the incoming pane: the logical trailing half of the row.
    gfx::RectF pane(GetMirroredRect(
        gfx::Rect(width() / 2, 0, width() - width() / 2, height())));
    pane.Intersect(background);
    pane.Inset(gfx::InsetsF::VH(0.0f, kSplitPreviewInset));
    canvas->DrawRoundRect(
        pane,
        std::max(0.0f, visual_style::kRowCornerRadius - kSplitPreviewInset),
        FillFlags(colors->GetColor(visual_style::kDropTargetSurface)));
  } else if (drop_position_ == SidebarTreeController::DropPosition::kInside) {
    gfx::RectF outline = background;
    outline.Inset(kDropStrokeWidth / 2.0f);
    canvas->DrawRoundRect(
        outline, visual_style::kRowCornerRadius - kDropStrokeWidth / 2.0f,
        StrokeFlags(colors->GetColor(visual_style::kAccent), kDropStrokeWidth));
  }

  if (!multi_selected_ && selected_ && owner_->HasFocus()) {
    if (split_segment_count_ > 1) {
      // A focused split segment is its part of the shared, clipped group.
      gfx::RectF focus(GetLocalBounds());
      if (split_group_bounds_.has_value()) {
        gfx::RectF group(*split_group_bounds_);
        group.Offset(-x(), -y());
        group.Inset(gfx::InsetsF::VH(
            appearance::GetSidebarDensityMetricsForView(this)
                .row_vertical_inset,
            visual_style::kSidebarTabRowHorizontalInset));
        focus.Intersect(group);
      }
      focus.Inset(1.0f);
      canvas->DrawRoundRect(
          focus, visual_style::kRowCornerRadius - 1.0f,
          StrokeFlags(colors->GetColor(visual_style::kFocusRing), 2.0f));
    } else {
      gfx::RectF focus = background;
      focus.Inset(1.0f);
      canvas->DrawRoundRect(
          focus, visual_style::kRowCornerRadius - 1.0f,
          StrokeFlags(colors->GetColor(visual_style::kFocusRing), 1.0f));
    }
  }
}

void SidebarTreeRowView::OnPaint(gfx::Canvas* canvas) {
  const auto density = appearance::GetSidebarDensityMetricsForView(this);
  const int kIconSize = 18 + density.icon_size_delta;
  views::View::OnPaint(canvas);
  if (dragging_) {
    return;
  }
  if (multi_selected_ && ShouldShowTrailingAction()) {
    PaintSidebarMultiSelection(canvas, GetColorProvider(), GetLocalBounds(),
                               gfx::Rect());
  }
  const bool paint_trailing_state = ShouldPaintTrailingState();
  const SkColor icon_color = GetColorProvider()->GetColor(
      selected_ ? visual_style::kText : visual_style::kMutedText);

  if (is_folder()) {
    const gfx::Rect icon_bounds = GetMirroredRect(IconBounds());
    const SkColor folder_color = accent_argb_.has_value()
                                     ? static_cast<SkColor>(*accent_argb_)
                                     : icon_color;
    const gfx::ImageSkia folder = gfx::CreateVectorIcon(
        uses_open_folder_icon() ? vector_icons::kFolderOpenIcon
                                : vector_icons::kFolderFlippableIcon,
        kIconSize, folder_color);
    canvas->DrawImageInt(folder, icon_bounds.CenterPoint().x() - kIconSize / 2,
                         icon_bounds.CenterPoint().y() - kIconSize / 2);
    if (!folder_emblem_.IsEmpty() || !folder_glyph_.empty()) {
      // Keep the expansion silhouette and the custom identity simultaneously
      // visible. The badge remains inside the fixed icon slot in both states.
      const gfx::Rect emblem_bounds(icon_bounds.right() - kFolderEmblemSize,
                                    icon_bounds.bottom() - kFolderEmblemSize,
                                    kFolderEmblemSize, kFolderEmblemSize);
      canvas->DrawRoundRect(gfx::RectF(emblem_bounds), 3.0f,
                            FillFlags(GetColorProvider()->GetColor(
                                visual_style::kRaisedSurface)));
      if (!folder_emblem_.IsEmpty()) {
        canvas->DrawImageInt(folder_emblem_.Rasterize(GetColorProvider()),
                             emblem_bounds.x(), emblem_bounds.y());
      } else {
        const gfx::FontList glyph_font =
            title_label_->font_list().DeriveWithSizeDelta(
                kFolderEmblemSize - title_label_->font_list().GetFontSize());
        canvas->DrawStringRectWithFlags(folder_glyph_, glyph_font, icon_color,
                                        emblem_bounds,
                                        gfx::Canvas::TEXT_ALIGN_CENTER);
      }
    }

  } else {
    const gfx::Rect icon_bounds = GetMirroredRect(IconBounds());
    const gfx::ImageSkia favicon = page_icon_.Rasterize(GetColorProvider());
    if (!favicon.isNull()) {
      const int image_width = std::max(1, std::min(18, favicon.width()) +
                                          density.icon_size_delta);
      const int image_height = std::max(1, std::min(18, favicon.height()) +
                                           density.icon_size_delta);
      canvas->DrawImageInt(favicon, 0, 0, favicon.width(), favicon.height(),
                           icon_bounds.CenterPoint().x() - image_width / 2,
                           icon_bounds.CenterPoint().y() - image_height / 2,
                           image_width, image_height, true);
    } else {
      const gfx::ImageSkia globe =
          gfx::CreateVectorIcon(vector_icons::kGlobeIcon, 16, icon_color);
      canvas->DrawImageInt(globe, icon_bounds.CenterPoint().x() - 8,
                           icon_bounds.CenterPoint().y() - 8);
    }
    if (bookmarked_) {
      // A passive badge stays inside the existing favicon slot. It never
      // competes with the media/origin state or the hover-only close action.
      const gfx::Rect badge(icon_bounds.right() - 10, icon_bounds.bottom() - 10,
                            10, 10);
      canvas->DrawRoundRect(gfx::RectF(badge), 2.0f,
                            FillFlags(GetColorProvider()->GetColor(
                                visual_style::kRaisedSurface)));
      canvas->DrawImageInt(
          gfx::CreateVectorIcon(vector_icons::kStarFilledIcon, 8, icon_color),
          badge.x() + 1, badge.y() + 1);
    }
  }

  if (split_drop_target_) {
    const float divider_x = static_cast<float>(width()) * 0.5f;
    canvas->DrawLine(
        gfx::PointF(divider_x, 8.0f),
        gfx::PointF(divider_x, std::max(8.0f, height() - 8.0f)),
        StrokeFlags(GetColorProvider()->GetColor(visual_style::kDivider),
                    1.0f));
    // Split glyph centered in the incoming pane: a framed window with a
    // vertical seam, matching the concept's preview symbol.
    const gfx::Rect pane = GetMirroredRect(
        gfx::Rect(width() / 2, 0, width() - width() / 2, height()));
    const gfx::PointF center(pane.CenterPoint());
    const cc::PaintFlags glyph = StrokeFlags(
        GetColorProvider()->GetColor(visual_style::kAccent), 1.5f);
    const gfx::RectF frame(center.x() - kSplitGlyphWidth / 2.0f,
                           center.y() - kSplitGlyphHeight / 2.0f,
                           kSplitGlyphWidth, kSplitGlyphHeight);
    canvas->DrawRoundRect(frame, 2.0f, glyph);
    canvas->DrawLine(gfx::PointF(center.x(), frame.y()),
                     gfx::PointF(center.x(), frame.bottom()), glyph);
  }

  if (paint_trailing_state && !ShouldShowTrailingAction() &&
      multi_selected_) {
    PaintSidebarMultiSelection(canvas, GetColorProvider(), GetLocalBounds(),
                               GetMirroredRect(TrailingActionBounds()));
  } else if (paint_trailing_state && !ShouldShowTrailingAction() &&
             sleeping_) {
    const gfx::Rect status_bounds = GetMirroredRect(TrailingActionBounds());
    const gfx::Point center = status_bounds.CenterPoint();
    cc::PaintFlags sleep_stroke =
        StrokeFlags(GetColorProvider()->GetColor(visual_style::kAccent), 1.4f);
    SkPathBuilder moon;
    moon.moveTo(center.x() + 3.5f, center.y() - 5.5f);
    moon.cubicTo(center.x() - 3.5f, center.y() - 5.5f, center.x() - 4.5f,
                 center.y() + 4.5f, center.x() + 3.5f, center.y() + 5.5f);
    moon.cubicTo(center.x() - 0.5f, center.y() + 3.5f, center.x() - 0.5f,
                 center.y() - 3.5f, center.x() + 3.5f, center.y() - 5.5f);
    canvas->DrawPath(moon.detach(), sleep_stroke);
  } else if (paint_trailing_state && !ShouldShowTrailingAction() && selected_ &&
             running_ && type_ == tab_tree::TreeNodeType::kSavedPage &&
             split_segment_count_ == 1 && media_indicator_.IsEmpty()) {
    // The accent dot is a live-page indicator, not a generic tree-selection
    // marker. Folders retain their selected surface and AX selection without
    // suggesting that the container itself is an active WebContents.
    const float dot_x = static_cast<float>(width() - 16);
    const float dot_y = static_cast<float>(height()) / 2.0f;
    canvas->DrawCircle(
        gfx::PointF(dot_x, dot_y), kSelectedDotRadius,
        FillFlags(GetColorProvider()->GetColor(visual_style::kAccent)));
  }

  if (paint_trailing_state && !media_indicator_.IsEmpty()) {
    const gfx::Rect indicator_bounds = GetMirroredRect(MediaIndicatorBounds());
    const gfx::ImageSkia indicator =
        media_indicator_.Rasterize(GetColorProvider());
    if (!indicator.isNull()) {
      const int image_width = std::min(kIconSize, indicator.width());
      const int image_height = std::min(kIconSize, indicator.height());
      canvas->DrawImageInt(
          indicator, 0, 0, indicator.width(), indicator.height(),
          indicator_bounds.CenterPoint().x() - image_width / 2,
          indicator_bounds.CenterPoint().y() - image_height / 2, image_width,
          image_height, true);
    }
  }

  if (ShouldShowTrailingAction()) {
    const gfx::Rect action = GetMirroredRect(TrailingActionBounds());
    const gfx::Point center = action.CenterPoint();
    const cc::PaintFlags action_stroke = StrokeFlags(icon_color, 1.5f);
    if (running_) {
      canvas->DrawCircle(gfx::PointF(center), 6.0f, action_stroke);
      // The gap at the top makes this a recognizable power/shutdown symbol.
      canvas->DrawLine(gfx::PointF(center.x(), center.y() - 8.0f),
                       gfx::PointF(center.x(), center.y() - 1.0f),
                       action_stroke);
    } else {
      canvas->DrawLine(gfx::PointF(center.x() - 4.0f, center.y() - 4.0f),
                       gfx::PointF(center.x() + 4.0f, center.y() + 4.0f),
                       action_stroke);
      canvas->DrawLine(gfx::PointF(center.x() + 4.0f, center.y() - 4.0f),
                       gfx::PointF(center.x() - 4.0f, center.y() + 4.0f),
                       action_stroke);
    }
  }
}

bool SidebarTreeRowView::OnMousePressed(const ui::MouseEvent& event) {
  if (HandleTabListPress(event)) {
    return true;
  }
  if (!event.IsOnlyLeftMouseButton() || !is_bound() || exiting_) {
    return false;
  }
  const bool disclosure_hit =
      is_folder() &&
      GetMirroredRect(DisclosureBounds()).Contains(event.location());
  pressed_trailing_action_ = IsTrailingActionAt(event.location());
  if (pressed_trailing_action_) {
    return true;
  }
  pressed_disclosure_ = disclosure_hit;
  owner_->OnRowPressed(this, event, disclosure_hit);
  return true;
}

void SidebarTreeRowView::OnMouseReleased(const ui::MouseEvent& event) {
  if (HandleTabListRelease(event) || !event.IsLeftMouseButton() ||
      exiting_) {
    pressed_disclosure_ = false;
    pressed_trailing_action_ = false;
    return;
  }
  const bool trailing_action_hit =
      pressed_trailing_action_ && IsTrailingActionAt(event.location());
  pressed_trailing_action_ = false;
  if (trailing_action_hit) {
    owner_->OnRowTrailingAction(this);
    return;
  }
  const bool disclosure_hit =
      pressed_disclosure_ && is_bound() && is_folder() &&
      GetMirroredRect(DisclosureBounds()).Contains(event.location());
  pressed_disclosure_ = false;
  owner_->OnRowReleased(this, event, disclosure_hit);
}

void SidebarTreeRowView::OnDragDone() {
  SetIsDragging(false);
  owner_->OnRowDragDone();
  views::View::OnDragDone();
}

BEGIN_METADATA(SidebarTreeRowView)
END_METADATA

}  // namespace ahoi::sidebar
