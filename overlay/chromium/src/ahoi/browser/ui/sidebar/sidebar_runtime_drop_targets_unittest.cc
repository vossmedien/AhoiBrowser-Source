// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_resize_area.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/test/bind.h"
#include "base/time/time.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi::sidebar {

namespace {

// Stands in for one pane's runtime tab row, which the composite split row only
// drives through the Views drop interface. Production panes additionally paint
// their own drop preview; this double records where the divider band resolved.
class RecordingPaneView final : public views::View {
 public:
  RecordingPaneView() = default;
  RecordingPaneView(const RecordingPaneView&) = delete;
  RecordingPaneView& operator=(const RecordingPaneView&) = delete;
  ~RecordingPaneView() override = default;

  bool GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) override {
    *formats |= ui::OSExchangeData::PICKLED_DATA;
    format_types->insert(drag::RuntimeSidebarTabDragFormat());
    return true;
  }

  bool CanDrop(const ui::OSExchangeData& data) override {
    return drag::ReadSidebarTabDragPayload(data).has_value();
  }

  void OnDragEntered(const ui::DropTargetEvent& event) override {
    ++entered_count_;
    last_drag_point_ = event.location();
  }

  int OnDragUpdated(const ui::DropTargetEvent& event) override {
    ++updated_count_;
    last_drag_point_ = event.location();
    return ui::DragDropTypes::DRAG_MOVE;
  }

  void OnDragExited() override { ++exited_count_; }

  views::View::DropCallback GetDropCallback(
      const ui::DropTargetEvent& event) override {
    return base::BindOnce(&RecordingPaneView::PerformDrop,
                          weak_ptr_factory_.GetWeakPtr(),
                          event.location());
  }

  int entered_count() const { return entered_count_; }
  int updated_count() const { return updated_count_; }
  int exited_count() const { return exited_count_; }
  const gfx::Point& last_drag_point() const { return last_drag_point_; }
  const std::optional<gfx::Point>& drop_point() const { return drop_point_; }

 private:
  void PerformDrop(const gfx::Point& point,
                   const ui::DropTargetEvent&,
                   ui::mojom::DragOperation& output_drag_op,
                   std::unique_ptr<ui::LayerTreeOwner>) {
    drop_point_ = point;
    output_drag_op = ui::mojom::DragOperation::kMove;
  }

  int entered_count_ = 0;
  int updated_count_ = 0;
  int exited_count_ = 0;
  gfx::Point last_drag_point_;
  std::optional<gfx::Point> drop_point_;
  base::WeakPtrFactory<RecordingPaneView> weak_ptr_factory_{this};
};

SidebarSplitResizeCallback AcceptResize() {
  return base::BindRepeating([](size_t, double, bool) { return true; });
}

ui::DropTargetEvent MakeDragEvent(const ui::OSExchangeData& data,
                                  const gfx::Point& point) {
  return ui::DropTargetEvent(data, gfx::PointF(point), gfx::PointF(point),
                             ui::DragDropTypes::DRAG_MOVE);
}

}  // namespace

class SidebarRuntimeDropTargetsTest : public views::ViewsTestBase {};

TEST_F(SidebarRuntimeDropTargetsTest,
       SplitPaneSelfDropOnlyDetachesAtItsOuterEdges) {
  EXPECT_TRUE(
      CanDetachRuntimeSplitPaneOnSelfDrop(true, OpenTabDropPosition::kBefore));
  EXPECT_TRUE(
      CanDetachRuntimeSplitPaneOnSelfDrop(true, OpenTabDropPosition::kAfter));
  EXPECT_FALSE(
      CanDetachRuntimeSplitPaneOnSelfDrop(true, OpenTabDropPosition::kSplit));
  EXPECT_FALSE(CanDetachRuntimeSplitPaneOnSelfDrop(
      true, OpenTabDropPosition::kPaneLeft));
  EXPECT_FALSE(CanDetachRuntimeSplitPaneOnSelfDrop(
      true, OpenTabDropPosition::kPaneRight));
  EXPECT_FALSE(
      CanDetachRuntimeSplitPaneOnSelfDrop(true, OpenTabDropPosition::kPaneTop));
  EXPECT_FALSE(CanDetachRuntimeSplitPaneOnSelfDrop(
      true, OpenTabDropPosition::kPaneBottom));
  EXPECT_FALSE(
      CanDetachRuntimeSplitPaneOnSelfDrop(false, OpenTabDropPosition::kBefore));
  EXPECT_FALSE(
      CanDetachRuntimeSplitPaneOnSelfDrop(false, OpenTabDropPosition::kAfter));
}

