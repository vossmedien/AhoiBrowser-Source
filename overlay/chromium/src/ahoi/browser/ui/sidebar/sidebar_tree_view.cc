// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"

#include <algorithm>
#include <limits>
#include <set>
#include <tuple>
#include <unordered_set>
#include <utility>

#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_layout.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/numerics/safe_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/drag_utils.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

void PaintSidebarInsertionIndicator(gfx::Canvas* canvas,
                                    SkColor color,
                                    const gfx::RectF& bounds,
                                    bool ring_on_right) {
  constexpr float kRingDiameter = SidebarTreeView::kInsertionRingDiameter;
  constexpr float kStroke = 2.0f;
  if (bounds.width() < kRingDiameter || bounds.height() <= 0) {
    return;
  }
  const float center_y = bounds.CenterPoint().y();
  const float ring_center_x = ring_on_right
                                  ? bounds.right() - kRingDiameter / 2.0f
                                  : bounds.x() + kRingDiameter / 2.0f;
  cc::PaintFlags ring;
  ring.setAntiAlias(true);
  ring.setStyle(cc::PaintFlags::kStroke_Style);
  ring.setStrokeWidth(kStroke);
  ring.setColor(color);
  canvas->DrawCircle(gfx::PointF(ring_center_x, center_y),
                     (kRingDiameter - kStroke) / 2.0f, ring);

  const float line_width = bounds.width() - kRingDiameter;
  if (line_width <= 0) {
    return;
  }
  const gfx::RectF line(ring_on_right ? bounds.x() : bounds.x() + kRingDiameter,
                        center_y - kStroke / 2.0f, line_width, kStroke);
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setStyle(cc::PaintFlags::kFill_Style);
  fill.setColor(color);
  canvas->DrawRoundRect(line, kStroke / 2.0f, fill);
}

namespace {

// Paint-only overlay; its bounds are the stabilized semantic slot computed by
// SidebarTreeView::UpdateInsertionMarker(). The canvas is mirrored for RTL so
// the ring always leads.
class InsertionMarkerView final : public views::View {
  METADATA_HEADER(InsertionMarkerView, views::View)

 public:
  InsertionMarkerView() {
    SetFlipCanvasOnPaintForRTLUI(true);
    SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetIsIgnored(true);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    PaintSidebarInsertionIndicator(
        canvas, GetColorProvider()->GetColor(visual_style::kAccent),
        gfx::RectF(GetLocalBounds()), /*ring_on_right=*/false);
  }
};

BEGIN_METADATA(InsertionMarkerView)
END_METADATA

}  // namespace

SidebarTreeView::SidebarTreeView(SidebarTreeController* controller,
                                 SidebarTreeViewDelegate* delegate,
                                 std::u16string accessible_name,
                                 std::u16string split_with_prefix)
    : controller_(controller),
      delegate_(delegate),
      split_with_prefix_(std::move(split_with_prefix)) {
  CHECK(controller_);
  CHECK(!accessible_name.empty());
  CHECK(!split_with_prefix_.empty());
  SetFocusBehavior(FocusBehavior::ALWAYS);
  set_context_menu_controller(this);
  views::FocusRing::Install(this);
  views::FocusRing::Get(this)->SetColorId(visual_style::kAccent);
  GetViewAccessibility().SetRole(ax::mojom::Role::kTree);
  GetViewAccessibility().SetName(accessible_name);
  GetViewAccessibility().SetIsVertical(true);
  GetViewAccessibility().SetReadOnly(true);
  preferred_height_animation_.SetSlideDuration(
      visual_style::kTreeMotionDuration);
  row_bounds_animator_.SetAnimationDuration(visual_style::kTreeMotionDuration);
  row_bounds_animator_.AddObserver(this);
  // This paint-only child is deliberately outside materialized_rows_. It is
  // the only before/after indicator (#99): rows no longer paint an edge zone.
  insertion_marker_ = AddChildView(std::make_unique<InsertionMarkerView>());
  insertion_marker_->SetVisible(false);
  drop_ghost_ = AddChildView(std::make_unique<views::Label>());
  drop_ghost_->SetVisible(false);
  drop_ghost_->SetCanProcessEventsWithinSubtree(false);
  drop_ghost_->GetViewAccessibility().SetIsIgnored(true);
  SynchronizeSearchContextGroups();
  last_visual_height_ = GetVisualRowsHeight(BuildVisualRows());
  model().AddObserver(this);
}

