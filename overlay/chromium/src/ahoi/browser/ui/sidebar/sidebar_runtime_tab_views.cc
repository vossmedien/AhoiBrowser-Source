// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_row_view.h"
#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_loading_bar.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_unread_badge.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "chrome/grit/generated_resources.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/skia_util.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/drag_controller.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

  OpenTabRowView::OpenTabRowView(tabs::TabInterface* tab,
                 std::optional<base::Uuid> saved_node_id,
                 ui::ImageModel favicon,
                 std::optional<tabs::TabAlert> media_alert,
                 std::u16string status_text,
                 bool active,
                 bool sleeping,
                 bool drag_enabled,
                 RuntimeTabCallback activate_callback,
                 RuntimeTabCallback close_callback,
                 RuntimeTabThumbnailsCallback thumbnails_callback,
                 RuntimeTabHoverCallback hover_callback,
                 SavedTabDragStateCallback saved_drag_state_callback,
                 RuntimeTabDragStateCallback drag_state_callback,
                 SidebarDropTargetClaimCallback drop_target_claim_callback,
                 CanDropCallback can_drop_callback,
                 DropCallback drop_callback,
                 views::ContextMenuController* context_menu_controller,
                 ui::ImageModel origin_badge,
                 bool bookmarked,
                 RuntimeTabSelectionCallback selection_callback,
                 bool show_unread_badge,
                 std::u16string known_title)
      : tab_(tab ? tab->GetWeakPtr() : base::WeakPtr<tabs::TabInterface>()),
        runtime_tab_handle_(tab ? tab->GetHandle().raw_value() : -1),
        drag_title_(known_title.empty() ? internal::StableTabTitle(tab)
                                        : std::move(known_title)),
        saved_node_id_(std::move(saved_node_id)),
        activate_callback_(std::move(activate_callback)),
        close_callback_(std::move(close_callback)),
        thumbnails_callback_(std::move(thumbnails_callback)),
        hover_callback_(std::move(hover_callback)),
        saved_drag_state_callback_(std::move(saved_drag_state_callback)),
        drag_state_callback_(std::move(drag_state_callback)),
        drop_target_claim_callback_(std::move(drop_target_claim_callback)),
        can_drop_callback_(std::move(can_drop_callback)),
        drop_callback_(std::move(drop_callback)),
        drag_enabled_(drag_enabled),
        active_(active),
        sleeping_(sleeping),
        selection_callback_(std::move(selection_callback)) {
    CHECK(tab);
    CHECK(!saved_node_id_.has_value() || saved_node_id_->is_valid());
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetNotifyEnterExitOnChild(true);
    set_drag_controller(this);
    set_context_menu_controller(context_menu_controller);

    favicon_view_ = AddChildView(std::make_unique<views::ImageView>());
    favicon_view_->SetImage(std::move(favicon));
    favicon_view_->SetImageSize(gfx::Size(16, 16));
    favicon_view_->SetCanProcessEventsWithinSubtree(false);
    favicon_view_->GetViewAccessibility().SetIsIgnored(true);

    fallback_icon_ = AddChildView(
        CreatePageFallbackIconView(active_, internal::IsNewTabPage(tab)));
    fallback_icon_->SetVisible(favicon_view_->GetImageModel().IsEmpty());
    fallback_icon_->SetCanProcessEventsWithinSubtree(false);

    bookmark_indicator_ = AddChildView(std::make_unique<views::ImageView>());
    bookmark_indicator_->SetImage(ui::ImageModel::FromVectorIcon(
        vector_icons::kStarFilledIcon, visual_style::kMutedText, 8));
    bookmark_indicator_->SetImageSize(gfx::Size(8, 8));
    bookmark_indicator_->SetBackground(
        views::CreateRoundedRectBackground(visual_style::kRaisedSurface, 2));
    bookmark_indicator_->SetCanProcessEventsWithinSubtree(false);
    bookmark_indicator_->GetViewAccessibility().SetIsIgnored(true);
    bookmark_indicator_->SetVisible(bookmarked);

    title_ = AddChildView(std::make_unique<SidebarTabTitleLabel>());
    title_->SetText(drag_title_);
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetEnabledColor(visual_style::kText);
    if (show_unread_badge && !sleeping_) {
      // "(3) Inbox" becomes the badge 3 beside "Inbox". The accessible name
      // below keeps the page's full title, count included. A sleeping tab
      // shows its crescent in the badge's slot and keeps the full title.
      if (std::optional<UnreadTitle> unread = ParseUnreadTitle(drag_title_)) {
        unread_badge_text_ = UnreadBadgeText(unread->count);
        unread_title_ = std::move(unread->title);
        title_->SetText(unread_title_);
      }
    }

    media_indicator_ = AddChildView(std::make_unique<views::ImageView>());
    media_indicator_->SetImage(GetSidebarMediaIndicator(media_alert));
    media_indicator_->SetImageSize(gfx::Size(16, 16));
    media_indicator_->SetCanProcessEventsWithinSubtree(false);
    media_indicator_->GetViewAccessibility().SetIsIgnored(true);
    has_media_indicator_ = !media_indicator_->GetImageModel().IsEmpty();
    // Only the sound indicators are a mute switch; camera, microphone,
    // sharing and picture-in-picture keep their meaning.
    has_audio_alert_ = media_alert == tabs::TabAlert::kAudioPlaying ||
                       media_alert == tabs::TabAlert::kAudioMuting;
    media_indicator_->SetVisible(has_media_indicator_);
    // Remote-origin device badges share the resting trailing slot with
    // RemoteTabRowView rather than shifting left into the media-indicator slot.
    origin_badge_view_ = AddChildView(std::make_unique<views::ImageView>());
    origin_badge_view_->SetImage(std::move(origin_badge));
    origin_badge_view_->SetImageSize(gfx::Size(15, 15));
    origin_badge_view_->SetCanProcessEventsWithinSubtree(false);
    origin_badge_view_->GetViewAccessibility().SetIsIgnored(true);
    loading_bar_ = AddChildView(CreateSidebarTabLoadingBar());

    close_ = AddChildView(CreateTabCloseIconView(active_));
    close_->SetCanProcessEventsWithinSubtree(false);
    close_->SetVisible(false);

    internal::SetOpenTabAccessibility(this, drag_title_, sleeping_, status_text);
    GetViewAccessibility().SetIsSelected(active_);
    UpdateOriginBadgeVisibility();
    UpdateBackground();
}

  OpenTabRowView::~OpenTabRowView() {
    if (hovered_) {
      hover_callback_.Run(tab_, this, false);
    }
    set_drag_controller(nullptr);
    set_context_menu_controller(nullptr);
}

  gfx::Size OpenTabRowView::CalculatePreferredSize(
      const views::SizeBounds& available_size) const {
    return {0, appearance::GetSidebarDensityMetricsForView(this).row_height};
}

  void OpenTabRowView::Layout(PassKey) {
    UpdateTitleBounds();
    UpdateSidebarTabLoadingBar(loading_bar_, IsSidebarTabLoading(tab_.get()),
                               favicon_view_->bounds());
  }

  void OpenTabRowView::OnPaintBackground(gfx::Canvas* canvas) {
    if (!is_split_segment_) {
      if (active_ && !dragging_ && !multi_selected_) {
        auto* slide = OpenTabsSelectionSlide(parent());
        if (slide && slide->IsMovingTo(this)) {
          return;
        }
      }
      views::View::OnPaintBackground(canvas);
      return;
    }
    const std::optional<ui::ColorId> color = SurfaceColor();
    if (!color.has_value()) {
      return;
    }
    // The split row paints the shared surface and its active pane.
    if (parent() && (!active_ || dragging_ || multi_selected_)) {
      PaintSidebarSplitPane(canvas, *this,
                            internal::OpenTabSplitPaneBounds(*this), *color);
    }
}

  bool OpenTabRowView::OnMousePressed(const ui::MouseEvent& event) {
    tab_list_press_ = false;
    // #78 R37: the middle button closes the tab when released on it.
    if (event.IsOnlyMiddleMouseButton()) {
      tab_list_press_ = true;
      middle_close_pressed_ = true;
      return true;
    }
    if (!event.IsOnlyLeftMouseButton()) {
      return false;
    }
    // #78 P258: the sound indicator mutes and unmutes the tab.
    if (has_audio_alert_ && media_indicator_->GetVisible() &&
        media_indicator_->GetMirroredBounds().Contains(event.location()) &&
        !GetMirroredRect(CloseBounds()).Contains(event.location()) &&
        ToggleSidebarTabMuted(tab_.get())) {
      tab_list_press_ = true;
      return true;
    }
    drag_started_since_press_ = false;
    close_pressed_ = GetMirroredRect(CloseBounds()).Contains(event.location());
    return true;
}

  void OpenTabRowView::OnMouseReleased(const ui::MouseEvent& event) {
    if (std::exchange(middle_close_pressed_, false) &&
        event.IsMiddleMouseButton() &&
        GetLocalBounds().Contains(event.location())) {
      tab_list_press_ = false;
      PostCallback(close_callback_);
      return;
    }
    if (std::exchange(tab_list_press_, false) || !event.IsLeftMouseButton()) {
      close_pressed_ = false;
      return;
    }
    const bool close =
        close_pressed_ && GetMirroredRect(CloseBounds()).Contains(event.location());
    close_pressed_ = false;
    if (std::exchange(drag_started_since_press_, false) ||
        !GetLocalBounds().Contains(event.location())) {
      return;
    }
    if (!close && selection_callback_ && selection_callback_.Run(tab_, event)) {
      return;
    }
    PostCallback(close ? close_callback_ : activate_callback_);
}

  void OpenTabRowView::OnMouseEntered(const ui::MouseEvent&) {
    hovered_ = true;
    close_->SetVisible(true);
    UpdateOriginBadgeVisibility();
    UpdateBackground();
    hover_callback_.Run(tab_, this, true);
}

  void OpenTabRowView::OnMouseExited(const ui::MouseEvent&) {
    hovered_ = false;
    close_pressed_ = false;
    close_->SetVisible(false);
    UpdateOriginBadgeVisibility();
    UpdateBackground();
    hover_callback_.Run(tab_, this, false);
}

  bool OpenTabRowView::OnKeyPressed(const ui::KeyEvent& event) {
    if (event.key_code() == ui::VKEY_RETURN) {
      PostCallback(activate_callback_);
      return true;
    }
    if (event.key_code() == ui::VKEY_BACK ||
        event.key_code() == ui::VKEY_DELETE) {
      PostCallback(close_callback_);
      return true;
    }
    return false;
}

  void OpenTabRowView::OnPaint(gfx::Canvas* canvas) {
    views::View::OnPaint(canvas);
    if (multi_selected_) {
      PaintSidebarMultiSelection(canvas, GetColorProvider(), GetLocalBounds(),
                                 hovered_ ? gfx::Rect() : CloseBounds());
    } else if (sleeping_ && !hovered_) {
      internal::PaintSleepingTabStatus(canvas, *this, CloseBounds());
    } else if (!unread_badge_text_.empty() && !hovered_) {
      internal::PaintUnreadTabBadge(canvas, *this, CloseBounds(),
                                    unread_badge_text_);
    }
    if (HasFocus() && !dragging_) {
      if (is_split_segment_ && parent()) {
        PaintSidebarSplitPaneFocus(canvas, *this,
                                   internal::OpenTabSplitPaneBounds(*this));
      } else {
        internal::PaintOpenTabFocusOutline(canvas, *this);
      }
    }
    if (!drop_position_.has_value()) {
      return;
    }
    cc::PaintFlags indicator;
    indicator.setAntiAlias(true);
    indicator.setColor(GetColorProvider()->GetColor(visual_style::kAccent));
    if (*drop_position_ == OpenTabDropPosition::kSplit) {
      gfx::RectF bounds(GetLocalBounds());
      bounds.Inset(gfx::InsetsF(1.0f));
      cc::PaintFlags fill = indicator;
      fill.setStyle(cc::PaintFlags::kFill_Style);
      fill.setColor(
          GetColorProvider()->GetColor(visual_style::kDropTargetSurface));
      canvas->DrawRoundRect(bounds, visual_style::kSidebarTabCornerRadius, fill);
      indicator.setStyle(cc::PaintFlags::kStroke_Style);
      indicator.setStrokeWidth(1.5f);
      canvas->DrawRoundRect(bounds, visual_style::kSidebarTabCornerRadius, indicator);
      indicator.setStrokeWidth(1.0f);
      const float divider_x = bounds.x() + bounds.width() * 0.5f;
      canvas->DrawLine(gfx::PointF(divider_x, bounds.y() + 5.0f),
                       gfx::PointF(divider_x, bounds.bottom() - 5.0f),
                       indicator);
      return;
    }
    if (const std::optional<split_drop::DropZone> pane_zone =
            PaneDropZoneForPosition(*drop_position_);
        pane_zone.has_value()) {
      // A pane-directed drop fills the whole segment because the tab lands in
      // this pane, and marks the exact side it takes inside the pane order.
      // The side is the same classified zone the shared PaneDropPlan consumes,
      // so the preview and the committed order cannot disagree.
      gfx::RectF bounds(GetLocalBounds());
      bounds.Inset(gfx::InsetsF(1.0f));
      cc::PaintFlags fill = indicator;
      fill.setStyle(cc::PaintFlags::kFill_Style);
      fill.setColor(
          GetColorProvider()->GetColor(visual_style::kDropTargetSurface));
      canvas->DrawRoundRect(bounds, visual_style::kSidebarTabCornerRadius, fill);
      indicator.setStyle(cc::PaintFlags::kStroke_Style);
      indicator.setStrokeWidth(1.5f);
      canvas->DrawRoundRect(bounds, visual_style::kSidebarTabCornerRadius, indicator);
      indicator.setStrokeWidth(1.0f);

      constexpr float kInsertionEdgeExtent = 3.0f;
      constexpr float kInsertionEdgeMargin = 4.0f;
      gfx::RectF vertical_span = bounds;
      vertical_span.Inset(gfx::InsetsF::VH(kInsertionEdgeMargin, 0.0f));
      gfx::RectF horizontal_span = bounds;
      horizontal_span.Inset(gfx::InsetsF::VH(0.0f, kInsertionEdgeMargin));
      gfx::RectF insertion_edge;
      switch (*pane_zone) {
        case split_drop::DropZone::kLeft:
          insertion_edge =
              gfx::RectF(bounds.x(), vertical_span.y(), kInsertionEdgeExtent,
                         vertical_span.height());
          break;
        case split_drop::DropZone::kRight:
          insertion_edge = gfx::RectF(bounds.right() - kInsertionEdgeExtent,
                                      vertical_span.y(), kInsertionEdgeExtent,
                                      vertical_span.height());
          break;
        case split_drop::DropZone::kTop:
          insertion_edge =
              gfx::RectF(horizontal_span.x(), bounds.y(),
                         horizontal_span.width(), kInsertionEdgeExtent);
          break;
        case split_drop::DropZone::kBottom:
          insertion_edge = gfx::RectF(horizontal_span.x(),
                                      bounds.bottom() - kInsertionEdgeExtent,
                                      horizontal_span.width(),
                                      kInsertionEdgeExtent);
          break;
      }
      if (insertion_edge.width() >= 1.0f && insertion_edge.height() >= 1.0f) {
        indicator.setStyle(cc::PaintFlags::kFill_Style);
        canvas->DrawRoundRect(insertion_edge, kInsertionEdgeExtent / 2.0f,
                              indicator);
      }
      return;
    }
    // Before/after is the same single ring and stroke as the saved tree
    // (#99, #105); the row itself keeps its surface so nothing doubles.
    // The row canvas is not mirrored, so RTL moves the leading ring right.
    PaintSidebarInsertionIndicator(
        canvas, GetColorProvider()->GetColor(visual_style::kAccent),
        GetOpenTabInsertionIndicatorBounds(
            GetLocalBounds(), *drop_position_ == OpenTabDropPosition::kAfter),
        base::i18n::IsRTL());
}

  void OpenTabRowView::OnFocus() {
    views::View::OnFocus();
    SchedulePaint();
}

  void OpenTabRowView::OnBlur() {
    views::View::OnBlur();
    SchedulePaint();
}