TEST_F(SidebarRuntimeDropTargetsTest, PaneDropPositionsRoundTripToSharedZones) {
  EXPECT_FALSE(IsPaneDropPosition(OpenTabDropPosition::kBefore));
  EXPECT_FALSE(IsPaneDropPosition(OpenTabDropPosition::kSplit));
  EXPECT_FALSE(IsPaneDropPosition(OpenTabDropPosition::kAfter));
  EXPECT_TRUE(IsPaneDropPosition(OpenTabDropPosition::kPaneLeft));
  EXPECT_TRUE(IsPaneDropPosition(OpenTabDropPosition::kPaneRight));
  EXPECT_TRUE(IsPaneDropPosition(OpenTabDropPosition::kPaneTop));
  EXPECT_TRUE(IsPaneDropPosition(OpenTabDropPosition::kPaneBottom));

  for (const split_drop::DropZone zone :
       {split_drop::DropZone::kLeft, split_drop::DropZone::kRight,
        split_drop::DropZone::kTop, split_drop::DropZone::kBottom}) {
    const OpenTabDropPosition position = OpenTabDropPositionForPaneZone(zone);
    EXPECT_TRUE(IsPaneDropPosition(position));
    const std::optional<split_drop::DropZone> round_trip =
        PaneDropZoneForPosition(position);
    ASSERT_TRUE(round_trip.has_value());
    EXPECT_EQ(zone, *round_trip);
  }
}

TEST_F(SidebarRuntimeDropTargetsTest,
       SplitSegmentUsesTheContentPaneZoneGeometry) {
  // A segment is one pane's tab strip, so its edges must mean exactly what the
  // same pane edge means for a content drop.
  const gfx::Rect segment(0, 0, 200, 120);
  const auto zone_at = [&segment](const gfx::Point& point) {
    return OpenTabPaneDropZone(point, segment);
  };
  ASSERT_TRUE(zone_at(gfx::Point(2, 60)).has_value());
  EXPECT_EQ(split_drop::DropZone::kLeft, *zone_at(gfx::Point(2, 60)));
  ASSERT_TRUE(zone_at(gfx::Point(198, 60)).has_value());
  EXPECT_EQ(split_drop::DropZone::kRight, *zone_at(gfx::Point(198, 60)));
  ASSERT_TRUE(zone_at(gfx::Point(100, 2)).has_value());
  EXPECT_EQ(split_drop::DropZone::kTop, *zone_at(gfx::Point(100, 2)));
  ASSERT_TRUE(zone_at(gfx::Point(100, 118)).has_value());
  EXPECT_EQ(split_drop::DropZone::kBottom, *zone_at(gfx::Point(100, 118)));
  EXPECT_FALSE(zone_at(gfx::Point(100, 60)).has_value());

  // The latched zone keeps the highlight stable just past the activation band.
  const std::optional<split_drop::DropZone> retained = OpenTabPaneDropZone(
      gfx::Point(78, 60), segment, split_drop::DropZone::kLeft);
  ASSERT_TRUE(retained.has_value());
  EXPECT_EQ(split_drop::DropZone::kLeft, *retained);
  EXPECT_FALSE(OpenTabPaneDropZone(gfx::Point(100, 60), segment,
                                   split_drop::DropZone::kLeft)
                   .has_value());
}