SidebarTreeView::~SidebarTreeView() {
  row_bounds_animator_.RemoveObserver(this);
  model().RemoveObserver(this);
  set_context_menu_controller(nullptr);
  for (auto& entry : materialized_rows_) {
    entry.second->set_drag_controller(nullptr);
  }
  for (const auto& row : recycled_rows_) {
    row->set_drag_controller(nullptr);
  }
}

// static
std::unique_ptr<views::ScrollView> SidebarTreeView::CreateScrollView(
    std::unique_ptr<SidebarTreeView> tree_view) {
  CHECK(tree_view);
  auto scroll_view = std::make_unique<views::ScrollView>();
  // The owning sidebar surface supplies the themed opaque/glass background.
  // Keeping this scroll container transparent avoids painting a second full
  // grey slab above the backdrop.
  scroll_view->SetBackground(nullptr);
  scroll_view->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll_view->SetDrawOverflowIndicator(false);
  scroll_view->SetContents(std::move(tree_view));
  return scroll_view;
}

SidebarTreeRowView* SidebarTreeView::GetMaterializedRowForTesting(
    const base::Uuid& node_id) const {
  auto row = materialized_rows_.find(node_id);
  return row == materialized_rows_.end() ? nullptr : row->second.get();
}

void SidebarTreeView::SynchronizeRowsForTesting(
    const gfx::Rect& visible_bounds) {
  SynchronizeRows(visible_bounds);
}

std::optional<SidebarTreeView::DropIndicator>
SidebarTreeView::CalculateDropIndicatorForTesting(
    const base::Uuid& source_node_id,
    const gfx::Point& point,
    SidebarTreeController::DropOperation operation) {
  const std::vector<VisualRow> visual_rows = BuildVisualRows();
  std::optional<DropIndicator> probe =
      BuildDropProbe(source_node_id, point, operation, visual_rows);
  return probe.has_value() ? CalculateDropIndicator(std::move(*probe))
                           : std::nullopt;
}

void SidebarTreeView::OnRowPressed(SidebarTreeRowView* row,
                                   const ui::MouseEvent& /*event*/,
                                   bool disclosure_hit) {
  CHECK(row);
  pressed_node_id_ = row->node_id();
  if (editing_node_id_.has_value() && editing_node_id_ != row->node_id()) {
    CancelRename();
  }
  RequestFocus();
}

void SidebarTreeView::OnRowReleased(SidebarTreeRowView* row,
                                    const ui::MouseEvent& event,
                                    bool disclosure_hit) {
  CHECK(row);
  const std::optional<base::Uuid> pressed_node_id =
      std::exchange(pressed_node_id_, std::nullopt);
  if (!pressed_node_id.has_value() || !event.IsLeftMouseButton() ||
      *pressed_node_id != row->node_id() ||
      !row->GetLocalBounds().Contains(event.location())) {
    return;
  }
  if (!disclosure_hit && HandleMultiSelectClick(*pressed_node_id, event)) {
    return;
  }
  const tab_tree::TreeNode* node = model().GetNode(*pressed_node_id);
  if ((disclosure_hit ||
       (node && node->type == tab_tree::TreeNodeType::kFolder &&
        event.GetClickCount() == 1)) &&
      node && node->type == tab_tree::TreeNodeType::kFolder) {
    if (model().is_search_projection_active()) {
      std::ignore = controller_->SelectNode(*pressed_node_id);
      if (delegate_) {
        delegate_->ActivateFolderSearchResult(*node);
      }
      return;
    }
    if (!disclosure_hit) {
      std::ignore = controller_->SelectNode(*pressed_node_id);
    }
    // Model updates and row rebinding are deliberately coalesced. A click can
    // therefore arrive while the recycled row still reflects the previous
    // frame. The model is authoritative for the toggle direction.
    if (model().IsExpanded(*pressed_node_id)) {
      std::ignore = controller_->CollapseNode(*pressed_node_id);
    } else {
      const auto result = controller_->ExpandNode(*pressed_node_id);
      if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
        delegate_->OnMutationFailed(result);
      }
    }
    return;
  }
  if (node && node->type == tab_tree::TreeNodeType::kSavedPage &&
      event.GetClickCount() == 1) {
    if (controller_->SelectNode(*pressed_node_id)) {
      ActivateSelectedNode();
    }
  }
}