BEGIN_METADATA(OpenTabRowView)
END_METADATA

std::unique_ptr<views::View> CreateOpenTabRowView(
    tabs::TabInterface* tab,
    std::optional<base::Uuid> saved_node_id,
    ui::ImageModel favicon,
    std::optional<tabs::TabAlert> media_alert,
    std::u16string status_text,
    bool active,
    bool sleeping,
    bool drag_enabled,
    RuntimeTabCallback activate_callback,
    RuntimeTabCallback close_callback,
    RuntimeTabThumbnailsCallback thumbnails_callback,
    RuntimeTabHoverCallback hover_callback,
    SavedTabDragStateCallback saved_drag_state_callback,
    RuntimeTabDragStateCallback drag_state_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback,
    CanDropOnRuntimeTabCallback can_drop_callback,
    DropOnRuntimeTabCallback drop_callback,
    views::ContextMenuController* context_menu_controller,
    ui::ImageModel origin_badge,
    bool bookmarked,
    RuntimeTabSelectionCallback selection_callback,
    bool show_unread_badge,
    std::u16string known_title) {
  return std::make_unique<OpenTabRowView>(
      tab, std::move(saved_node_id), std::move(favicon), media_alert,
      std::move(status_text), active, sleeping, drag_enabled,
      std::move(activate_callback), std::move(close_callback),
      std::move(thumbnails_callback), std::move(hover_callback),
      std::move(saved_drag_state_callback), std::move(drag_state_callback),
      std::move(drop_target_claim_callback), std::move(can_drop_callback),
      std::move(drop_callback), context_menu_controller,
      std::move(origin_badge), bookmarked, std::move(selection_callback),
      show_unread_badge, std::move(known_title));
}

