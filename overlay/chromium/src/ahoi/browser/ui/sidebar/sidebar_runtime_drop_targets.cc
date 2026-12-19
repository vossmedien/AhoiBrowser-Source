// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <set>
#include <utility>

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_selection_slide.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_row_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

class OpenTabsDropTargetView final : public views::View {
  METADATA_HEADER(OpenTabsDropTargetView, views::View)

 public:
  OpenTabsDropTargetView(
      CanDropOpenTabToTemporaryCallback can_drop_callback,
      DropOpenTabToTemporaryCallback drop_callback,
      SidebarDropTargetClaimCallback drop_target_claim_callback)
      : can_drop_callback_(std::move(can_drop_callback)),
        drop_callback_(std::move(drop_callback)),
        drop_target_claim_callback_(std::move(drop_target_claim_callback)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
  }

  OpenTabsDropTargetView(const OpenTabsDropTargetView&) = delete;
  OpenTabsDropTargetView& operator=(const OpenTabsDropTargetView&) = delete;
  ~OpenTabsDropTargetView() override = default;

  SidebarSelectionSlide& selection_slide() { return selection_slide_; }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    views::View::OnPaintBackground(canvas);
    selection_slide_.Paint(canvas);
  }

  void SetAcceptingTab(bool accepting) {
    if (accepting_tab_ == accepting) {
      return;
    }
    accepting_tab_ = accepting;
    if (!accepting) {
      highlighted_ = false;
    }
    UpdateDropTargetBackground();
  }

  void SetAreaActions(OpenTabsAreaActions actions) {
    area_actions_ = std::move(actions);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    // #78 P313: only the empty area below the rows opens a new tab. It keeps
    // the first click too; RootView marks a second click as a double click
    // only for the View that handled the first one.
    if (!event.IsOnlyLeftMouseButton() || !area_actions_.open_new_tab ||
        GetEventHandlerForPoint(event.location()) != this) {
      return false;
    }
    if (event.GetClickCount() == 2) {
      area_actions_.open_new_tab.Run();
    }
    return true;
  }

  bool accepting_tab_for_testing() const { return accepting_tab_; }

  bool highlighted_for_testing() const { return highlighted_; }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size preferred = views::View::CalculatePreferredSize(available_size);
    // Keep one stable empty-row affordance regardless of drag state. The host
    // flexes this surface across the remaining sidebar height, so accepting a
    // tab changes only paint/drop semantics and never tree geometry.
    preferred.set_height(
        std::max(preferred.height(), SidebarTreeRowView::kRowHeight));
    return preferred;
  }

  bool GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) override {
    *formats |= ui::OSExchangeData::PICKLED_DATA;
    format_types->insert(drag::SavedSidebarTabDragFormat());
    format_types->insert(drag::RuntimeSidebarTabDragFormat());
    if (area_actions_.drop_external) {
      drag::AddExternalTabDropFormats(formats, format_types);
    }
    return true;
  }

  bool AreDropTypesRequired() override { return true; }

  bool CanDrop(const ui::OSExchangeData& data) override {
    const std::optional<drag::SidebarTabDragPayload> payload =
        drag::ReadSidebarTabDragPayload(data);
    if (!payload.has_value()) {
      return CanDropExternal(data);
    }
    return accepting_tab_ && can_drop_callback_ &&
           can_drop_callback_.Run(*payload);
  }

  void OnDragEntered(const ui::DropTargetEvent&) override {
    // Views only enters a target after CanDrop succeeds. Keeping this lifecycle
    // method data-independent also makes synthetic accessibility drags stable.
    if (drop_target_claim_callback_) {
      drop_target_claim_callback_.Run(this);
    }
    SetHighlighted(true);
  }

  int OnDragUpdated(const ui::DropTargetEvent& event) override {
    const bool can_drop = CanDrop(event.data());
    if (drop_target_claim_callback_) {
      drop_target_claim_callback_.Run(can_drop ? this : nullptr);
    }
    SetHighlighted(can_drop);
    if (!can_drop) {
      return ui::DragDropTypes::DRAG_NONE;
    }
    return CanDropExternal(event.data()) ? ui::DragDropTypes::DRAG_COPY
                                         : ui::DragDropTypes::DRAG_MOVE;
  }

  void OnDragExited() override { ClearDropTargetPresentation(); }

  views::View::DropCallback GetDropCallback(
      const ui::DropTargetEvent& event) override {
    const std::optional<drag::SidebarTabDragPayload> payload =
        drag::ReadSidebarTabDragPayload(event.data());
    if (CanDropExternal(event.data())) {
      SetHighlighted(false);
      return base::BindOnce(&OpenTabsDropTargetView::PerformExternalDrop,
                            weak_ptr_factory_.GetWeakPtr());
    }
    if (!payload.has_value() || !CanDrop(event.data())) {
      if (drop_target_claim_callback_) {
        drop_target_claim_callback_.Run(nullptr);
      }
      SetHighlighted(false);
      return {};
    }
    return base::BindOnce(&OpenTabsDropTargetView::PerformDrop,
                          weak_ptr_factory_.GetWeakPtr(), *payload);
  }

  void ClearDropTargetPresentation() { SetHighlighted(false); }

 private:
  void SetHighlighted(bool highlighted) {
    if (highlighted_ == highlighted) {
      return;
    }
    highlighted_ = highlighted;
    UpdateDropTargetBackground();
  }

  void UpdateDropTargetBackground() {
    SetBackground(
        highlighted_
            ? views::CreateRoundedRectBackground(
                  visual_style::kDropTargetSurface,
                  gfx::RoundedCornersF(visual_style::kSidebarTabCornerRadius),
                  gfx::Insets(visual_style::kSidebarDropTargetInset))
            : nullptr);
    SchedulePaint();
  }

  void PerformDrop(drag::SidebarTabDragPayload payload,
                   const ui::DropTargetEvent&,
                   ui::mojom::DragOperation& output_drag_op,
                   std::unique_ptr<ui::LayerTreeOwner>) {
    // The callback may synchronously refresh the sidebar. Copy it before the
    // call and do not access this View afterwards.
    DropOpenTabToTemporaryCallback drop_callback = drop_callback_;
    SetHighlighted(false);
    output_drag_op = drop_callback && drop_callback.Run(payload)
                         ? ui::mojom::DragOperation::kMove
                         : ui::mojom::DragOperation::kNone;
  }

  // #79: links, files and bookmarks from outside the sidebar; sidebar tabs
  // keep their own payload path.
  bool CanDropExternal(const ui::OSExchangeData& data) const {
    return area_actions_.drop_external &&
           !drag::ReadSidebarTabDragPayload(data).has_value() &&
           drag::HasExternalTabDropData(data);
  }

  void PerformExternalDrop(const ui::DropTargetEvent& event,
                           ui::mojom::DragOperation& output_drag_op,
                           std::unique_ptr<ui::LayerTreeOwner>) {
    // Opening tabs refreshes the sidebar; do not touch this View afterwards.
    const base::RepeatingCallback<bool(const ui::OSExchangeData&)> drop =
        area_actions_.drop_external;
    output_drag_op = drop && drop.Run(event.data())
                         ? ui::mojom::DragOperation::kCopy
                         : ui::mojom::DragOperation::kNone;
  }

  const CanDropOpenTabToTemporaryCallback can_drop_callback_;
  const DropOpenTabToTemporaryCallback drop_callback_;
  const SidebarDropTargetClaimCallback drop_target_claim_callback_;
  SidebarSelectionSlide selection_slide_{*this};
  OpenTabsAreaActions area_actions_;
  bool accepting_tab_ = false;
  bool highlighted_ = false;
  base::WeakPtrFactory<OpenTabsDropTargetView> weak_ptr_factory_{this};
};