TEST_F(SidebarRuntimeDropTargetsTest,
       InsertionIndicatorIsTheTreeRingBandOnTheTargetedEdge) {
  // #105: open tabs use the #99 ring-and-stroke band instead of a tinted edge
  // zone with a bar. It is one ring tall, inset like the tree's root level and
  // stays inside the row so the row's clip never cuts the ring.
  const gfx::Rect row(0, 0, 240, 32);
  const int ring = SidebarTreeView::kInsertionRingDiameter;
  const int inset = visual_style::kSidebarTabRowHorizontalInset;

  const gfx::RectF before =
      GetOpenTabInsertionIndicatorBounds(row, /*after=*/false);
  EXPECT_EQ(gfx::RectF(inset, 0, 240 - 2 * inset, ring), before);

  const gfx::RectF after =
      GetOpenTabInsertionIndicatorBounds(row, /*after=*/true);
  EXPECT_EQ(gfx::RectF(inset, 32 - ring, 240 - 2 * inset, ring), after);

  // A split segment keeps its own x, so the stroke spans only that pane.
  const gfx::Rect segment(120, 0, 120, 32);
  EXPECT_EQ(gfx::RectF(120 + inset, 0, 120 - 2 * inset, ring),
            GetOpenTabInsertionIndicatorBounds(segment, /*after=*/false));

  // A row lower than the ring never paints outside itself.
  const gfx::RectF tiny =
      GetOpenTabInsertionIndicatorBounds(gfx::Rect(0, 0, 240, 4), true);
  EXPECT_EQ(0.0f, tiny.y());
  EXPECT_EQ(4.0f, tiny.height());
}

TEST_F(SidebarRuntimeDropTargetsTest,
       VerticalRowHysteresisNeverReinterpretsPanePositions) {
  constexpr int kRowHeight = 120;
  EXPECT_FALSE(KeepsOpenTabDropPosition(OpenTabDropPosition::kPaneLeft,
                                        OpenTabDropPosition::kBefore, 40,
                                        kRowHeight));
  EXPECT_FALSE(KeepsOpenTabDropPosition(OpenTabDropPosition::kBefore,
                                        OpenTabDropPosition::kPaneTop, 2,
                                        kRowHeight));
  // Ordinary rows keep their existing boundary hysteresis.
  EXPECT_TRUE(KeepsOpenTabDropPosition(OpenTabDropPosition::kBefore,
                                       OpenTabDropPosition::kSplit, 38,
                                       kRowHeight));
}

TEST_F(SidebarRuntimeDropTargetsTest,
       CompositePaneDragKeepsSavedOrRuntimeIdentity) {
  const base::Uuid saved_node_id = base::Uuid::GenerateRandomV4();
  ui::OSExchangeData saved_data;
  WriteOpenTabDragPayload(&saved_data, saved_node_id, 17, u"Saved");
  const std::optional<drag::SidebarTabDragPayload> saved_payload =
      drag::ReadSidebarTabDragPayload(saved_data);
  ASSERT_TRUE(saved_payload.has_value());
  EXPECT_EQ(saved_node_id, saved_payload->saved_node_id);
  EXPECT_FALSE(saved_payload->runtime_tab_handle.has_value());

  ui::OSExchangeData runtime_data;
  WriteOpenTabDragPayload(&runtime_data, std::nullopt, 17, u"Temporary");
  const std::optional<drag::SidebarTabDragPayload> runtime_payload =
      drag::ReadSidebarTabDragPayload(runtime_data);
  ASSERT_TRUE(runtime_payload.has_value());
  EXPECT_FALSE(runtime_payload->saved_node_id.has_value());
  EXPECT_EQ(17, runtime_payload->runtime_tab_handle);
}

