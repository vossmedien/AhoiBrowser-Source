// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/extensions/tab_group_sidebar_adapter.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/drag/sidebar_tab_drag_payload.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_tab_operations.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/case_conversion.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/pickle.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_collection.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

bool BrowserSidebarHostView::CanDropOnRuntimeTab(
    std::optional<base::Uuid> source_node_id,
    std::optional<int> source_runtime_handle,
    base::WeakPtr<tabs::TabInterface> target,
    OpenTabDropPosition position) const {
  if (!discovery_state_.query.empty() || !target || !controller_ ||
      !session_bridge_ || !tab_strip_model_ ||
      source_node_id.has_value() == source_runtime_handle.has_value()) {
    return false;
  }

  tabs::TabInterface* source = nullptr;
  if (source_node_id.has_value()) {
    source = session_bridge_->FindTabByTreeNodeId(*source_node_id);
    if (!source) {
      // A center drop can lazily open a durable saved page at the committed
      // drop boundary. Before/after ordering still requires a live tab
      // identity and must not mutate the browser during hover validation.
      const tab_tree::TreeNode* const node =
          controller_->view_model().GetNode(*source_node_id);
      if (position != OpenTabDropPosition::kSplit || !node || node->tombstone ||
          node->type != tab_tree::TreeNodeType::kSavedPage) {
        return false;
      }
    }
  } else {
    source = FindTemporaryTab(*source_runtime_handle);
  }
  if ((!source && !source_node_id.has_value()) ||
      (source &&
       session_bridge_->FindTabStripModelForTab(source) != tab_strip_model_) ||
      session_bridge_->FindTabStripModelForTab(target.get()) !=
          tab_strip_model_) {
    return false;
  }

  if (!source) {
    if (!target->IsSplit()) {
      return true;
    }
    const split_tabs::SplitTabData* const target_split =
        tab_strip_model_->GetSplitData(*target->GetSplit());
    return target_split &&
           target_split->ListTabs().size() < tabs::SplitTabCollection::kMaxTabs;
  }

  // Pane-directed drops only exist on a split-tab segment: the tab lands in
  // that pane, so the target must be a live split member of this window. The
  // neutral center and the segment's own outer bands keep their existing
  // reorder/split/detach meaning.
  if (const std::optional<split_drop::DropZone> pane_zone =
          PaneDropZoneForPosition(position);
      pane_zone.has_value()) {
    if (source == target.get() || !target->IsSplit()) {
      return false;
    }
    const split_tabs::SplitTabData* const target_split =
        tab_strip_model_->GetSplitData(*target->GetSplit());
    if (!target_split) {
      return false;
    }
    if (source->GetSplit() == target->GetSplit()) {
      return true;
    }
    // A pane from another split is rejected by PlacePaneAtDropZone(); only an
    // unsplit source may grow this group, and never beyond Chromium's limit.
    return !source->GetSplit().has_value() &&
           target_split->ListTabs().size() <
               tabs::SplitTabCollection::kMaxTabs;
  }

  // Dropping onto the outer edge of the source pane is the only universally
  // available detach target: an all-temporary split may have no ordinary row
  // or saved-tree destination. Keep the center reserved for pane reordering.
  if (source == target.get()) {
    return CanDetachRuntimeSplitPaneOnSelfDrop(source->IsSplit(), position);
  }

  if (position != OpenTabDropPosition::kSplit) {
    return true;
  }
  if (source->IsSplit()) {
    return target->IsSplit() && source->GetSplit() == target->GetSplit();
  }
  if (!target->IsSplit()) {
    return true;
  }
  const split_tabs::SplitTabData* target_split =
      tab_strip_model_->GetSplitData(*target->GetSplit());
  // This guard mirrors Chromium's collection invariant; Ahoi does not add a
  // smaller split limit of its own.
  return target_split &&
         target_split->ListTabs().size() < tabs::SplitTabCollection::kMaxTabs;
}

}  // namespace ahoi::sidebar
