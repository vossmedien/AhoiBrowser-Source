// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_ROW_VIEW_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_ROW_VIEW_H_

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"
#include "ahoi/browser/ui/sidebar/sidebar_multi_selection_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_support.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_title_label.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/appearance/sidebar_workspace_accent.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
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
#include "ui/views/controls/progress_bar.h"
#include "ui/views/drag_controller.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

class OpenTabRowView final : public views::View, public views::DragController {
  METADATA_HEADER(OpenTabRowView, views::View)

 public:
  using CanDropCallback = CanDropOnRuntimeTabCallback;
  using DropCallback = DropOnRuntimeTabCallback;

  OpenTabRowView(tabs::TabInterface* tab,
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
                 std::u16string known_title);

  OpenTabRowView(const OpenTabRowView&) = delete;
  OpenTabRowView& operator=(const OpenTabRowView&) = delete;
  ~OpenTabRowView() override;

  base::WeakPtr<tabs::TabInterface> tab() const { return tab_; }
  bool active() const { return active_; }
  bool hovered() const { return hovered_; }
  const std::optional<base::Uuid>& saved_node_id() const {
    return saved_node_id_;
  }

  void SetActive(bool active) {
    if (active_ == active) {
      return;
    }
    active_ = active;
    SetPageFallbackIconActive(fallback_icon_, active_);
    SetTabCloseIconActive(close_, active_);
    GetViewAccessibility().SetIsSelected(
        multi_active_ ? multi_selected_ : active_ || search_selected_);
    UpdateBackground();
  }

  void SetSearchSelected(bool selected) {
    if (search_selected_ == selected) {
      return;
    }
    search_selected_ = selected;
    GetViewAccessibility().SetIsSelected(
        multi_active_ ? multi_selected_ : active_ || search_selected_);
    UpdateOriginBadgeVisibility();
    UpdateBackground();
  }

  void SetMultiSelected(bool active, bool selected) {
    multi_active_ = active;
    multi_selected_ = selected;
    if (!unread_badge_text_.empty()) {
      // The selection mark takes the badge's slot; the count stays readable
      // in the title meanwhile.
      title_->SetText(multi_selected_ ? drag_title_ : unread_title_);
    }
    GetViewAccessibility().SetIsSelected(
        multi_active_ ? multi_selected_ : active_ || search_selected_);
    UpdateOriginBadgeVisibility();
    UpdateBackground();
  }