// #78 P313 and #79: the open-tabs area opens a new tab on a double click in
// its empty part and opens foreign links even with no tab drag in progress.
// The clicks go through RootView, which marks a double click only for the
// View that handled the first click.
TEST_F(SidebarRuntimeDropTargetsTest, OpenTabsAreaTakesDoubleClickAndLinks) {
  std::unique_ptr<views::Widget> widget =
      CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  widget->SetSize(gfx::Size(200, 100));
  views::View* area = widget->SetContentsView(CreateOpenTabsDropTargetView(
      base::BindRepeating([](const base::Uuid&) { return true; })));
  widget->Show();
  views::View* root = widget->GetRootView();
  const gfx::Point point(10, 50);
  const auto mouse = [&point](ui::EventType type, int flags) {
    return ui::MouseEvent(type, point, point, base::TimeTicks::Now(), flags,
                          ui::EF_LEFT_MOUSE_BUTTON);
  };
  ui::OSExchangeData link;
  link.SetURL(GURL("https://example.org/"), u"Beispiel");
  // Without the host's actions the area keeps today's behavior.
  EXPECT_FALSE(area->CanDrop(link));
  EXPECT_FALSE(root->OnMousePressed(
      mouse(ui::EventType::kMousePressed, ui::EF_LEFT_MOUSE_BUTTON)));

  int new_tabs = 0;
  int drops = 0;
  OpenTabsAreaActions actions;
  actions.open_new_tab = base::BindLambdaForTesting([&] { ++new_tabs; });
  actions.drop_external =
      base::BindLambdaForTesting([&](const ui::OSExchangeData&) {
        ++drops;
        return true;
      });
  SetOpenTabsAreaActions(area, std::move(actions));

  EXPECT_TRUE(root->OnMousePressed(
      mouse(ui::EventType::kMousePressed, ui::EF_LEFT_MOUSE_BUTTON)));
  root->OnMouseReleased(
      mouse(ui::EventType::kMouseReleased, ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_EQ(0, new_tabs);
  EXPECT_TRUE(root->OnMousePressed(
      mouse(ui::EventType::kMousePressed,
            ui::EF_LEFT_MOUSE_BUTTON | ui::EF_IS_DOUBLE_CLICK)));
  root->OnMouseReleased(
      mouse(ui::EventType::kMouseReleased, ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_EQ(1, new_tabs);

  EXPECT_TRUE(area->CanDrop(link));
  const ui::DropTargetEvent event = MakeDragEvent(link, point);
  EXPECT_EQ(ui::DragDropTypes::DRAG_COPY, area->OnDragUpdated(event));
  views::View::DropCallback drop = area->GetDropCallback(event);
  ASSERT_TRUE(drop);
  ui::mojom::DragOperation operation = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, operation, nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kCopy, operation);
  EXPECT_EQ(1, drops);
}

TEST_F(SidebarRuntimeDropTargetsTest,
       OpenTabsTargetPaintsOnlyWhileHoveredAndDoesNotAffectNewGroup) {
  auto target = CreateOpenTabsDropTargetView(
      base::BindRepeating([](const base::Uuid&) { return true; }));
  auto new_group = CreateNewGroupDropTargetViewForTesting(u"Neue Gruppe");
  SetNewGroupDropTargetVisible(new_group.get(), true);

  EXPECT_FALSE(IsOpenTabsDropTargetAcceptingTabForTesting(target.get()));
  EXPECT_FALSE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_EQ(nullptr, target->GetBackground());
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            target->GetPreferredSize().height());

  SetOpenTabsDropTargetAcceptingTab(target.get(), true);
  EXPECT_TRUE(IsOpenTabsDropTargetAcceptingTabForTesting(target.get()));
  EXPECT_FALSE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_EQ(nullptr, target->GetBackground());
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            target->GetPreferredSize().height());

  ui::OSExchangeData drag_data;
  ui::DropTargetEvent drag_event(drag_data, gfx::PointF(), gfx::PointF(),
                                 ui::DragDropTypes::DRAG_MOVE);
  target->OnDragEntered(drag_event);
  EXPECT_TRUE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_NE(nullptr, target->GetBackground());
  target->OnDragExited();
  EXPECT_FALSE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_EQ(nullptr, target->GetBackground());

  SetOpenTabsDropTargetAcceptingTab(target.get(), false);
  EXPECT_FALSE(IsOpenTabsDropTargetAcceptingTabForTesting(target.get()));
  EXPECT_FALSE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_EQ(nullptr, target->GetBackground());
  EXPECT_EQ(visual_style::kSidebarTabRowHeight,
            target->GetPreferredSize().height());

  // The saved/open targets have independent presentation state. Toggling this
  // surface must not hide or disable the New Group hit target during the same
  // native drag.
  EXPECT_TRUE(new_group->GetVisible());
  EXPECT_TRUE(new_group->GetCanProcessEventsWithinSubtree());
}

TEST_F(SidebarRuntimeDropTargetsTest,
       OpenTabsTargetAcceptsOnlyValidatedRuntimeSplitPayload) {
  auto target = CreateOpenTabsDropTargetView(
      base::BindRepeating([](const drag::SidebarTabDragPayload& payload) {
        return payload.runtime_tab_handle == 17;
      }),
      base::BindRepeating(
          [](const drag::SidebarTabDragPayload& payload) {
            return payload.runtime_tab_handle == 17;
          }));
  SetOpenTabsDropTargetAcceptingTab(target.get(), true);

  ui::OSExchangeData accepted_data;
  WriteOpenTabDragPayload(&accepted_data, std::nullopt, 17, u"Split pane");
  ui::DropTargetEvent accepted_event(
      accepted_data, gfx::PointF(), gfx::PointF(),
      ui::DragDropTypes::DRAG_MOVE);
  EXPECT_TRUE(target->CanDrop(accepted_data));
  target->OnDragEntered(accepted_event);
  EXPECT_TRUE(IsOpenTabsDropTargetHighlightedForTesting(target.get()));
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            target->OnDragUpdated(accepted_event));
  EXPECT_FALSE(target->GetDropCallback(accepted_event).is_null());

  ui::OSExchangeData rejected_data;
  WriteOpenTabDragPayload(&rejected_data, std::nullopt, 23, u"Single tab");
  ui::DropTargetEvent rejected_event(
      rejected_data, gfx::PointF(), gfx::PointF(),
      ui::DragDropTypes::DRAG_MOVE);
  EXPECT_FALSE(target->CanDrop(rejected_data));
  EXPECT_EQ(ui::DragDropTypes::DRAG_NONE,
            target->OnDragUpdated(rejected_event));
  EXPECT_TRUE(target->GetDropCallback(rejected_event).is_null());
}