base::WeakPtr<tabs::TabInterface> GetOpenTabForView(views::View* view) {
  auto* row = views::AsViewClass<OpenTabRowView>(view);
  return row ? row->tab() : base::WeakPtr<tabs::TabInterface>();
}

std::optional<base::Uuid> GetSavedNodeForOpenTabView(views::View* view) {
  auto* row = views::AsViewClass<OpenTabRowView>(view);
  return row ? row->saved_node_id() : std::nullopt;
}

void SetOpenTabSearchSelected(views::View* view, bool selected) {
  if (auto* row = views::AsViewClass<OpenTabRowView>(view)) {
    row->SetSearchSelected(selected);
  }
}

void SetOpenTabMultiSelected(views::View* view, bool active, bool selected) {
  if (auto* row = views::AsViewClass<OpenTabRowView>(view)) {
    row->SetMultiSelected(active, selected);
  }
}

bool SetOpenTabSplitSegmentPresentation(views::View* view) {
  auto* const row = views::AsViewClass<OpenTabRowView>(view);
  if (!row) {
    return false;
  }
  row->SetSplitSegmentPresentation(true);
  return true;
}

bool IsOpenTabRowActive(const views::View* view) {
  const auto* const row = views::AsViewClass<OpenTabRowView>(view);
  return row && row->active();
}