void SidebarTreeView::OnRowTrailingAction(SidebarTreeRowView* row) {
  CHECK(row && row->is_bound());
  if (delegate_) {
    delegate_->PerformSavedPageTrailingAction(row->node_id());
  }
}

void SidebarTreeView::OnRowHoverChanged(SidebarTreeRowView* row, bool hovered) {
  if (!delegate_ || !row || !row->is_bound()) {
    return;
  }
  if (row->is_folder()) {
    delegate_->OnFolderHoverChanged(row->node_id(), row, hovered);
  } else {
    delegate_->OnSavedPageHoverChanged(row->node_id(), row, hovered);
  }
}

std::vector<gfx::ImageSkia> SidebarTreeView::GetSavedPageDragThumbnailsForNode(
    const base::Uuid& node_id) const {
  return delegate_ ? delegate_->GetSavedPageDragThumbnails(node_id)
                   : std::vector<gfx::ImageSkia>();
}

bool SidebarTreeView::OnRowAccessibilityFocused(SidebarTreeRowView* row) {
  CHECK(row && row->is_bound());
  if (!controller_->SelectNode(row->node_id())) {
    return false;
  }
  RequestFocus();
  return true;
}

bool SidebarTreeView::OnRowAccessibilityActivated(SidebarTreeRowView* row) {
  CHECK(row && row->is_bound());
  if (!controller_->SelectNode(row->node_id())) {
    return false;
  }
  ActivateSelectedNode();
  return true;
}

void SidebarTreeView::OnRowDragDone() {
  pressed_node_id_.reset();
  CancelFolderAutoExpand();
  if (delegate_) {
    delegate_->OnSidebarDragStateChanged(std::nullopt);
  }
  // A removed/folded drag source stays parented until Views clears InDrag().
  // Reconcile only after the native callback returns, never from inside it.
  ScheduleVisibleBoundsSynchronization();
}

void SidebarTreeView::OnSplitGroupsChanged() {
  // #138: this runs on every runtime refresh, including hover-driven ones. A
  // tree-wide paint re-records every row title, so repaint the shared split
  // surfaces only when the materialized split groups actually changed.
  const std::vector<std::vector<base::Uuid>> previous_split_groups =
      materialized_split_clip_groups_;
  SynchronizeSearchContextGroups();
  last_drop_probe_.reset();
  SetDropIndicator(std::nullopt);
  HandleVisualLayoutChanged();
  ScheduleSynchronization(/*preferred_size_changed=*/true);
  // A deferred synchronization has not rebuilt the groups yet; stay
  // conservative and repaint as before in that case.
  if (in_batch_update_ || synchronization_pending_ ||
      materialized_split_clip_groups_ != previous_split_groups) {
    SchedulePaint();
  }
}

void SidebarTreeView::OnRuntimePresentationChanged() {
  ScheduleSynchronization(/*preferred_size_changed=*/false);
}

void SidebarTreeView::Layout(PassKey) {
  SynchronizeRows(GetVisibleBounds());
}