TEST_F(SidebarRuntimeDropTargetsTest,
       NewGroupFadeLayerIsTransparentAndBorderless) {
  auto target = CreateNewGroupDropTargetViewForTesting(u"Neue Gruppe");

  ASSERT_NE(nullptr, target->layer());
  EXPECT_FALSE(target->layer()->fills_bounds_opaquely());
  EXPECT_EQ(nullptr, target->GetBorder());
  EXPECT_FALSE(target->GetVisible());
  EXPECT_FALSE(target->GetCanProcessEventsWithinSubtree());
  EXPECT_EQ(visual_style::kSidebarActionCellHeight,
            target->GetPreferredSize().height());

  SetNewGroupDropTargetVisible(target.get(), true);
  EXPECT_TRUE(target->GetVisible());
  EXPECT_TRUE(target->GetCanProcessEventsWithinSubtree());
  EXPECT_EQ(nullptr, target->GetBorder());
  EXPECT_EQ(visual_style::kSidebarActionCellHeight,
            target->GetPreferredSize().height());

  SetNewGroupDropTargetVisible(target.get(), false);
  EXPECT_FALSE(target->GetVisible());
  EXPECT_FALSE(target->GetCanProcessEventsWithinSubtree());
  EXPECT_EQ(0.0f, target->layer()->opacity());
  EXPECT_EQ(visual_style::kSidebarActionCellHeight,
            target->GetPreferredSize().height());
}

