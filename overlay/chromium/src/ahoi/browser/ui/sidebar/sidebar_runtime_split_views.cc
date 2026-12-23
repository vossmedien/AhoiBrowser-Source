// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstddef>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_paint.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_resize_area.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {
namespace {

// A live Chromium split is one visual row in the sidebar as well. Temporary
// panes and mixed saved/temporary collections live in this composite runtime
// representation, following SplitTabData rather than inferring membership
// from adjacency in TabStripModel.
class OpenTabSplitRowView final : public views::View {
  METADATA_HEADER(OpenTabSplitRowView, views::View)

 public:
  OpenTabSplitRowView(std::vector<std::unique_ptr<views::View>> tabs,
                      split_tabs::SplitTabVisualData visual_data,
                      SidebarSplitResizeCallback resize_callback)
      : visual_data_(std::move(visual_data)),
        resize_callback_(std::move(resize_callback)) {
    CHECK_GE(tabs.size(), 2u);
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    for (auto& tab : tabs) {
      views::View* const pane = AddChildView(std::move(tab));
      // Production panes are runtime tab rows, which drop their own rounded
      // surface for the shared group chrome. Any other drop-capable pane still
      // resolves through the same Views drag interface used below.
      SetOpenTabSplitSegmentPresentation(pane);
      pane_views_.push_back(pane);
    }
  }

  OpenTabSplitRowView(const OpenTabSplitRowView&) = delete;
  OpenTabSplitRowView& operator=(const OpenTabSplitRowView&) = delete;
  ~OpenTabSplitRowView() override = default;

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const auto density = appearance::GetSidebarDensityMetricsForView(this);
    return gfx::Size(0, GetSplitRowPreferredHeight(
        pane_views_.size(), visual_data_, density.row_height,
        density.split_pane_minimum_height));
  }

  void Layout(PassKey) override {
    const int count = static_cast<int>(pane_views_.size());
    if (count == 0) {
      return;
    }
    const gfx::Rect bounds = GetContentsBounds();
    std::vector<gfx::Rect> pane_bounds;
    pane_bounds.reserve(count);
    for (int index = 0; index < count; ++index) {
      pane_bounds.push_back(
          GetSplitSegmentBounds(bounds, index, count, visual_data_));
      pane_views_[index]->SetBoundsRect(pane_bounds.back());
    }
    const gfx::RectF paint_bounds = GetSidebarSplitSurfaceBounds(*this, bounds);
    SkPathBuilder clip_builder;
    clip_builder.addRRect(SkRRect::MakeRectXY(gfx::RectFToSkRect(paint_bounds),
                                              visual_style::kSidebarTabCornerRadius,
                                              visual_style::kSidebarTabCornerRadius));
    SetClipPath(clip_builder.detach());

    const std::vector<SidebarSplitDivider> dividers = GetSidebarSplitDividers(
        bounds, pane_bounds, paint_bounds, visual_data_);
    while (resize_areas_.size() < dividers.size()) {
      resize_areas_.push_back(
          AddChildView(std::make_unique<SidebarSplitResizeArea>(
              dividers[resize_areas_.size()],
              base::BindRepeating(&OpenTabSplitRowView::ResizeSplit,
                                  base::Unretained(this)))));
    }
    while (resize_areas_.size() > dividers.size() &&
           !resize_areas_.back()->is_resizing()) {
      RemoveChildViewT(resize_areas_.back());
      resize_areas_.pop_back();
    }
    for (size_t index = 0;
         index < std::min(resize_areas_.size(), dividers.size()); ++index) {
      resize_areas_[index]->UpdateConfiguration(
          dividers[index],
          base::BindRepeating(&OpenTabSplitRowView::ResizeSplit,
                              base::Unretained(this)));
      resize_areas_[index]->SetBoundsRect(
          GetSidebarSplitDividerHitBounds(dividers[index]));
      resize_areas_[index]->SetVisible(!resize_callback_.is_null());
    }
    // Areas are appended after the panes, so they already stay
    // on top. Reordering here would invalidate the layout from within itself
    // and never settle with two or more dividers.
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    views::View::OnPaintBackground(canvas);
    std::vector<SidebarSplitPane> panes;
    panes.reserve(pane_views_.size());
    for (const views::View* pane : pane_views_) {
      panes.push_back({pane->GetMirroredBounds(), IsOpenTabRowActive(pane)});
    }
    PaintSidebarSplitSurface(
        canvas, *this, GetSidebarSplitSurfaceBounds(*this, GetContentsBounds()),
        panes);
  }

