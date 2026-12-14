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

#include "ahoi/browser/memory/tab_sleeping.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/linked_profile_runtime.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/shell/workspace_window.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_link_copy.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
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
#include "chrome/browser/ui/chrome_pages.h"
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
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_id.h"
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

namespace {

using HandOverDone = base::OnceCallback<void(BrowserWindowInterface*)>;

// Handoff 016 H1: a fullscreen window lives in its own macOS Space, so hiding
// it there would switch Spaces. Leave fullscreen first, hand over after the
// exit animation, and enter fullscreen on the presented window.
void RunHandOver(BrowserWindowInterface* source,
                 base::OnceCallback<void(HandOverDone)> hand_over,
                 HandOverDone done) {
  const bool fullscreen = source && source->GetWindow() &&
                          source->GetWindow()->IsFullscreen();
  HandOverDone finish = base::BindOnce(
      [](bool fullscreen, HandOverDone done, BrowserWindowInterface* target) {
        if (fullscreen && target && target->GetWindow() &&
            !target->GetWindow()->IsFullscreen()) {
          chrome::ToggleFullscreenMode(target);
        }
        std::move(done).Run(target);
      },
      fullscreen, std::move(done));
  if (!fullscreen) {
    std::move(hand_over).Run(std::move(finish));
    return;
  }
  chrome::ToggleFullscreenMode(source);
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::BindOnce(std::move(hand_over), std::move(finish)),
      base::Milliseconds(800));
}

}  // namespace

void BrowserSidebarHostView::OpenMainWorkspaceByHandOver(
    std::optional<base::Uuid> workspace_id,
    HandOverDone then) {
  const SessionID source_id = browser_->GetSessionID();
  RunHandOver(
      browser_.get(),
      base::BindOnce(
          [](SessionID source_id,
             base::OnceCallback<void(BrowserWindowInterface*)> done) {
            session::LoadMainProfile(base::BindOnce(
                [](SessionID source_id,
                   base::OnceCallback<void(BrowserWindowInterface*)> done,
                   Profile* main_profile) {
                  session::PresentProfileWindow(
                      main_profile,
                      BrowserWindowInterface::FromSessionID(source_id),
                      std::move(done));
                },
                source_id, std::move(done)));
          },
          source_id),
      base::BindOnce(
          [](std::optional<base::Uuid> workspace_id, HandOverDone then,
             BrowserWindowInterface* main_browser) {
            SessionBridge* bridge =
                main_browser ? SessionBridgeFactory::GetForProfile(
                                   main_browser->GetProfile())
                             : nullptr;
            if (bridge && workspace_id.has_value()) {
              std::ignore = bridge->SetActiveWorkspaceForWindow(
                  main_browser, *workspace_id,
                  WorkspaceActivationSource::kSidebar);
            }
            if (then) {
              std::move(then).Run(main_browser);
            }
          },
          workspace_id, std::move(then)));
}

void BrowserSidebarHostView::OpenIsolatedWorkspaceByHandOver(
    const session::DirectoryWorkspace& target,
    HandOverDone then) {
  RunHandOver(
      browser_.get(),
      base::BindOnce(
          [](session::DirectoryWorkspace target, SessionID source_id,
             base::OnceCallback<void(BrowserWindowInterface*)> done) {
            // ADR 0015: the Profile may carry several Workspaces.
            session::PresentIsolatedWorkspaceAt(
                target.profile_dir, target.workspace_id,
                BrowserWindowInterface::FromSessionID(source_id),
                std::move(done));
          },
          target, browser_->GetSessionID()),
      then ? std::move(then) : HandOverDone(base::DoNothing()));
}

}  // namespace ahoi::sidebar