BEGIN_METADATA(OpenTabsDropTargetView)
END_METADATA

class NewGroupDropTargetView final : public views::View,
                                     public gfx::AnimationDelegate {
  METADATA_HEADER(NewGroupDropTargetView, views::View)

 public:
  using DropNodeCallback = base::RepeatingCallback<bool(const base::Uuid&)>;
  using DropRuntimeTabCallback = base::RepeatingCallback<bool(int)>;

  NewGroupDropTargetView(DropNodeCallback node_callback,
                         DropRuntimeTabCallback runtime_tab_callback,
                         SidebarDropTargetClaimCallback drop_target_claim_callback,
                         std::u16string label_text,
                         std::u16string accessible_name)
      : node_callback_(std::move(node_callback)),
        runtime_tab_callback_(std::move(runtime_tab_callback)),
        drop_target_claim_callback_(std::move(drop_target_claim_callback)) {
    SetPreferredSize(gfx::Size(0, visual_style::kSidebarActionCellHeight));
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 13), 9));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    auto* icon = AddChildView(
        std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
            vector_icons::kAddWeight500CustomIcon, visual_style::kAccent, 18)));
    icon->SetPreferredSize(gfx::Size(20, 20));
    icon->SetCanProcessEventsWithinSubtree(false);
    icon->GetViewAccessibility().SetIsIgnored(true);

    if (label_text.starts_with(u"+ ")) {
      label_text.erase(0, 2);
    }
    auto* label = AddChildView(std::make_unique<views::Label>(label_text));
    label->SetSubpixelRenderingEnabled(false);
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetEnabledColor(visual_style::kText);
    label->SetCanProcessEventsWithinSubtree(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kButton);
    GetViewAccessibility().SetName(accessible_name);
    SetPaintToLayer();
    // The rounded background leaves transparent corner pixels. Marking this
    // composited fade layer as opaque makes CoreAnimation substitute bright
    // edge/corner pixels while its height changes.
    layer()->SetFillsBoundsOpaquely(false);
    layer()->SetOpacity(0.0f);
    visibility_animation_.SetSlideDuration(visual_style::kTreeMotionDuration);
    visibility_animation_.Reset(0.0);
    SetVisible(false);
    SetCanProcessEventsWithinSubtree(false);
    SetHighlighted(false);
  }

  NewGroupDropTargetView(const NewGroupDropTargetView&) = delete;
  NewGroupDropTargetView& operator=(const NewGroupDropTargetView&) = delete;
  ~NewGroupDropTargetView() override = default;

  void SetDropTargetVisible(bool visible) {
    if (visible && target_visible_) {
      return;
    }
    target_visible_ = visible;
    if (visible) {
      // The target already occupies the workspace selector's fixed overlay
      // bounds. Showing it must not invalidate the sidebar's vertical layout
      // or move any saved/open tab while AppKit is in its native drag loop.
      SetCanProcessEventsWithinSubtree(true);
      SetVisible(true);
      visibility_animation_.Show();
    } else {
      // Drop and cancellation are synchronous native-drag boundaries. Keeping
      // this overlay paint-visible during its exit animation made "Neue
      // Gruppe" look like a persistent sidebar action after the drag ended.
      // Reset the animation and composited layer immediately; entrance motion
      // remains animated without leaving stale hit-test or paint state behind.
      SetCanProcessEventsWithinSubtree(false);
      SetHighlighted(false);
      visibility_animation_.Reset(0.0);
      layer()->SetOpacity(0.0f);
      SetVisible(false);
    }
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(const views::SizeBounds&) const override {
    return gfx::Size(0, visual_style::kSidebarActionCellHeight);
  }

  bool GetDropFormats(
      int* formats,
      std::set<ui::ClipboardFormatType>* format_types) override {
    *formats |= ui::OSExchangeData::PICKLED_DATA;
    format_types->insert(drag::SavedSidebarTabDragFormat());
    format_types->insert(drag::RuntimeSidebarTabDragFormat());
    return true;
  }

  bool AreDropTypesRequired() override { return true; }

  bool CanDrop(const ui::OSExchangeData& data) override {
    return target_visible_ &&
           drag::ReadSidebarTabDragPayload(data).has_value();
  }

  void OnDragEntered(const ui::DropTargetEvent&) override {
    if (drop_target_claim_callback_) {
      drop_target_claim_callback_.Run(this);
    }
    SetHighlighted(true);
  }

  int OnDragUpdated(const ui::DropTargetEvent& event) override {
    const bool can_drop = CanDrop(event.data());
    if (drop_target_claim_callback_) {
      drop_target_claim_callback_.Run(can_drop ? this : nullptr);
    }
    SetHighlighted(can_drop);
    return can_drop ? ui::DragDropTypes::DRAG_MOVE
                    : ui::DragDropTypes::DRAG_NONE;
  }

  void OnDragExited() override { ClearDropTargetPresentation(); }

  views::View::DropCallback GetDropCallback(
      const ui::DropTargetEvent& event) override {
    const std::optional<drag::SidebarTabDragPayload> payload =
        drag::ReadSidebarTabDragPayload(event.data());
    if (!payload.has_value() || !CanDrop(event.data())) {
      if (drop_target_claim_callback_) {
        drop_target_claim_callback_.Run(nullptr);
      }
      SetHighlighted(false);
      return {};
    }
    if (payload->saved_node_id.has_value()) {
      return base::BindOnce(&NewGroupDropTargetView::PerformNodeDrop,
                            weak_ptr_factory_.GetWeakPtr(),
                            *payload->saved_node_id);
    }
    return payload->runtime_tab_handle.has_value()
               ? base::BindOnce(&NewGroupDropTargetView::PerformRuntimeTabDrop,
                                weak_ptr_factory_.GetWeakPtr(),
                                *payload->runtime_tab_handle)
               : views::View::DropCallback();
  }

  void ClearDropTargetPresentation() { SetHighlighted(false); }

 private:
  void SetHighlighted(bool highlighted) {
    if (highlighted_ == highlighted) {
      return;
    }
    highlighted_ = highlighted;
    SetBackground(views::CreateRoundedRectBackground(
        highlighted ? visual_style::kDropTargetSurface
                    : visual_style::kRaisedSurface,
        visual_style::kControlCornerRadius));
    // Use fill only for both states. Even an inset border turns into detached
    // arcs while a rounded row animates through a very small height.
    SetBorder(nullptr);
    SchedulePaint();
  }

  void PerformNodeDrop(base::Uuid source_node_id,
                       const ui::DropTargetEvent&,
                       ui::mojom::DragOperation& output_drag_op,
                       std::unique_ptr<ui::LayerTreeOwner>) {
    const DropNodeCallback callback = node_callback_;
    SetHighlighted(false);
    // The callback may synchronously rebuild and delete this sidebar view.
    // Invoke the stable copy last and never touch members afterwards.
    output_drag_op = callback.Run(source_node_id)
                         ? ui::mojom::DragOperation::kMove
                         : ui::mojom::DragOperation::kNone;
  }

  void PerformRuntimeTabDrop(int runtime_tab_handle,
                             const ui::DropTargetEvent&,
                             ui::mojom::DragOperation& output_drag_op,
                             std::unique_ptr<ui::LayerTreeOwner>) {
    const DropRuntimeTabCallback callback = runtime_tab_callback_;
    SetHighlighted(false);
    // Keep the same reentrancy contract as saved-node drops.
    output_drag_op = callback.Run(runtime_tab_handle)
                         ? ui::mojom::DragOperation::kMove
                         : ui::mojom::DragOperation::kNone;
  }

  void AnimationProgressed(const gfx::Animation* animation) override {
    if (animation != &visibility_animation_) {
      return;
    }
    layer()->SetOpacity(
        static_cast<float>(visibility_animation_.GetCurrentValue()));
    SchedulePaint();
  }

  void AnimationEnded(const gfx::Animation* animation) override {
    if (animation != &visibility_animation_) {
      return;
    }
    if (!target_visible_) {
      SetVisible(false);
    }
    SchedulePaint();
  }

  void AnimationCanceled(const gfx::Animation* animation) override {
    AnimationEnded(animation);
  }

  const DropNodeCallback node_callback_;
  const DropRuntimeTabCallback runtime_tab_callback_;
  const SidebarDropTargetClaimCallback drop_target_claim_callback_;
  gfx::SlideAnimation visibility_animation_{this};
  bool target_visible_ = false;
  bool highlighted_ = true;
  base::WeakPtrFactory<NewGroupDropTargetView> weak_ptr_factory_{this};
};