gfx::Size SidebarTreeView::CalculatePreferredSize(
    const views::SizeBounds& /*available_size*/) const {
  const int visual_height = GetVisualRowsHeight(BuildVisualRows());
  // The permanent trailing surface appends at the workspace root, including
  // when folders are expanded. It must belong to this View's hit area rather
  // than an inert host gap, and must not appear/move rows only after drag
  // start.
  int height = visual_height;
  if (preferred_height_animation_active_) {
    height = GetAnimatedHeight();
  }
  height = base::saturated_cast<int>(static_cast<int64_t>(height) +
                                     kRootAppendDropHeight +
                                     (UsesDropGhostPresentation()
                                          ? DropGhostHeight()
                                          : 0));
  // The host owns the sidebar width. Advertising the design-time default here
  // makes ScrollView keep a wider contents layer after the native resize strip
  // has narrowed the sidebar, so labels are clipped instead of being laid out
  // against the new viewport. A zero preferred width lets ScrollView stretch
  // the virtualized tree to the live viewport while preserving the exact row
  // height and the host's independent default/min/max width contract.
  return gfx::Size(0, height);
}

int SidebarTreeView::GetAnimatedHeight() const {
  return animated_height_from_ +
         static_cast<int>((animated_height_to_ - animated_height_from_) *
                          preferred_height_animation_.GetCurrentValue());
}

bool SidebarTreeView::OnKeyPressed(const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if ((event.IsControlDown() || event.IsCommandDown()) &&
      event.key_code() == ui::VKEY_Z) {
    if (model().is_search_projection_active()) {
      return true;
    }
    const auto result = controller_->UndoLastMutation();
    if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
      delegate_->OnMutationFailed(result);
    }
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE && !multi_selected_.empty()) {
    ClearMultiSelection();
    return true;
  }
  const bool selected_node_suppressed =
      model().selected_node_id().has_value() &&
      runtime_composite_suppressed_nodes_.contains(*model().selected_node_id());

  switch (event.key_code()) {
    case ui::VKEY_UP:
      SelectRelativeRow(-1);
      return true;
    case ui::VKEY_DOWN:
      SelectRelativeRow(1);
      return true;
    case ui::VKEY_HOME:
      for (size_t index = 0; index < model().rows().size(); ++index) {
        if (!runtime_composite_suppressed_nodes_.contains(
                model().rows()[index].node_id)) {
          SelectRow(index);
          break;
        }
      }
      return true;
    case ui::VKEY_END:
      for (size_t index = model().rows().size(); index > 0; --index) {
        if (!runtime_composite_suppressed_nodes_.contains(
                model().rows()[index - 1].node_id)) {
          SelectRow(index - 1);
          break;
        }
      }
      return true;
    case ui::VKEY_LEFT:
      if (base::i18n::IsRTL()) {
        ExpandOrSelectChild();
      } else {
        CollapseOrSelectParent();
      }
      return true;
    case ui::VKEY_RIGHT:
      if (base::i18n::IsRTL()) {
        CollapseOrSelectParent();
      } else {
        ExpandOrSelectChild();
      }
      return true;
    case ui::VKEY_RETURN:
      if (!selected_node_suppressed) {
        ActivateSelectedNode();
      }
      return true;
    case ui::VKEY_F2:
      if (!selected_node_suppressed && !model().is_search_projection_active()) {
        BeginRenameSelectedNode();
      }
      return true;
    case ui::VKEY_BACK:
    case ui::VKEY_DELETE:
      if (model().selected_node_id().has_value() && !selected_node_suppressed &&
          !model().is_search_projection_active()) {
        const base::Uuid node_id = *model().selected_node_id();
        if (delegate_ && delegate_->CloseTemporaryPageForDeletion(node_id)) {
          return true;
        }
        const auto result = controller_->DeleteNode(node_id, base::Time::Now());
        if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
          delegate_->OnMutationFailed(result);
        }
      }
      return true;
    default:
      return false;
  }
}