void internal::ClearOpenTabRowDropTargetPresentationForView(views::View* view) {
  if (auto* const row = views::AsViewClass<OpenTabRowView>(view)) {
    row->ClearDropTargetPresentation();
  }
}

void UpdateOpenTabRowsActiveState(views::View* root,
                                  const tabs::TabInterface* active_tab,
                                  bool reduced_motion) {
  if (!root) {
    return;
  }
  views::View* previous = nullptr;
  views::View* next = nullptr;
  // Update accessibility immediately. Only slide between ordinary siblings,
  // never between panes of a split group or through a remote selection.
  const auto visit = [&](auto&& self, views::View* view) -> void {
    if (auto* row = views::AsViewClass<OpenTabRowView>(view)) {
      const auto tab = row->tab();
      const bool active = active_tab && tab && tab.get() == active_tab;
      if (row->parent() == root) {
        if (row->active()) {
          previous = row;
        }
        if (active) {
          next = row;
        }
      }
      row->SetActive(active);
      return;
    }
    for (views::View* child : view->children()) {
      self(self, child);
    }
  };
  visit(visit, root);
  if (auto* slide = OpenTabsSelectionSlide(root)) {
    slide->Move(previous, next, !reduced_motion);
  }
}

}  // namespace ahoi::sidebar