BEGIN_METADATA(NewGroupDropTargetView)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateOpenTabsDropTargetView(
    DropSavedNodeToTemporaryCallback callback) {
  CanDropOpenTabToTemporaryCallback can_drop_callback = base::BindRepeating(
      [](const drag::SidebarTabDragPayload& payload) {
        return payload.is_saved_tab();
      });
  DropOpenTabToTemporaryCallback drop_callback = base::BindRepeating(
      [](DropSavedNodeToTemporaryCallback callback,
         const drag::SidebarTabDragPayload& payload) {
        return payload.saved_node_id.has_value() &&
               callback.Run(*payload.saved_node_id);
      },
      std::move(callback));
  return CreateOpenTabsDropTargetView(std::move(can_drop_callback),
                                      std::move(drop_callback), {});
}

std::unique_ptr<views::View> CreateOpenTabsDropTargetView(
    CanDropOpenTabToTemporaryCallback can_drop_callback,
    DropOpenTabToTemporaryCallback drop_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback) {
  return std::make_unique<OpenTabsDropTargetView>(
      std::move(can_drop_callback), std::move(drop_callback),
      std::move(drop_target_claim_callback));
}

SidebarSelectionSlide* OpenTabsSelectionSlide(views::View* view) {
  auto* list = view ? views::AsViewClass<OpenTabsDropTargetView>(view) : nullptr;
  return list ? &list->selection_slide() : nullptr;
}

