// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host.h"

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
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_private.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/visual_style.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_MAC)
#include "ahoi/browser/ui/shell/background_test_mode_mac.h"
#endif
#include "base/check.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/logging.h"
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
#include "ui/base/mojom/menu_source_type.mojom.h"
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

std::unique_ptr<views::View> CreateBrowserSidebarHost(
    BrowserWindowInterface* browser,
    ModalOverlayController* modal_overlay_controller) {
  if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !browser->GetProfile() || !modal_overlay_controller) {
    return nullptr;
  }
  if (browser->GetProfile()->IsOffTheRecord()) {
    if (!browser->GetProfile()->GetOriginalProfile()->IsRegularProfile()) {
      return nullptr;
    }
    return std::make_unique<PrivateBrowserSidebarHostView>(browser);
  }
  if (!browser->GetProfile()->IsRegularProfile()) {
    return nullptr;
  }
  SessionBridge* session_bridge =
      SessionBridgeFactory::GetForProfile(browser->GetProfile());
  WorkspaceService* workspace_service =
      WorkspaceServiceFactory::GetForProfile(browser->GetProfile());
  if (!session_bridge || !session_bridge->is_operational() ||
      !session_bridge->tab_tree_store() || !workspace_service) {
    return nullptr;
  }
  return std::make_unique<BrowserSidebarHostView>(
      browser, session_bridge, workspace_service, modal_overlay_controller);
}

views::View* GetPrivateBrowserSidebarTabContainer(views::View* sidebar_host) {
  auto* host = views::AsViewClass<PrivateBrowserSidebarHostView>(sidebar_host);
  return host ? host->tab_container() : nullptr;
}

void NotifyBrowserSidebarPresentationSettled(views::View* sidebar_host) {
  if (auto* host =
          views::AsViewClass<PrivateBrowserSidebarHostView>(sidebar_host)) {
    host->RefreshAppearance();
    return;
  }
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (host) {
    host->OnSidebarPresentationSettled();
  }
}

bool UndoBrowserSidebarMutation(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->UndoLastMutationIfAvailable();
}

bool ActivateRelativeBrowserWorkspace(views::View* sidebar_host, int delta) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ActivateRelativeWorkspace(delta);
}

bool ActivateRelativeBrowserWorkspaceByGesture(views::View* sidebar_host,
                                               int delta) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ActivateRelativeWorkspaceByGesture(delta);
}

base::WeakPtr<tabs::TabInterface> ResolveRelativeBrowserRuntimeTab(
    views::View* sidebar_host,
    int delta) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host ? host->ResolveRelativeRuntimeTab(delta) : nullptr;
}

bool ActivateRelativeBrowserRuntimeTab(views::View* sidebar_host, int delta) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ActivateRelativeRuntimeTab(delta);
}

bool ResolveBrowserSidebarTabStep(views::View* sidebar_host,
                                  int delta,
                                  base::WeakPtr<tabs::TabInterface>* target) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (!host) {
    return false;
  }
  *target = host->ResolveRelativeRuntimeTab(delta);
  return true;
}

bool ResolveBrowserSidebarNumberedTab(
    views::View* sidebar_host,
    std::optional<size_t> index,
    base::WeakPtr<tabs::TabInterface>* target) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (!host) {
    return false;
  }
  *target = host->ResolveNumberedRuntimeTab(index);
  return true;
}

bool ActivateBrowserWorkspaceAtIndex(views::View* sidebar_host, size_t index) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ActivateWorkspaceAtIndex(index);
}

bool ActivateBrowserWorkspaceById(views::View* sidebar_host,
                                  const base::Uuid& workspace_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ActivateWorkspaceById(workspace_id);
}

bool RevealBrowserSidebarFolder(views::View* sidebar_host,
                                const base::Uuid& folder_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->RevealFolder(folder_id);
}

bool RevealActiveBrowserSidebarTab(views::View* sidebar_host, bool dry_run) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->RevealActiveTab(dry_run);
}

bool CanMoveBrowserSidebarSelectionToWorkspace(views::View* sidebar_host,
                                               const base::Uuid& workspace_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->MoveSelectionToWorkspace(workspace_id,
                                                /*dry_run=*/true);
}

bool MoveBrowserSidebarSelectionToWorkspace(views::View* sidebar_host,
                                            const base::Uuid& workspace_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->MoveSelectionToWorkspace(workspace_id,
                                                /*dry_run=*/false);
}

bool CanShowBrowserSidebarTabOrganization(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ShowTabOrganizationDialog(/*dry_run=*/true);
}

bool ShowBrowserSidebarTabOrganization(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ShowTabOrganizationDialog(/*dry_run=*/false);
}

bool CanShowBrowserSidebarWorkspaceMerge(views::View* sidebar_host,
                                         const base::Uuid& target_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ShowWorkspaceMergeDialog(target_id, /*dry_run=*/true);
}

bool ShowBrowserSidebarWorkspaceMerge(views::View* sidebar_host,
                                      const base::Uuid& target_id) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ShowWorkspaceMergeDialog(target_id, /*dry_run=*/false);
}

bool ToggleBrowserSidebarFloating(views::View* sidebar_host) {
  if (auto* host =
          views::AsViewClass<PrivateBrowserSidebarHostView>(sidebar_host)) {
    return host->ToggleFloatingSidebar();
  }
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ToggleFloatingSidebar();
}