bool SidebarTreeView::GetNeedsNotificationWhenVisibleBoundsChange() const {
  return true;
}

void SidebarTreeView::OnVisibleBoundsChanged() {
  if (deferred_selection_reveal_ &&
      GetVisibleBounds().origin() !=
          deferred_selection_reveal_->visible_origin) {
    CancelSelectionReveal();
  }
  ScheduleVisibleBoundsSynchronization();
}

void SidebarTreeView::VisibilityChanged(views::View* starting_from,
                                        bool is_visible) {
  views::View::VisibilityChanged(starting_from, is_visible);
  if (is_visible) {
    ScheduleVisibleBoundsSynchronization();
  }
}

void SidebarTreeView::OnPresentationAnimationSettled() {
  if (IsDrawn()) {
    ScheduleVisibleBoundsSynchronization();
  }
}

void SidebarTreeView::ScheduleVisibleBoundsSynchronization() {
  // View::SetBoundsRect() notifies registered descendants by iterating a
  // raw-pointer vector owned by each ancestor. SynchronizeRows() can recycle
  // rows, and every row owns a Textfield that unregisters itself from those
  // same vectors. Doing that synchronously invalidates Chromium's active
  // iterator and can leave a null entry behind while the sidebar collapses.
  // VisibilityChanged() has the same hierarchy-walk constraint. Coalesce both
  // paths onto the next UI task so the notification pass and any restore layout
  // always finish before the virtualized child hierarchy changes.
  if (visible_bounds_synchronization_pending_) {
    return;
  }
  visible_bounds_synchronization_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&SidebarTreeView::SynchronizeRowsAfterVisibleBoundsChange,
                     weak_ptr_factory_.GetWeakPtr()));
}

void SidebarTreeView::SynchronizeRowsAfterVisibleBoundsChange() {
  visible_bounds_synchronization_pending_ = false;
  SynchronizeRows(GetVisibleBounds());
}

void SidebarTreeView::OnBoundsChanged(const gfx::Rect& /*previous_bounds*/) {
  SynchronizeRows(GetVisibleBounds());
  UpdateInsertionMarker();
}

void SidebarTreeView::SetDragTargetVisible(bool visible) {
  const bool changed = drag_target_visible_ != visible;
  drag_target_visible_ = visible;
  if (!visible) {
    ClearDropTargetPresentation();
  }
  if (changed) {
    SchedulePaint();
  }
}

void SidebarTreeView::SetRuntimeCompositeSuppressedNodes(
    std::set<base::Uuid> node_ids) {
  if (model().selected_node_id().has_value() &&
      node_ids.contains(*model().selected_node_id())) {
    std::ignore = controller_->SelectNode(std::nullopt);
  }
  if (runtime_composite_suppressed_nodes_ == node_ids) {
    return;
  }
  runtime_composite_suppressed_nodes_ = std::move(node_ids);
  OnSplitGroupsChanged();
}

void SidebarTreeView::SynchronizeSearchContextGroups() {
  const tab_tree::TabTreeStore::Result result =
      controller_->SetSearchContextGroups(
          delegate_ ? delegate_->GetSplitSavedPageGroups()
                    : std::vector<std::vector<base::Uuid>>());
  if (result != tab_tree::TabTreeStore::Result::kOk && delegate_) {
    delegate_->OnMutationFailed(result);
  }
}