void SetOpenTabsDropTargetAcceptingTab(views::View* view, bool accepting) {
  if (auto* target = views::AsViewClass<OpenTabsDropTargetView>(view)) {
    target->SetAcceptingTab(accepting);
  }
}

OpenTabsAreaActions::OpenTabsAreaActions() = default;
OpenTabsAreaActions::OpenTabsAreaActions(const OpenTabsAreaActions&) = default;
OpenTabsAreaActions& OpenTabsAreaActions::operator=(
    const OpenTabsAreaActions&) = default;
OpenTabsAreaActions::~OpenTabsAreaActions() = default;

void SetOpenTabsAreaActions(views::View* view, OpenTabsAreaActions actions) {
  if (auto* target = views::AsViewClass<OpenTabsDropTargetView>(view)) {
    target->SetAreaActions(std::move(actions));
  }
}

void ClearOpenTabsDropTargetHighlight(views::View* view) {
  if (auto* target = views::AsViewClass<OpenTabsDropTargetView>(view)) {
    target->ClearDropTargetPresentation();
  }
}

bool IsOpenTabsDropTargetAcceptingTabForTesting(const views::View* view) {
  const auto* target = views::AsViewClass<OpenTabsDropTargetView>(view);
  return target && target->accepting_tab_for_testing();
}