TEST_F(SidebarRuntimeDropTargetsTest,
       NewGroupOverlaysWorkspaceWithoutChangingGeometry) {
  views::View host;
  host.SetBounds(0, 0, 320, visual_style::kSidebarActionCellHeight);
  host.SetLayoutManager(std::make_unique<views::FillLayout>());

  auto workspace = std::make_unique<views::View>();
  workspace->SetPreferredSize(
      gfx::Size(0, visual_style::kSidebarActionCellHeight));
  views::View* const workspace_ptr = host.AddChildView(std::move(workspace));
  auto target = CreateNewGroupDropTargetViewForTesting(u"Neue Gruppe");
  views::View* const target_ptr = target.get();
  host.AddChildView(std::move(target));
  host.DeprecatedLayoutImmediately();

  const gfx::Rect stable_workspace_bounds = workspace_ptr->bounds();
  EXPECT_EQ(gfx::Rect(0, 0, 320, visual_style::kSidebarActionCellHeight),
            stable_workspace_bounds);
  SetNewGroupDropTargetVisible(target_ptr, true);
  host.DeprecatedLayoutImmediately();

  EXPECT_TRUE(workspace_ptr->GetVisible());
  EXPECT_TRUE(workspace_ptr->GetCanProcessEventsWithinSubtree());
  EXPECT_EQ(stable_workspace_bounds, workspace_ptr->bounds());
  EXPECT_EQ(stable_workspace_bounds, target_ptr->bounds());
  EXPECT_TRUE(target_ptr->GetCanProcessEventsWithinSubtree());

  SetNewGroupDropTargetVisible(target_ptr, false);
  EXPECT_FALSE(target_ptr->GetVisible());
  EXPECT_EQ(stable_workspace_bounds, workspace_ptr->bounds());
}

TEST_F(SidebarRuntimeDropTargetsTest, SplitRowDividerBandReachesPaneZone) {
  auto first = std::make_unique<RecordingPaneView>();
  auto second = std::make_unique<RecordingPaneView>();
  RecordingPaneView* const leading = first.get();
  RecordingPaneView* const trailing = second.get();
  std::vector<std::unique_ptr<views::View>> panes;
  panes.push_back(std::move(first));
  panes.push_back(std::move(second));

  auto row = CreateOpenTabSplitRowView(
      std::move(panes),
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide,
                                     0.5),
      AcceptResize());
  row->SetBoundsRect(gfx::Rect(0, 0, 210, 36));
  row->DeprecatedLayoutImmediately();

  ASSERT_EQ(0, leading->bounds().x());
  ASSERT_EQ(104, leading->bounds().width());
  ASSERT_EQ(106, trailing->bounds().x());
  ASSERT_EQ(104, trailing->bounds().width());
  const int divider = (leading->bounds().right() + trailing->bounds().x()) / 2;
  ASSERT_EQ(105, divider);

  // The resize surface stays the topmost pointer target so the resize gesture
  // is unchanged, but it reports no drop formats and therefore never claims
  // the tab drag that DropHelper resolves to this row.
  SidebarSplitResizeArea* resize_area = nullptr;
  for (views::View* child : row->children()) {
    if (auto* area = views::AsViewClass<SidebarSplitResizeArea>(child)) {
      resize_area = area;
    }
  }
  ASSERT_NE(nullptr, resize_area);
  ASSERT_TRUE(resize_area->GetVisible());
  // The resize surface covers the whole divider band, including both points
  // the test drags over, so resolving the drop to a pane cannot depend on it
  // refusing the pointer.
  EXPECT_TRUE(resize_area->bounds().Contains(gfx::Point(divider - 1, 18)));
  EXPECT_TRUE(resize_area->bounds().Contains(gfx::Point(divider + 1, 18)));
  int formats = 0;
  std::set<ui::ClipboardFormatType> format_types;
  EXPECT_FALSE(resize_area->GetDropFormats(&formats, &format_types));

  ui::OSExchangeData drag_data;
  WriteOpenTabDragPayload(&drag_data, std::nullopt, 17, u"Split pane");
  ASSERT_TRUE(row->CanDrop(drag_data));

  const gfx::Point in_band(divider - 1, 18);
  row->OnDragEntered(MakeDragEvent(drag_data, in_band));
  EXPECT_EQ(1, leading->entered_count());
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            row->OnDragUpdated(MakeDragEvent(drag_data, in_band)));
  EXPECT_EQ(1, leading->updated_count());
  EXPECT_EQ(0, trailing->updated_count());
  EXPECT_EQ(in_band, leading->last_drag_point());

  const gfx::Point past_divider(divider + 1, 18);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            row->OnDragUpdated(MakeDragEvent(drag_data, past_divider)));
  EXPECT_EQ(1, leading->updated_count());
  EXPECT_EQ(1, trailing->updated_count());
  EXPECT_EQ(gfx::Point(0, 18), trailing->last_drag_point());
  // Crossing the divider ends the leading pane's preview; DropHelper keeps
  // this row as the target and would never send that exit itself.
  EXPECT_EQ(1, leading->exited_count());

  const ui::DropTargetEvent drop_event = MakeDragEvent(drag_data, past_divider);
  views::View::DropCallback drop = row->GetDropCallback(drop_event);
  ASSERT_FALSE(drop.is_null());
  auto output_drag_op = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(drop_event, output_drag_op, nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_drag_op);
  ASSERT_TRUE(trailing->drop_point().has_value());
  EXPECT_EQ(gfx::Point(0, 18), *trailing->drop_point());
  EXPECT_FALSE(leading->drop_point().has_value());

  row->OnDragExited();
  EXPECT_GE(trailing->exited_count(), 1);
  EXPECT_GE(leading->exited_count(), 1);
}

