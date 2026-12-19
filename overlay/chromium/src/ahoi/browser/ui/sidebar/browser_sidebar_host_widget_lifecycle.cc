// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/command_service_factory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/empty_state/scene_cover.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_overlay_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/pickle.h"
#include "base/strings/string_number_conversions.h"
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
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/unload_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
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
#include "ui/compositor/compositor.h"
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
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {

void BrowserSidebarHostView::AddedToWidget() {
  views::View::AddedToWidget();
  MaybeScheduleE2eSidebarMenu(this);
  // Revealed or floating, the card lies over the content: the empty window's
  // sail scene, a native layer above Views, leaves it out.
  empty_state::AddSceneCover(this);
  TrackBrowserSidebarHostForCrossLevelDrop(this, true);
  if (!bookmark_observation_.IsObserving()) {
    bookmark_model_ =
        BookmarkModelFactory::GetForBrowserContext(browser_->GetProfile());
    if (bookmark_model_) {
      bookmark_observation_.Observe(bookmark_model_);
      BookmarkModelChanged();
    }
  }
  if (views::Widget* const widget = GetWidget()) {
    widget_drag_observation_.Observe(widget);
    // The semantic sidebar color becomes available with the Widget. Re-resolve
    // the bounded tint now instead of retaining the pre-Widget fallback alpha.
    RefreshPageTint();
    RefreshSpaceTheme(/*animate=*/false);
    if (!runtime_refresh_.auxiliary_ready &&
        !runtime_refresh_.auxiliary_prime_scheduled) {
      runtime_refresh_.auxiliary_prime_scheduled = true;
      // Enrich only after the compositor confirms that the local TabStrip
      // projection reached the screen. A timer remains as a hidden-window
      // fallback so background windows still acquire thumbnails and sync.
      widget->GetCompositor()->RequestSuccessfulPresentationTimeForNextFrame(
          base::BindOnce(
              [](base::WeakPtr<BrowserSidebarHostView> host,
                 const viz::FrameTimingDetails&) {
                if (host) {
                  host->PrimeRuntimeAuxiliaryPresentation();
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              &BrowserSidebarHostView::PrimeRuntimeAuxiliaryPresentation,
              weak_ptr_factory_.GetWeakPtr()),
          base::Milliseconds(250));
    }
  }
}

void BrowserSidebarHostView::RemovedFromWidget() {
  TrackBrowserSidebarHostForCrossLevelDrop(this, false);
  bookmark_observation_.Reset();
  bookmark_model_ = nullptr;
  if (tab_preview_controller_) {
    tab_preview_controller_->Hide();
  }
  InvalidateAndCloseGroupRecentBubble();
  ResetDragPresentation();
  widget_drag_observation_.Reset();
  views::View::RemovedFromWidget();
}

void BrowserSidebarHostView::OnWidgetDragDropWillStart(views::Widget* widget) {
  // Do not clear presentation here. Depending on the macOS/AppKit path,
  // DragController::OnWillStartDragForView can publish the source either just
  // before or just after this Widget notification. Clearing synchronously
  // made the drop targets disappear intermittently for otherwise valid
  // native drags. OnDragDone, every drop callback, widget completion and view
  // removal all remain authoritative cleanup boundaries.
}

void BrowserSidebarHostView::OnWidgetDragDropCompleted(views::Widget* widget) {
  if (widget_drag_observation_.IsObservingSource(widget)) {
    ResetDragPresentation();
  }
}

void BrowserSidebarHostView::OnWidgetActivationChanged(views::Widget* widget,
                                                       bool active) {
  if (!widget_drag_observation_.IsObservingSource(widget)) {
    return;
  }
  if (active) {
    if (profile_sync_service_ && profile_sync_ui_attached_ &&
        profile_sync_service_->RefreshTabsOnActivation() && window_id_) {
      // Re-sample all attached windows after a deferred startup capture.
      profile_sync_service_->RequestSharedTabCapture(
          window_id_->AsLowercaseString());
    }
    return;
  }
  if (tab_preview_controller_) {
    tab_preview_controller_->Hide();
  }
  if (!group_recent_.widget) {
    InvalidateAndCloseGroupRecentBubble();
    return;
  }
  // Wait for the popup to acquire focus before dismissing it.
  group_recent_.show_timer.Stop();
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserSidebarHostView> owner) {
            if (owner &&
                (!owner->GetWidget() || !owner->GetWidget()->IsActive()) &&
                (!owner->group_recent_.widget ||
                 !owner->group_recent_.widget->IsActive())) {
              owner->InvalidateAndCloseGroupRecentBubble();
            }
          },
          weak_ptr_factory_.GetWeakPtr()));
}

}  // namespace ahoi::sidebar