bool IsOpenTabsDropTargetHighlightedForTesting(const views::View* view) {
  const auto* target = views::AsViewClass<OpenTabsDropTargetView>(view);
  return target && target->highlighted_for_testing();
}

std::unique_ptr<views::View> CreateNewGroupDropTargetView(
    CreateGroupForSavedNodeCallback node_callback,
    CreateGroupForRuntimeTabCallback runtime_tab_callback,
    SidebarDropTargetClaimCallback drop_target_claim_callback) {
  return std::make_unique<NewGroupDropTargetView>(
      std::move(node_callback), std::move(runtime_tab_callback),
      std::move(drop_target_claim_callback),
      l10n_util::GetStringUTF16(IDS_AHOI_NEW_GROUP_DROP_TARGET),
      l10n_util::GetStringUTF16(IDS_AHOI_NEW_GROUP_CREATE_ACCESSIBLE_NAME));
}

void SetNewGroupDropTargetVisible(views::View* view, bool visible) {
  if (auto* target = views::AsViewClass<NewGroupDropTargetView>(view)) {
    target->SetDropTargetVisible(visible);
  }
}

void ClearNewGroupDropTargetHighlight(views::View* view) {
  if (auto* target = views::AsViewClass<NewGroupDropTargetView>(view)) {
    target->ClearDropTargetPresentation();
  }
}

std::unique_ptr<views::View> CreateNewGroupDropTargetViewForTesting(
    std::u16string label) {
  return std::make_unique<NewGroupDropTargetView>(
      base::BindRepeating([](const base::Uuid&) { return true; }),
      base::BindRepeating([](int) { return true; }),
      SidebarDropTargetClaimCallback(), label, label);
}

}  // namespace ahoi::sidebar
