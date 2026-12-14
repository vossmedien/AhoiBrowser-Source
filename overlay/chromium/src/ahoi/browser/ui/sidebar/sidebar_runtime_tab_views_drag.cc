// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_row_view.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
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
#include "ui/views/drag_controller.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

  void OpenTabRowView::OnDragDone() {
    dragging_ = false;
    drag_state_published_ = false;
    ClearDropPosition();
    ClearDragState();
    UpdateBackground();
    views::View::OnDragDone();
  }

  void OpenTabRowView::WriteDragDataForView(views::View* sender,
                            const gfx::Point& press_pt,
                            ui::OSExchangeData* data) {
    CHECK_EQ(sender, this);
    const gfx::ImageSkia image = GetDragImage();
    CHECK(!image.isNull());
    CHECK(!image.size().IsEmpty());
    data->provider().SetDragImage(
        image, GetSidebarDragImageCursorOffset(image, press_pt));
    // Give AppKit a concrete pasteboard item in addition to Ahoi's private
    // runtime-tab handle. Custom-only payloads can otherwise fail before the
    // native dragging session (and therefore before any preview) begins.
    WriteOpenTabDragPayload(data, saved_node_id_, runtime_tab_handle_,
                            drag_title_);
    // WriteDragData is the last deterministic boundary before Cocoa enters
    // its nested native loop. Publish here as well as in both lifecycle hooks
    // so the saved/new-group targets cannot depend on callback ordering.
    PublishDragState();
    drag_started_since_press_ = true;
    dragging_ = true;
    UpdateBackground();
  }

  int OpenTabRowView::GetDragOperationsForView(views::View* sender,
                               const gfx::Point& point) {
    return ui::DragDropTypes::DRAG_MOVE;
  }

  bool OpenTabRowView::CanStartDragForView(views::View* sender,
                           const gfx::Point& press_pt,
                           const gfx::Point&) {
    const bool allowed = drag_enabled_ && sender == this && tab_ &&
                         !CloseBounds().Contains(press_pt);
    return allowed;
  }

  void OpenTabRowView::OnWillStartDragForView(views::View* dragged_view) {
    if (dragged_view == this) {
      PublishDragState();
    }
  }

  void OpenTabRowView::OnNativeDragStartedForView(views::View* dragged_view) {
    if (dragged_view == this) {
      PublishDragState();
    }
  }

  bool OpenTabRowView::GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) {
    *formats |= ui::OSExchangeData::PICKLED_DATA;
    format_types->insert(drag::SavedSidebarTabDragFormat());
    format_types->insert(drag::RuntimeSidebarTabDragFormat());
    drag::AddExternalTabDropFormats(formats, format_types);
    return true;
  }

  bool OpenTabRowView::AreDropTypesRequired() { return true; }

  bool OpenTabRowView::CanDrop(const ui::OSExchangeData& data) {
    return (drag::ReadSidebarTabDragPayload(data).has_value() ||
            drag::HasExternalTabDropData(data)) &&
           tab_;
  }

  void OpenTabRowView::OnDragEntered(const ui::DropTargetEvent& event) {
    UpdateDropPosition(event);
  }

  int OpenTabRowView::OnDragUpdated(const ui::DropTargetEvent& event) {
    if (!UpdateDropPosition(event)) {
      return ui::DragDropTypes::DRAG_NONE;
    }
    // Foreign links and files are copied into a new tab (#79).
    return drag::ReadSidebarTabDragPayload(event.data()).has_value()
               ? ui::DragDropTypes::DRAG_MOVE
               : ui::DragDropTypes::DRAG_COPY;
  }

  void OpenTabRowView::OnDragExited() { ClearDropPosition(); }

  views::View::DropCallback OpenTabRowView::GetDropCallback(
      const ui::DropTargetEvent& event) {
    const std::optional<drag::SidebarTabDragPayload> payload =
        drag::ReadSidebarTabDragPayload(event.data());
    if (!payload.has_value()) {
      const std::optional<OpenTabDropPosition> external =
          ExternalDropPosition(event);
      if (drop_target_claim_callback_) {
        drop_target_claim_callback_.Run(nullptr);
      }
      ClearDropPosition();
      if (!external.has_value()) {
        return {};
      }
      return base::BindOnce(&OpenTabRowView::PerformExternalDrop,
                            weak_ptr_factory_.GetWeakPtr(),
                            *external == OpenTabDropPosition::kAfter);
    }
    std::optional<OpenTabDropPosition> position = drop_position_;
    if (!position.has_value() ||
        !can_drop_callback_.Run(payload->saved_node_id,
                                payload->runtime_tab_handle, tab_, *position)) {
      position = AllowedPosition(*payload, event.location());
    }
    if (!position.has_value()) {
      if (drop_target_claim_callback_) {
        drop_target_claim_callback_.Run(nullptr);
      }
      ClearDropPosition();
      return {};
    }
    return base::BindOnce(
        &OpenTabRowView::PerformDrop, weak_ptr_factory_.GetWeakPtr(),
        payload->saved_node_id, payload->runtime_tab_handle, *position);
  }

  void OpenTabRowView::ClearDropPosition() {
    if (!drop_position_.has_value() && !retained_pane_zone_.has_value()) {
      return;
    }
    drop_position_.reset();
    retained_pane_zone_.reset();
    // Keep title geometry in lockstep with the painted split state even while
    // AppKit owns the nested native drag loop and ordinary Views layout is
    // deferred.
    UpdateTitleBounds();
    InvalidateLayout();
    SchedulePaint();
  }

  void OpenTabRowView::PublishDragState() {
    if (drag_state_published_) {
      return;
    }
    drag_state_published_ = true;
    if (tab_) {
      hover_callback_.Run(tab_, this, false);
    }
    if (saved_node_id_.has_value()) {
      saved_drag_state_callback_.Run(saved_node_id_);
    } else {
      drag_state_callback_.Run(runtime_tab_handle_);
    }
  }

  void OpenTabRowView::ClearDragState() {
    if (saved_node_id_.has_value()) {
      saved_drag_state_callback_.Run(std::nullopt);
    } else {
      drag_state_callback_.Run(std::nullopt);
    }
  }

  bool OpenTabRowView::IsOwnDragPayload(const drag::SidebarTabDragPayload& payload) const {
    if (saved_node_id_.has_value()) {
      return payload.saved_node_id == saved_node_id_;
    }
    return payload.runtime_tab_handle == runtime_tab_handle_;
  }

  std::optional<OpenTabDropPosition> OpenTabRowView::PositionForPoint(
      const drag::SidebarTabDragPayload& payload,
      const gfx::Point& point) const {
    // Keep native hit testing identical to the painted zones. A highlighted
    // region must never promise a drop that the pointer cannot commit.
    if (!is_split_segment_) {
      return OpenTabDropPositionForY(point.y(), height());
    }
    // A split segment is one pane's tab strip. Its own outer bands keep the
    // documented detach gesture; every other position uses the shared pane
    // zones so a foreign tab lands in this pane instead of in absolute tab
    // order, and the pointed edge selects the resulting layout.
    const OpenTabDropPosition edge_position =
        OpenTabDropPositionForY(point.y(), height());
    if (edge_position != OpenTabDropPosition::kSplit &&
        IsOwnDragPayload(payload)) {
      return edge_position;
    }
    const std::optional<split_drop::DropZone> zone =
        OpenTabPaneDropZone(point, GetLocalBounds(), retained_pane_zone_);
    if (!zone.has_value()) {
      // The neutral center keeps the segment's existing reorder/split target.
      return OpenTabDropPosition::kSplit;
    }
    return OpenTabDropPositionForPaneZone(*zone);
  }

  bool OpenTabRowView::UpdateDropPosition(const ui::DropTargetEvent& event) {
    const std::optional<drag::SidebarTabDragPayload> payload =
        drag::ReadSidebarTabDragPayload(event.data());
    std::optional<OpenTabDropPosition> next =
        payload.has_value() ? AllowedPosition(*payload, event.location())
                            : ExternalDropPosition(event);
    if (payload.has_value()) {
      next = StabilizeDropPosition(*payload, std::move(next), event.location());
    }
    // Latch the effective pane zone for the classifier's hysteresis. Only a
    // position that was actually accepted may become the retained zone.
    retained_pane_zone_ =
        next.has_value() ? PaneDropZoneForPosition(*next) : std::nullopt;
    if (drop_target_claim_callback_) {
      drop_target_claim_callback_.Run(next.has_value() ? this : nullptr);
    }
    if (drop_position_ != next) {
      drop_position_ = next;
      UpdateTitleBounds();
      InvalidateLayout();
      SchedulePaint();
    }
    return next.has_value();
  }

  std::optional<OpenTabDropPosition> OpenTabRowView::StabilizeDropPosition(
      const drag::SidebarTabDragPayload& payload,
      std::optional<OpenTabDropPosition> next,
      const gfx::Point& point) const {
    if (!drop_position_.has_value() || next == drop_position_ ||
        !can_drop_callback_.Run(payload.saved_node_id,
                                payload.runtime_tab_handle, tab_,
                                *drop_position_)) {
      return next;
    }
    return KeepsOpenTabDropPosition(*drop_position_, next, point.y(), height())
               ? drop_position_
               : next;
  }

  std::optional<OpenTabDropPosition> OpenTabRowView::AllowedPosition(
      const drag::SidebarTabDragPayload& payload,
      const gfx::Point& point) const {
    const std::optional<OpenTabDropPosition> preferred =
        PositionForPoint(payload, point);
    if (!preferred.has_value()) {
      return std::nullopt;
    }
    if (can_drop_callback_.Run(payload.saved_node_id,
                               payload.runtime_tab_handle, tab_, *preferred)) {
      return preferred;
    }
    if (*preferred != OpenTabDropPosition::kSplit) {
      // A rejected pane edge stays rejected: the neutral center is still
      // available, and silently sliding to another pane zone would commit a
      // different layout than the one the user pointed at.
      return std::nullopt;
    }
    if (is_split_segment_) {
      // A segment's center is its own neutral reorder target. Nothing else on
      // a split row may fall back to absolute before/after ordering.
      return std::nullopt;
    }

    // A rejected split is still a useful reorder gesture. Resolve the central
    // pointer to its nearest valid edge so the visible tab row has no dead
    // middle region.
    const OpenTabDropPosition nearest =
        NearestOpenTabDropEdge(point.y(), height());
    return can_drop_callback_.Run(payload.saved_node_id,
                                  payload.runtime_tab_handle, tab_, nearest)
               ? std::optional(nearest)
               : std::nullopt;
  }

  void OpenTabRowView::PerformDrop(std::optional<base::Uuid> source_node,
                   std::optional<int> source_tab,
                   OpenTabDropPosition position,
                   const ui::DropTargetEvent&,
                   ui::mojom::DragOperation& output_drag_op,
                   std::unique_ptr<ui::LayerTreeOwner>) {
    // A successful drop may synchronously rebuild this row. Capture every
    // value the callback needs before clearing local paint state, then invoke
    // the stable callback last and never touch members afterwards.
    const DropCallback drop_callback = drop_callback_;
    const base::WeakPtr<tabs::TabInterface> target = tab_;
    ClearDropPosition();
    output_drag_op = drop_callback && drop_callback.Run(source_node, source_tab,
                                                        target, position)
                         ? ui::mojom::DragOperation::kMove
                         : ui::mojom::DragOperation::kNone;
  }

  gfx::ImageSkia OpenTabRowView::GetDragImage() {
    const ui::ColorProvider* const colors = GetColorProvider();
    const ui::ImageModel& favicon_model = favicon_view_->GetImageModel();
    gfx::ImageSkia favicon;
    if (!favicon_model.IsEmpty() && (colors || favicon_model.IsImage())) {
      favicon = favicon_model.Rasterize(colors);
    }
    const std::vector<gfx::ImageSkia> thumbnails =
        tab_ ? thumbnails_callback_.Run(tab_) : std::vector<gfx::ImageSkia>();
    return CreateSidebarDragImage(GetWidget(), colors, favicon, drag_title_,
                                  thumbnails);
  }

  // #79: a foreign link or file opens a new tab right before or after this
  // one; the row itself never changes.
  std::optional<OpenTabDropPosition> OpenTabRowView::ExternalDropPosition(
      const ui::DropTargetEvent& event) const {
    if (!tab_ || !drag::HasExternalTabDropData(event.data())) {
      return std::nullopt;
    }
    return event.location().y() < height() / 2 ? OpenTabDropPosition::kBefore
                                               : OpenTabDropPosition::kAfter;
  }

  void OpenTabRowView::PerformExternalDrop(
      bool after,
      const ui::DropTargetEvent& event,
      ui::mojom::DragOperation& output_drag_op,
      std::unique_ptr<ui::LayerTreeOwner>) {
    output_drag_op =
        OpenExternalDropBesideTab(this, tab_.get(), event.data(), after)
            ? ui::mojom::DragOperation::kCopy
            : ui::mojom::DragOperation::kNone;
  }

}  // namespace ahoi::sidebar
