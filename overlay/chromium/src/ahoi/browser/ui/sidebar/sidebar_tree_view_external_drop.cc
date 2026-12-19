// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/drag/external_tab_drop_data.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_hooks.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"

namespace ahoi::sidebar {

SidebarTabListHooks::SidebarTabListHooks() = default;
SidebarTabListHooks::SidebarTabListHooks(const SidebarTabListHooks&) = default;
SidebarTabListHooks& SidebarTabListHooks::operator=(
    const SidebarTabListHooks&) = default;
SidebarTabListHooks::~SidebarTabListHooks() = default;

void SidebarTreeView::SetTabListHooks(SidebarTabListHooks hooks) {
  tab_list_hooks_ = std::move(hooks);
}

void SidebarTreeView::AddTreeDropFormats(
    int* formats,
    std::set<ui::ClipboardFormatType>* format_types) {
  *formats = ui::OSExchangeData::PICKLED_DATA;
  format_types->insert(drag::SavedSidebarTabDragFormat());
  format_types->insert(drag::RuntimeSidebarTabDragFormat());
  if (tab_list_hooks_.drop_external) {
    drag::AddExternalTabDropFormats(formats, format_types);
  }
}

// #79: a link, a file or a bookmark folder from outside the sidebar takes the
// same slots a temporary tab would take. A saved page is never a container,
// so its center falls back to the nearer before/after slot; the drop itself
// only ever adds rows and never rewrites the row under the pointer.
int SidebarTreeView::UpdateExternalDrop(const ui::DropTargetEvent& event) {
  if (!tab_list_hooks_.drop_external || !model().workspace_id().has_value() ||
      !drag::HasExternalTabDropData(event.data())) {
    last_drop_probe_.reset();
    SetDropIndicator(std::nullopt);
    return static_cast<int>(ui::mojom::DragOperation::kNone);
  }
  MaybeAutoScroll(event.location());
  const std::vector<VisualRow>& visual_rows = BuildDragVisualRows();
  std::optional<DropIndicator> probe = BuildTemporaryTabDropProbe(
      /*runtime_tab_handle=*/0, event.location(), visual_rows);
  if (probe.has_value()) {
    probe->source_runtime_tab_handle.reset();
    probe->external_source = true;
    probe->operation = SidebarTreeController::DropOperation::kCopy;
  }
  if (last_drop_probe_ == probe &&
      (!drop_indicator_.has_value() ||
       (probe.has_value() && probe->position == drop_indicator_->position))) {
    return drop_indicator_.has_value()
               ? static_cast<int>(ui::mojom::DragOperation::kCopy)
               : static_cast<int>(ui::mojom::DragOperation::kNone);
  }
  last_drop_probe_ = probe;

  std::optional<DropIndicator> indicator = probe;
  if (indicator.has_value() && indicator->target_node_id.has_value() &&
      indicator->position == SidebarTreeController::DropPosition::kInside) {
    const tab_tree::TreeNode* node = model().GetNode(*indicator->target_node_id);
    if (node && node->type == tab_tree::TreeNodeType::kSavedPage) {
      if (indicator->fallback_position.has_value()) {
        indicator->position = *indicator->fallback_position;
      } else {
        indicator.reset();
      }
    }
  }
  if (indicator.has_value() &&
      controller_->ValidateNewSavedPageDrop(
          {.workspace_id = *model().workspace_id(),
           .target_node_id = indicator->target_node_id,
           .position = indicator->position}) !=
          SidebarTreeController::DropValidationResult::kAllowed) {
    indicator.reset();
  }
  indicator = StabilizeInsertionSlot(std::move(indicator));
  indicator = StabilizeDropZone(std::move(indicator), event.location());
  if (delegate_) {
    delegate_->OnSidebarDropTargetClaimed();
  }
  SetDropIndicator(indicator);
  return indicator.has_value()
             ? static_cast<int>(ui::mojom::DragOperation::kCopy)
             : static_cast<int>(ui::mojom::DragOperation::kNone);
}

void SidebarTreeView::PerformExternalDrop(
    DropIndicator indicator,
    const ui::DropTargetEvent& event,
    ui::mojom::DragOperation& output_drag_op,
    std::unique_ptr<ui::LayerTreeOwner> /*drag_image_owner*/) {
  output_drag_op = ui::mojom::DragOperation::kNone;
  if (!tab_list_hooks_.drop_external || !model().workspace_id().has_value() ||
      model().is_search_projection_active()) {
    return;
  }
  const SidebarTreeController::DropTarget target{
      .workspace_id = *model().workspace_id(),
      .target_node_id = indicator.target_node_id,
      .position = indicator.position};
  if (tab_list_hooks_.drop_external.Run(event.data(), target)) {
    output_drag_op = ui::mojom::DragOperation::kCopy;
  }
}

}  // namespace ahoi::sidebar
