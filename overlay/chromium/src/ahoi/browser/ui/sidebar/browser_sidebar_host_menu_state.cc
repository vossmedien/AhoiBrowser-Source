// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// ui::SimpleMenuModel::Delegate queries for the sidebar's context menus:
// accelerators, checked and enabled state. The menus are built in
// browser_sidebar_host_context_menu.cc (split for the source line budget).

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
#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/sidebar_position.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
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
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/pickle.h"
#include "base/strings/strcat.h"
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
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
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

bool BrowserSidebarHostView::GetAcceleratorForCommandId(
    int command_id,
    ui::Accelerator* accelerator) const {
  std::string shortcut_id;
  const auto position = context_.workspace_positions.find(command_id);
  if (context_.scope == ContextMenuScope::kWorkspace &&
      position != context_.workspace_positions.end() && position->second < 9) {
    // Cmd+1..9 count the shared switcher's order (handoff 048).
    shortcut_id =
        shortcuts::kWorkspacePrefix + base::NumberToString(position->second + 1);
  } else if (command_id == kToggleFloatingSidebar) {
    shortcut_id = shortcuts::kToggleSidebarFloating;
  } else if (command_id == kToggleSidebarVisibility) {
    shortcut_id = shortcuts::kToggleSidebarVisibility;
  } else {
    return false;
  }
  const std::vector<ui::Accelerator> keys = shortcuts::EffectiveAccelerators(
      shortcuts::ReadOverrides(*browser_->GetProfile()->GetPrefs()),
      shortcut_id);
  if (keys.empty()) {
    return false;
  }
  *accelerator = keys.front();
  return true;
}

bool BrowserSidebarHostView::IsCommandIdChecked(int command_id) const {
  if (command_id == kToggleFavoritesSection) {
    return appearance::IsSidebarFavoritesVisible(
        *browser_->GetProfile()->GetPrefs());
  }
  if (command_id == kToggleBookmarkShelf) {
    return appearance::IsSidebarBookmarkShelfVisible(
        *browser_->GetProfile()->GetPrefs());
  }
  if (command_id == kToggleUnreadBadges) {
    return appearance::IsSidebarUnreadBadgeEnabled(
        *browser_->GetProfile()->GetPrefs());
  }
  if (command_id == kToggleSidebarPosition) {
    return IsBrowserSidebarOnTrailingEdge(*browser_->GetProfile()->GetPrefs());
  }
  if (command_id >= kArchivePolicyCommandBase &&
      command_id < kArchivePolicyCommandBase + 5) {
    const auto workspace_id = context_.archive_workspace_id;
    const auto* workspace =
        workspace_id ? FindWorkspace(*workspace_id) : nullptr;
    return workspace && static_cast<int>(workspace->archive_policy) ==
                            command_id - kArchivePolicyCommandBase;
  }
  if (command_id == kToggleFloatingSidebar) {
    return BrowserView::GetBrowserViewForBrowser(browser_.get())
               ->GetAhoiSidebarPresentationMode() ==
           SidebarPresentationMode::kFloating;
  }
  if (command_id == kSplitSideBySide || command_id == kSplitStacked) {
    tabs::TabInterface* tab = nullptr;
    if (context_.scope == ContextMenuScope::kOpenTab) {
      tab = context_.runtime_tab.get();
    } else if (context_.scope == ContextMenuScope::kTree &&
               context_.node_id.has_value()) {
      tab = session_bridge_->FindTabByTreeNodeId(*context_.node_id);
    }
    TabStripModel* model = session_bridge_->FindTabStripModelForTab(tab);
    const split_tabs::SplitTabData* split_data =
        tab && model && tab->GetSplit().has_value()
            ? model->GetSplitData(*tab->GetSplit())
            : nullptr;
    if (!split_data || !split_data->visual_data()) {
      return false;
    }
    const split_tabs::SplitTabLayout layout =
        split_data->visual_data()->split_layout();
    return command_id == kSplitSideBySide
               ? layout == split_tabs::SplitTabLayout::kSideBySide
               : layout == split_tabs::SplitTabLayout::kStacked;
  }
  if (command_id == kToggleNeverSleep) {
    tabs::TabInterface* tab = nullptr;
    if (context_.scope == ContextMenuScope::kOpenTab) {
      tab = context_.runtime_tab.get();
    } else if (context_.scope == ContextMenuScope::kTree &&
               context_.node_id.has_value()) {
      tab = session_bridge_->FindTabByTreeNodeId(*context_.node_id);
    }
    return tab && ahoi::memory::IsNeverSleep(tab);
  }
  if (context_.scope != ContextMenuScope::kWorkspace ||
      command_id < kActivateWorkspaceCommandBase) {
    return false;
  }
  const size_t index =
      static_cast<size_t>(command_id - kActivateWorkspaceCommandBase);
  if (index >= context_.workspace_ids.size() || !window_id_.has_value()) {
    return false;
  }
  return workspace_service_->GetActiveWorkspace(*window_id_) ==
         context_.workspace_ids[index];
}