TEST_F(SidebarRuntimeDropTargetsTest,
       StackedSplitRowDividerBandReachesPaneZone) {
  auto first = std::make_unique<RecordingPaneView>();
  auto second = std::make_unique<RecordingPaneView>();
  RecordingPaneView* const leading = first.get();
  RecordingPaneView* const trailing = second.get();
  std::vector<std::unique_ptr<views::View>> panes;
  panes.push_back(std::move(first));
  panes.push_back(std::move(second));

  auto row = CreateOpenTabSplitRowView(
      std::move(panes),
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kStacked, 0.5),
      AcceptResize());
  row->SetBoundsRect(gfx::Rect(0, 0, 210, 100));
  row->DeprecatedLayoutImmediately();

  ASSERT_EQ(0, leading->bounds().y());
  ASSERT_EQ(49, leading->bounds().height());
  ASSERT_EQ(51, trailing->bounds().y());
  const int divider = (leading->bounds().bottom() + trailing->bounds().y()) / 2;
  ASSERT_EQ(50, divider);

  ui::OSExchangeData drag_data;
  WriteOpenTabDragPayload(&drag_data, std::nullopt, 17, u"Split pane");
  ASSERT_TRUE(row->CanDrop(drag_data));

  const gfx::Point above_divider(100, divider - 1);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            row->OnDragUpdated(MakeDragEvent(drag_data, above_divider)));
  EXPECT_EQ(1, leading->updated_count());
  EXPECT_EQ(0, trailing->updated_count());
  EXPECT_EQ(above_divider, leading->last_drag_point());

  const gfx::Point below_divider(100, divider + 1);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE,
            row->OnDragUpdated(MakeDragEvent(drag_data, below_divider)));
  EXPECT_EQ(1, trailing->updated_count());
  EXPECT_EQ(gfx::Point(100, 0), trailing->last_drag_point());

  const ui::DropTargetEvent drop_event =
      MakeDragEvent(drag_data, below_divider);
  views::View::DropCallback drop = row->GetDropCallback(drop_event);
  ASSERT_FALSE(drop.is_null());
  auto output_drag_op = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(drop_event, output_drag_op, nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, output_drag_op);
  ASSERT_TRUE(trailing->drop_point().has_value());
  EXPECT_EQ(gfx::Point(100, 0), *trailing->drop_point());
}

}  // namespace ahoi::sidebar