void SidebarTreeView::OnPaintBackground(gfx::Canvas* canvas) {
  const std::vector<VisualRow> visual_rows = BuildVisualRows();
  const std::vector<VisualPosition> visual_positions =
      BuildVisualPositions(visual_rows);
  const std::vector<SidebarTreeViewModel::Row>& rows = model().rows();
  const int row_width = std::max(width(), 1);
  const ui::ColorProvider* colors = GetColorProvider();

  // Before/after is the insertion marker's job. The separate trailing area
  // shows only a validated root append, never the last row/folder.
  gfx::RectF append_target(GetRootAppendDropBounds(visual_rows));
  append_target.Inset(gfx::InsetsF(visual_style::kSidebarDropTargetInset));
  const bool root_accepting = drop_indicator_.has_value() &&
                              !drop_indicator_->target_node_id.has_value() &&
                              !append_target.IsEmpty();
  if (rows.empty() && !root_accepting &&
      !model().is_search_projection_active()) {
    gfx::Rect hint = GetLocalBounds();
    hint.Inset(gfx::Insets::VH(0, visual_style::kSidebarSectionSpacing));
    canvas->DrawStringRectWithFlags(
        base::i18n::GetDefaultIcuLocale().language_subtag() == "de"
            ? u"Tabs zum Speichern hierherziehen"
            : u"Drag tabs here to save",
        gfx::FontList().DeriveWithSizeDelta(-1),
        colors->GetColor(visual_style::kMutedText), hint,
        gfx::Canvas::TEXT_ALIGN_LEFT);
  }
  if (root_accepting && !rows.empty()) {
    // Appending at the root is an insertion after the last visible row: draw
    // the same single stroke on the root level instead of a second surface.
    // It sits just below the rows, so the last row's surface or a colored
    // folder bubble (painted later) can never cover part of the ring.
    const int slot_y = GetRootAppendDropBounds(visual_rows).y();
    const int marker_height = kInsertionRingDiameter;
    const gfx::Rect logical(
        visual_style::kSidebarTabRowHorizontalInset,
        std::clamp(slot_y + 1, 0, std::max(height() - marker_height, 0)),
        std::max(width() - 2 * visual_style::kSidebarTabRowHorizontalInset, 0),
        marker_height);
    PaintSidebarInsertionIndicator(
        canvas, colors->GetColor(visual_style::kAccent),
        gfx::RectF(GetMirroredRect(logical)), base::i18n::IsRTL());
  } else if (root_accepting) {
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setStyle(cc::PaintFlags::kFill_Style);
    fill.setColor(colors->GetColor(visual_style::kDropTargetSurface));
    canvas->DrawRoundRect(append_target, visual_style::kRowCornerRadius, fill);
    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(
        visual_style::kSidebarDropTargetAcceptingOutlineThickness);
    outline.setColor(colors->GetColor(visual_style::kAccent));
    canvas->DrawRoundRect(append_target, visual_style::kRowCornerRadius,
                          outline);
  }

  // A colored folder owns one quiet visual bubble through all of its visible
  // descendants. Parent bubbles are painted first so nested folders retain a
  // clear hierarchy without adding extra indentation or separate card views.
  for (size_t row_index = 0; row_index < rows.size(); ++row_index) {
    const SidebarTreeViewModel::Row& row = rows[row_index];
    const tab_tree::TreeNode* node = model().GetNode(row.node_id);
    if (!node || node->type != tab_tree::TreeNodeType::kFolder ||
        !node->accent_argb.has_value()) {
      continue;
    }
    size_t last_row_index = row_index;
    while (last_row_index + 1 < rows.size() &&
           rows[last_row_index + 1].depth > row.depth) {
      ++last_row_index;
    }
    size_t first_visible_index = row_index;
    while (first_visible_index <= last_row_index &&
           !visual_positions[first_visible_index].present) {
      ++first_visible_index;
    }
    if (first_visible_index > last_row_index) {
      continue;
    }
    size_t last_visible_index = last_row_index;
    while (last_visible_index > first_visible_index &&
           !visual_positions[last_visible_index].present) {
      --last_visible_index;
    }
    const size_t first_visual =
        visual_positions[first_visible_index].visual_row;
    const size_t last_visual = visual_positions[last_visible_index].visual_row;
    const int bubble_x = std::min(
        base::saturated_cast<int>(row.depth) * SidebarTreeRowView::kIndentWidth,
        std::max(row_width - 8, 0));
    gfx::RectF bubble(static_cast<float>(bubble_x + 2),
                      static_cast<float>(visual_rows[first_visual].y + 1),
                      static_cast<float>(std::max(row_width - bubble_x - 4, 1)),
                      static_cast<float>(visual_rows[last_visual].y +
                                         visual_rows[last_visual].height -
                                         visual_rows[first_visual].y - 2));
    cc::PaintFlags accent_fill;
    accent_fill.setAntiAlias(true);
    accent_fill.setStyle(cc::PaintFlags::kFill_Style);
    accent_fill.setColor(
        SkColorSetA(static_cast<SkColor>(*node->accent_argb), 34));
    canvas->DrawRoundRect(bubble, visual_style::kControlCornerRadius,
                          accent_fill);
  }

  cc::PaintFlags group_fill;
  group_fill.setAntiAlias(true);
  group_fill.setColor(colors->GetColor(visual_style::kRaisedSurface));
  group_fill.setStyle(cc::PaintFlags::kFill_Style);
  cc::PaintFlags separator;
  separator.setAntiAlias(true);
  separator.setColor(colors->GetColor(visual_style::kDivider));
  separator.setStrokeWidth(1.0f);
  separator.setStyle(cc::PaintFlags::kStroke_Style);

  for (size_t visual_index = 0; visual_index < visual_rows.size();
       ++visual_index) {
    const VisualRow& visual_row = visual_rows[visual_index];
    if (visual_row.model_indices.size() < 2) {
      continue;
    }
    std::vector<gfx::Rect> segment_bounds;
    segment_bounds.reserve(visual_row.model_indices.size());
    gfx::Rect group_bounds;
    for (size_t segment_index = 0;
         segment_index < visual_row.model_indices.size(); ++segment_index) {
      segment_bounds.push_back(
          GetSegmentBounds(visual_row, segment_index, row_width));
      group_bounds.Union(segment_bounds.back());
    }
    gfx::RectF background(group_bounds);
    background.Inset(gfx::InsetsF::VH(2.0f, 4.0f));
    canvas->DrawRoundRect(background, visual_style::kRowCornerRadius,
                          group_fill);
    gfx::RectF outline_bounds = background;
    outline_bounds.Inset(separator.getStrokeWidth() / 2.0f);
    canvas->DrawRoundRect(outline_bounds,
                          std::max(0.0f, visual_style::kRowCornerRadius -
                                             separator.getStrokeWidth() / 2.0f),
                          separator);

    // Derive separators from actual pane adjacency rather than pane order.
    // Inset by half the stroke as well as the painted background margin so no
    // anti-aliased endpoint protrudes above, below or beside the group bubble.
    gfx::RectF separator_bounds = outline_bounds;
    for (const SidebarSplitSeparator& split_separator :
         GetSidebarSplitSeparators(segment_bounds, separator_bounds)) {
      canvas->DrawLine(split_separator.start, split_separator.end, separator);
    }
  }
}

gfx::Point SidebarTreeView::GetKeyboardContextMenuLocation() {
  if (model().selected_node_id().has_value()) {
    SidebarTreeRowView* row =
        GetMaterializedRowForTesting(*model().selected_node_id());
    if (row) {
      return row->GetBoundsInScreen().CenterPoint();
    }
  }
  return views::View::GetKeyboardContextMenuLocation();
}

bool SidebarTreeView::GetDropFormats(
    int* formats,
    std::set<ui::ClipboardFormatType>* format_types) {
  if (model().is_search_projection_active()) {
    *formats = 0;
    format_types->clear();
    return false;
  }
  AddTreeDropFormats(formats, format_types);
  return true;
}

BEGIN_METADATA(SidebarTreeView)
END_METADATA

bool SidebarTreeViewDelegate::CloseTemporaryPageForDeletion(
    const base::Uuid&) {
  return false;
}

}  // namespace ahoi::sidebar