std::vector<BrowserSidebarHostView::SwitcherWorkspace>
BrowserSidebarHostView::SwitcherWorkspaces() const {
  const bool isolated_profile =
      session::IsIsolatedWorkspaceProfile(browser_->GetProfile());
  const std::string own_profile_dir =
      browser_->GetProfile()->GetPath().BaseName().AsUTF8Unsafe();
  WorkspaceService* main_service = workspace_service_;
  SessionBridge* main_bridge = session_bridge_;
  if (isolated_profile) {
    Profile* main_profile = session::GetLoadedMainProfile();
    main_service = main_profile
                       ? WorkspaceServiceFactory::GetForProfile(main_profile)
                       : nullptr;
    main_bridge =
        main_profile ? SessionBridgeFactory::GetForProfile(main_profile)
                     : nullptr;
  }
  std::vector<session::DirectoryWorkspace> main_keys;
  std::map<base::Uuid, SwitcherWorkspace> details;
  if (main_service) {
    for (const tab_tree::Workspace& workspace :
         main_service->ordered_workspaces()) {
      main_keys.push_back(
          {.workspace_id = workspace.id, .sort_key = workspace.sort_key});
      details.emplace(
          workspace.id,
          SwitcherWorkspace{
              .key = main_keys.back(),
              .name = workspace.name,
              .icon = workspace.icon,
              .accent_argb = workspace.accent_argb,
              .own = !isolated_profile,
              .own_website_sessions =
                  main_bridge && main_bridge->HasOwnWebsiteSessions(workspace.id)});
    }
  }
  const std::vector<session::IsolatedProfileEntry> isolated =
      session::GetOpenableIsolatedWorkspaces();
  // ADR 0015: one item per linked Workspace, each naming its Profile.
  for (const session::IsolatedProfileEntry& entry : isolated) {
    for (const session::LinkedWorkspace& member :
         session::OpenableIsolatedProfileMembers(entry)) {
      details.emplace(
          member.workspace_id,
          SwitcherWorkspace{.key = {.workspace_id = member.workspace_id,
                                    .sort_key = member.sort_key,
                                    .profile_dir = entry.profile_dir},
                            .name = member.name,
                            .icon = member.icon,
                            .accent_argb = member.accent_argb,
                            .own = entry.profile_dir == own_profile_dir,
                            .profile_name = session::IsolatedProfileName(entry)});
    }
  }
  std::vector<SwitcherWorkspace> result;
  for (const session::DirectoryWorkspace& key :
       session::OrderDirectoryWorkspaces(main_keys, isolated)) {
    if (auto it = details.find(key.workspace_id); it != details.end()) {
      result.push_back(it->second);
    }
  }
  return result;
}

std::optional<size_t> BrowserSidebarHostView::ActiveSwitcherIndex(
    const std::vector<SwitcherWorkspace>& switcher) const {
  const std::optional<base::Uuid> active =
      session_bridge_->GetActiveWorkspaceForWindow(browser_);
  for (size_t index = 0; index < switcher.size(); ++index) {
    if (switcher[index].own && active == switcher[index].key.workspace_id) {
      return index;
    }
  }
  return std::nullopt;
}

bool BrowserSidebarHostView::ActivateSwitcherWorkspace(
    const SwitcherWorkspace& target,
    WorkspaceActivationSource source) {
  if (target.own) {
    return session_bridge_->SetActiveWorkspaceForWindow(
        browser_, target.key.workspace_id, source);
  }
  if (target.key.profile_dir.empty()) {
    OpenMainWorkspaceByHandOver(target.key.workspace_id);
  } else {
    OpenIsolatedWorkspaceByHandOver(target.key);
  }
  return true;
}

}  // namespace ahoi::sidebar