bool ToggleBrowserSidebarVisibility(views::View* sidebar_host) {
  if (auto* host =
          views::AsViewClass<PrivateBrowserSidebarHostView>(sidebar_host)) {
    return host->ToggleSidebarVisibility();
  }
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->ToggleSidebarVisibility();
}

bool RestoreBrowserSidebar(views::View* sidebar_host) {
  if (auto* host =
          views::AsViewClass<PrivateBrowserSidebarHostView>(sidebar_host)) {
    return host->RestoreSidebar();
  }
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->RestoreSidebar();
}

bool ToggleBrowserSidebarDiscovery(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (!host || !host->discovery_view_) {
    return false;
  }
  host->ToggleSidebarDiscovery();
  return true;
}

BrowserSidebarSplitDropSource ResolveBrowserSidebarSplitDropSource(
    views::View* sidebar_host,
    const drag::SidebarTabDragPayload& payload,
    bool activate_saved_page) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host ? host->ResolveSplitDropSource(payload, activate_saved_page)
              : BrowserSidebarSplitDropSource();
}

void BeginBrowserSidebarSplitPaneDrag(
    views::View* sidebar_host,
    const drag::SidebarTabDragPayload& payload) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (host) {
    host->BeginSplitPaneDrag(payload);
  }
}

void CancelBrowserSidebarSplitDropDrag(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (host) {
    host->CancelSplitDropDrag();
  }
}

void ClearBrowserSidebarDropTargetPresentation(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (host) {
    host->ClearDropTargetPresentation();
  }
}

bool IsBrowserSidebarDragActive(views::View* sidebar_host) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  return host && host->IsSidebarDragActive();
}

// The only reader of the host's private context menu runner outside the
// context menu paths themselves.
class BrowserSidebarHostMenuAccess {
 public:
  static views::MenuRunner* Runner(BrowserSidebarHostView& host) {
    return host.context_menu_runner_.get();
  }
  static void SetRunner(BrowserSidebarHostView& host,
                        std::unique_ptr<views::MenuRunner> runner) {
    host.context_menu_runner_ = std::move(runner);
  }
  static void ShowForE2e(std::unique_ptr<views::ViewTracker> view,
                         const std::string& kind) {
    auto* host = views::AsViewClass<BrowserSidebarHostView>(view->view());
    if (!host || !host->GetWidget()) {
      return;
    }
    const gfx::Point point =
        host->GetBoundsInScreen().origin() + gfx::Vector2d(48, 160);
    constexpr auto kMouse = ui::mojom::MenuSourceType::kMouse;
    tabs::TabInterface* tab =
        host->browser_->GetTabStripModel()->GetActiveTab();
    LOG(WARNING) << "E2E sidebar menu: " << kind;
    if (kind == "workspace") {
      host->ShowWorkspaceMenu(point, kMouse);
    } else if (kind == "saved" && tab) {
      host->ShowNodeContextMenu(
          host->session_bridge_->FindTreeNodeIdForTab(tab), point, kMouse);
    } else if (kind == "tab" && tab) {
      host->ShowOpenTabContextMenu(tab->GetWeakPtr(), point, kMouse);
    }
  }
};

void MaybeScheduleE2eSidebarMenu(views::View* sidebar_host) {
#if BUILDFLAG(IS_MAC)
  static constexpr char kSwitch[] = "ahoi-e2e-show-sidebar-menu";
  static bool scheduled = false;
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (scheduled || !sidebar_host || !IsBackgroundTestModeActive() ||
      !command_line.HasSwitch(kSwitch)) {
    return;
  }
  scheduled = true;
  const std::string value = command_line.GetSwitchValueASCII(kSwitch);
  const size_t colon = value.find(':');
  int seconds = 10;
  if (colon != std::string::npos &&
      !base::StringToInt(value.substr(colon + 1), &seconds)) {
    seconds = 10;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&BrowserSidebarHostMenuAccess::ShowForE2e,
                     std::make_unique<views::ViewTracker>(sidebar_host),
                     value.substr(0, colon)),
      base::Seconds(std::clamp(seconds, 1, 120)));
#endif
}

bool IsBrowserSidebarMenuRunning(views::View* sidebar_host) {
  if (GetPrivateBrowserSidebarTabContainer(sidebar_host)) {
    return IsSidebarMenuShowingWithin(sidebar_host);
  }
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  if (!host) {
    return false;
  }
  // The host's own context menus run through its runner; the bookmark
  // shelf, bookmark context and remote-tab menus register a presence token
  // anchored inside the host.
  views::MenuRunner* const runner = BrowserSidebarHostMenuAccess::Runner(*host);
  return (runner && runner->IsRunning()) || IsSidebarMenuShowingWithin(host);
}

void SetBrowserSidebarContextMenuRunnerForTesting(
    views::View* sidebar_host,
    std::unique_ptr<views::MenuRunner> runner) {
  auto* host = views::AsViewClass<BrowserSidebarHostView>(sidebar_host);
  CHECK(host);
  BrowserSidebarHostMenuAccess::SetRunner(*host, std::move(runner));
}

}  // namespace ahoi::sidebar