  // A split row is one visual row, so the divider band must resolve to a pane
  // instead of ending in no target. SidebarSplitResizeArea stays the topmost
  // pointer surface for the resize gesture and reports no drop formats, so
  // DropHelper walks up to this row and the band keeps working.
  bool GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) override {
    *formats |= ui::OSExchangeData::PICKLED_DATA;
    format_types->insert(drag::SavedSidebarTabDragFormat());
    format_types->insert(drag::RuntimeSidebarTabDragFormat());
    return true;
  }

  bool CanDrop(const ui::OSExchangeData& data) override {
    for (views::View* const pane : pane_views_) {
      if (pane->CanDrop(data)) {
        return true;
      }
    }
    return false;
  }

  void OnDragEntered(const ui::DropTargetEvent& event) override {
    views::View* const pane =
        PaneForPoint(event.location());
    if (!pane) {
      return;
    }
    SwitchDragPane(pane);
    pane->OnDragEntered(PaneEvent(*pane, event));
  }

  int OnDragUpdated(const ui::DropTargetEvent& event) override {
    views::View* const pane =
        PaneForPoint(event.location());
    if (!pane) {
      return ui::DragDropTypes::DRAG_NONE;
    }
    // Crossing the divider keeps DropHelper on this row, so the pane pointed
    // at before has to receive the exit it would otherwise never see.
    SwitchDragPane(pane);
    return pane->OnDragUpdated(PaneEvent(*pane, event));
  }

  void OnDragExited() override {
    drag_pane_ = nullptr;
    for (views::View* const pane : pane_views_) {
      pane->OnDragExited();
    }
  }

  views::View::DropCallback GetDropCallback(
      const ui::DropTargetEvent& event) override {
    views::View* const pane =
        PaneForPoint(event.location());
    if (!pane) {
      return {};
    }
    const ui::DropTargetEvent pane_event = PaneEvent(*pane, event);
    views::View::DropCallback pane_callback = pane->GetDropCallback(pane_event);
    if (pane_callback.is_null()) {
      return {};
    }
    // DropHelper invokes the callback with the coordinates of this row, so the
    // pane callback is rebound to the event it actually classified.
    return base::BindOnce(&OpenTabSplitRowView::RunPaneDrop,
                          std::move(pane_callback), pane_event);
  }

 private:
  bool ResizeSplit(size_t divider_index, double ratio, bool done_resizing) {
    if (!resize_callback_ ||
        !resize_callback_.Run(divider_index, ratio, done_resizing)) {
      return false;
    }
    const bool accepted = divider_index == 0
                              ? visual_data_.set_split_ratio(ratio)
                              : visual_data_.set_secondary_split_ratio(ratio);
    if (!accepted) {
      return false;
    }
    InvalidateLayout();
    SchedulePaint();
    return true;
  }

  // The pane a pointer belongs to. Points inside the shared divider band sit
  // in the gap between two panes, so the nearest pane decides: along the
  // primary split axis for a two-pane split, while a grid needs both axes to
  // keep the row or column the pointer is in. An exact tie on the divider
  // stays with the leading pane.
  views::View* PaneForPoint(const gfx::Point& point) const {
    views::View* nearest = nullptr;
    int nearest_distance = 0;
    for (views::View* const pane : pane_views_) {
      const int distance = pane->bounds().ManhattanDistanceToPoint(point);
      if (!nearest || distance < nearest_distance) {
        nearest = pane;
        nearest_distance = distance;
      }
    }
    return nearest;
  }

  ui::DropTargetEvent PaneEvent(const views::View& pane,
                                const ui::DropTargetEvent& event) const {
    return ui::DropTargetEvent(
        event.data(),
        gfx::PointF(event.location().x() - pane.bounds().x(),
                    event.location().y() - pane.bounds().y()),
        gfx::PointF(event.root_location()), event.source_operations());
  }

  void SwitchDragPane(views::View* pane) {
    if (drag_pane_ == pane) {
      return;
    }
    if (drag_pane_) {
      drag_pane_->OnDragExited();
    }
    drag_pane_ = pane;
  }

  static void RunPaneDrop(
      views::View::DropCallback callback,
      const ui::DropTargetEvent& pane_event,
      const ui::DropTargetEvent&,
      ui::mojom::DragOperation& output_drag_op,
      std::unique_ptr<ui::LayerTreeOwner> drag_image_layer_owner) {
    std::move(callback).Run(pane_event, output_drag_op,
                            std::move(drag_image_layer_owner));
  }

  split_tabs::SplitTabVisualData visual_data_;
  const SidebarSplitResizeCallback resize_callback_;
  std::vector<raw_ptr<views::View>> pane_views_;
  raw_ptr<views::View> drag_pane_ = nullptr;
  std::vector<raw_ptr<SidebarSplitResizeArea>> resize_areas_;
};

BEGIN_METADATA(OpenTabSplitRowView)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateOpenTabSplitRowView(
    std::vector<std::unique_ptr<views::View>> tabs,
    split_tabs::SplitTabVisualData visual_data,
    SidebarSplitResizeCallback resize_callback) {
  return std::make_unique<OpenTabSplitRowView>(
      std::move(tabs), std::move(visual_data), std::move(resize_callback));
}

}  // namespace ahoi::sidebar