  void SetSplitSegmentPresentation(bool split_segment) {
    if (is_split_segment_ == split_segment) {
      return;
    }
    is_split_segment_ = split_segment;
    UpdateBackground();
    UpdateTitleBounds();
    InvalidateLayout();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;

  void Layout(PassKey) override;

  void OnPaintBackground(gfx::Canvas* canvas) override;

  void UpdateTitleBounds() {
    const auto density = appearance::GetSidebarDensityMetricsForView(this);
    const int icon_size = visual_style::kSidebarIconSize + density.icon_size_delta;
    appearance::ApplySidebarDensityFont(title_);
    const SidebarTabTrailingLayout trailing = GetSidebarTabTrailingLayout(
        width(), height(), has_media_indicator_, is_split_segment_);
    const int available = has_media_indicator_ ? trailing.media_indicator.x()
                                               : trailing.hover_action.x();
    const int side = std::min(available, icon_size);
    const gfx::Rect icon_bounds(std::min(12, available - side),
                                std::max(0, (height() - side) / 2), side, side);
    // Current presets couple inset and icon size; track both if this changes.
    const int device_size = 15 + density.icon_size_delta;
    if (icon_size_ != icon_size) {
      icon_size_ = icon_size;
      UpdateBackground();
      favicon_view_->SetImageSize(gfx::Size(icon_size, icon_size));
      media_indicator_->SetImageSize(gfx::Size(icon_size, icon_size));
      origin_badge_view_->SetImageSize(gfx::Size(device_size, device_size));
    }
    favicon_view_->SetBoundsRect(icon_bounds);
    fallback_icon_->SetBoundsRect(icon_bounds);
    bookmark_indicator_->SetBoundsRect(
        gfx::Rect(icon_bounds.right() - 10, icon_bounds.bottom() - 10, 10, 10));
    close_->SetBoundsRect(trailing.hover_action);
    media_indicator_->SetBoundsRect(trailing.media_indicator);
    origin_badge_view_->SetBounds(
        trailing.hover_action.x() +
            std::max(0, (trailing.hover_action.width() - device_size) / 2),
        std::max(0, (height() - device_size) / 2), device_size, device_size);
    gfx::Rect title_pane_bounds = GetLocalBounds();
    const bool split_drop_preview =
        drop_position_ == OpenTabDropPosition::kSplit;
    if (split_drop_preview) {
      // The existing tab stays in the logical leading half. Mirror that half
      // for RTL instead of always clipping the title to physical left.
      title_pane_bounds =
          GetMirroredRect(gfx::Rect(0, 0, std::max(0, width() / 2), height()));
    }
    gfx::Rect title_bounds = trailing.title;
    title_bounds.Inset(gfx::Insets::TLBR(0, density.icon_size_delta, 0, 0));
    if ((!unread_badge_text_.empty() ||
         !origin_badge_view_->GetImageModel().IsEmpty()) &&
        is_split_segment_) {
      // A pane cell has no reserved trailing slot; keep the title clear of
      // the badge painted there.
      title_bounds.set_width(std::max(
          0, std::min(title_bounds.right(), trailing.hover_action.x()) -
                 title_bounds.x()));
    }
    title_->SetDividerSafeBounds(title_bounds, title_pane_bounds,
                                 is_split_segment_ || split_drop_preview);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override;

  void OnMouseReleased(const ui::MouseEvent& event) override;

  void OnMouseEntered(const ui::MouseEvent&) override;

  void OnMouseExited(const ui::MouseEvent&) override;

  bool OnKeyPressed(const ui::KeyEvent& event) override;

  void OnDragDone() override;

  // views::DragController:
  void WriteDragDataForView(views::View* sender,
                            const gfx::Point& press_pt,
                            ui::OSExchangeData* data) override;

  int GetDragOperationsForView(views::View* sender,
                               const gfx::Point& point) override;

  bool CanStartDragForView(views::View* sender,
                           const gfx::Point& press_pt,
                           const gfx::Point&) override;

  void OnWillStartDragForView(views::View* dragged_view) override;

  void OnNativeDragStartedForView(views::View* dragged_view) override;

  bool GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) override;

  bool AreDropTypesRequired() override;

  bool CanDrop(const ui::OSExchangeData& data) override;

  void OnDragEntered(const ui::DropTargetEvent& event) override;

  int OnDragUpdated(const ui::DropTargetEvent& event) override;

  void OnDragExited() override;

  views::View::DropCallback GetDropCallback(
      const ui::DropTargetEvent& event) override;

  void OnPaint(gfx::Canvas* canvas) override;

  void ClearDropTargetPresentation() { ClearDropPosition(); }

 private:
  void ClearDropPosition();

  void PublishDragState();

  void ClearDragState();

  // True when `payload` was produced by this very row. A split pane can only
  // be detached by pulling its own segment to the segment's outer edge;
  // foreign drags on that segment must stay inside the pane model.
  bool IsOwnDragPayload(const drag::SidebarTabDragPayload& payload) const;

  std::optional<OpenTabDropPosition> PositionForPoint(
      const drag::SidebarTabDragPayload& payload,
      const gfx::Point& point) const;

  bool UpdateDropPosition(const ui::DropTargetEvent& event);
  std::optional<OpenTabDropPosition> ExternalDropPosition(
      const ui::DropTargetEvent& event) const;
  void PerformExternalDrop(bool after,
                           const ui::DropTargetEvent& event,
                           ui::mojom::DragOperation& output_drag_op,
                           std::unique_ptr<ui::LayerTreeOwner> drag_image);

  std::optional<OpenTabDropPosition> StabilizeDropPosition(
      const drag::SidebarTabDragPayload& payload,
      std::optional<OpenTabDropPosition> next,
      const gfx::Point& point) const;

  std::optional<OpenTabDropPosition> AllowedPosition(
      const drag::SidebarTabDragPayload& payload,
      const gfx::Point& point) const;

  void PerformDrop(std::optional<base::Uuid> source_node,
                   std::optional<int> source_tab,
                   OpenTabDropPosition position,
                   const ui::DropTargetEvent&,
                   ui::mojom::DragOperation& output_drag_op,
                   std::unique_ptr<ui::LayerTreeOwner>);

  gfx::ImageSkia GetDragImage();

  void OnFocus() override;

  void OnBlur() override;

  gfx::Rect CloseBounds() const {
    return GetSidebarTabTrailingLayout(width(), height(), has_media_indicator_,
                                       is_split_segment_)
        .hover_action;
  }

  void PostCallback(const RuntimeTabCallback& callback) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(callback, tab_));
  }

  void UpdateOriginBadgeVisibility() {
    if (!origin_badge_view_) {
      return;
    }
    origin_badge_view_->SetVisible(
        !origin_badge_view_->GetImageModel().IsEmpty() && !hovered_ &&
        !multi_selected_ && !sleeping_ && unread_badge_text_.empty());
  }

  void UpdateBackground() {
    const std::optional<ui::ColorId> color = SurfaceColor();
    const gfx::Insets insets = gfx::Insets::VH(
        appearance::GetSidebarDensityMetricsForView(this).row_vertical_inset,
        visual_style::kSidebarTabRowHorizontalInset);
    const bool workspace_active =
        !dragging_ && !multi_selected_ && (active_ || search_selected_);
    if (!color.has_value() || is_split_segment_) {
      SetBackground(nullptr);
    } else if (workspace_active) {
      SetBackground(appearance::CreateSidebarActiveRowBackground(
          visual_style::kSidebarTabCornerRadius, insets));
    } else {
      SetBackground(views::CreateRoundedRectBackground(
          *color, gfx::RoundedCornersF(visual_style::kSidebarTabCornerRadius),
          insets));
    }
    SchedulePaint();
    if (is_split_segment_ && parent()) {
      parent()->SchedulePaint();
    }
  }

  std::optional<ui::ColorId> SurfaceColor() const {
    return dragging_ ? std::nullopt
           : multi_selected_
               ? std::make_optional(visual_style::kDropTargetSurface)
           : active_ || search_selected_
               ? std::make_optional(visual_style::kSelectedSurface)
           : hovered_ ? std::make_optional(visual_style::kHoverSurface)
                      : std::nullopt;
  }

  const base::WeakPtr<tabs::TabInterface> tab_;
  const int runtime_tab_handle_;
  const std::u16string drag_title_;
  const std::optional<base::Uuid> saved_node_id_;
  const RuntimeTabCallback activate_callback_;
  const RuntimeTabCallback close_callback_;
  const RuntimeTabThumbnailsCallback thumbnails_callback_;
  const RuntimeTabHoverCallback hover_callback_;
  const SavedTabDragStateCallback saved_drag_state_callback_;
  const RuntimeTabDragStateCallback drag_state_callback_;
  const SidebarDropTargetClaimCallback drop_target_claim_callback_;
  const CanDropCallback can_drop_callback_;
  const DropCallback drop_callback_;
  raw_ptr<views::ImageView> favicon_view_ = nullptr;
  raw_ptr<views::View> fallback_icon_ = nullptr;
  raw_ptr<views::ImageView> bookmark_indicator_ = nullptr;
  raw_ptr<SidebarTabTitleLabel> title_ = nullptr;
  raw_ptr<views::ImageView> media_indicator_ = nullptr;
  raw_ptr<views::ImageView> origin_badge_view_ = nullptr;
  raw_ptr<views::View> close_ = nullptr;
  raw_ptr<views::ProgressBar> loading_bar_ = nullptr;
  const bool drag_enabled_;
  bool active_;
  const bool sleeping_;
  const RuntimeTabSelectionCallback selection_callback_;
  // The page's own unread count ("3", "99+"); empty without a badge.
  std::u16string unread_badge_text_;
  // The title without its count, shown beside the badge.
  std::u16string unread_title_;
  bool multi_active_ = false;
  bool multi_selected_ = false;
  bool has_media_indicator_ = false;
  bool has_audio_alert_ = false;
  bool tab_list_press_ = false;
  bool middle_close_pressed_ = false;
  bool is_split_segment_ = false;
  bool hovered_ = false;
  bool close_pressed_ = false;
  bool dragging_ = false;
  bool drag_started_since_press_ = false;
  bool drag_state_published_ = false;
  bool search_selected_ = false;
  std::optional<OpenTabDropPosition> drop_position_;
  std::optional<split_drop::DropZone> retained_pane_zone_;
  int icon_size_ = visual_style::kSidebarIconSize;
  base::WeakPtrFactory<OpenTabRowView> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_ROW_VIEW_H_
