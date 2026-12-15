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

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_service.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/command_service_factory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/ui/appearance/appearance_prefs.h"
#include "ahoi/browser/ui/appearance/appearance_views.h"
#include "ahoi/browser/ui/appearance/glass_material.h"
#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_bookmark_shelf_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_control_indicator_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_discovery_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_media_overlay_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_list_host.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tabs_surface_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/sidebar/sidebar_workspace_dots_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_workspace_header_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/icubridge/default_icu_locale.h"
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
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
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
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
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
#include "content/public/browser/storage_partition.h"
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
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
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
BrowserSidebarHostView::BrowserSidebarHostView(
    BrowserWindowInterface* browser,
    SessionBridge* session_bridge,
    WorkspaceService* workspace_service,
    ModalOverlayController* modal_overlay_controller)
    : browser_(browser),
      session_bridge_(session_bridge),
      workspace_service_(workspace_service),
      modal_overlay_controller_(modal_overlay_controller),
      tab_strip_model_(browser->GetTabStripModel()),
      controller_(std::make_unique<SidebarTreeController>(
          session_bridge->tab_tree_store())) {
  CHECK(modal_overlay_controller_);
  CHECK(browser_);
  CHECK(session_bridge_);
  CHECK(session_bridge_->tab_tree_store());
  CHECK(workspace_service_);
  CHECK(tab_strip_model_);
  // The ACP endpoint has the profile's lifetime; asking for it here is
  // idempotent and keeps the control surface free of a global owner. It starts
  // only while `ahoi.control.enabled` is set.
  ahoi::control::ControlServiceFactory::GetForProfile(browser_->GetProfile());
  favicon_service_ = FaviconServiceFactory::GetForProfile(
      browser_->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS);
  site_favicon_fetcher_ = std::make_unique<SiteFaviconFetcher>(
      browser_->GetProfile()
          ->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      favicon_service_);
  history_service_ = HistoryServiceFactory::GetForProfile(
      browser_->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS);
  // SessionBridge and CommandServiceFactory both reject OTR and non-regular
  // profiles. Keep that boundary explicit here as well: discovery must never
  // expose another profile's durable tree or recently-closed session list.
  Profile* const profile = browser_->GetProfile();
  if (profile && profile->IsRegularProfile() && !profile->IsOffTheRecord()) {
    command_service_ = CommandServiceFactory::GetForProfile(profile);
    if (command_service_) {
      discovery_model_ = std::make_unique<SidebarDiscoveryModel>(
          command_service_, TabRestoreServiceFactory::GetForProfile(profile));
    }
  }
  tab_preview_controller_ = std::make_unique<SidebarTabPreviewController>(
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const SidebarTabPreviewTarget& target)
              -> std::optional<SidebarTabPreviewData> {
            return host ? host->ResolveTabPreviewData(target) : std::nullopt;
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const SidebarTabPreviewTarget& target, const views::View* anchor) {
            return host && host->ValidateTabPreviewAnchor(target, anchor);
          },
          weak_ptr_factory_.GetWeakPtr()));
  tab_preview_controller_->SetActionCallback(
      base::BindRepeating(&BrowserSidebarHostView::RunTabCardAction,
                          weak_ptr_factory_.GetWeakPtr()));

  SetPreferredSize(gfx::Size(visual_style::kSidebarWidthDefault, 480));
  // The appearance resolver installs the themed opaque/glass surface after
  // the child hierarchy exists. Keeping this container transparent here lets
  // the resolver's backdrop blur sample the browser content behind the tree.
  SetBackground(nullptr);
  GetViewAccessibility().SetRole(ax::mojom::Role::kGenericContainer);
  GetViewAccessibility().SetName(u"AhoiBrowser");

  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::TLBR(visual_style::kSidebarTopInset,
                        visual_style::kSidebarHorizontalInset,
                        visual_style::kSidebarBottomInset,
                        visual_style::kSidebarHorizontalInset),
      visual_style::kSidebarSectionSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // The header keeps the workspace name readable: secondary actions move
  // into the selector's menu and the dots hide before the name elides.
  auto workspace_header = std::make_unique<SidebarWorkspaceHeaderView>();
  auto workspace_selector_host = std::make_unique<views::View>();
  workspace_selector_host->SetPreferredSize(
      gfx::Size(0, visual_style::kSidebarActionCellHeight));
  workspace_selector_host->SetLayoutManager(
      std::make_unique<views::FillLayout>());
  workspace_button_ =
      workspace_selector_host->AddChildView(CreateWorkspaceSelectorButton(
          base::BindRepeating(&BrowserSidebarHostView::OnWorkspacePressed,
                              base::Unretained(this))));

  // The drag-only target is a sibling of the selector inside a fixed-height
  // FillLayout. It therefore covers the workspace name while dragging but can
  // never insert a row or move the saved/open-tab surfaces below it.
  new_group_drop_target_ =
      workspace_selector_host->AddChildView(CreateNewGroupDropTargetView(
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host,
                 const base::Uuid& node_id) {
                if (!host ||
                    !host->controller_->view_model().GetNode(node_id)) {
                  return false;
                }
                host->ShowCreateGroupDialog(node_id);
                return host && host->group_dialog_.widget;
              },
              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host,
                 int runtime_tab_handle) {
                if (!host || !host->FindTemporaryTab(runtime_tab_handle)) {
                  return false;
                }
                host->ShowCreateGroupDialogForTemporaryTab(runtime_tab_handle);
                return host && host->group_dialog_.widget;
              },
              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              &BrowserSidebarHostView::ClaimDropTargetPresentation,
              weak_ptr_factory_.GetWeakPtr())));
  SetNewGroupDropTargetVisible(new_group_drop_target_, false);

  views::View* workspace_selector_host_ptr =
      workspace_header->AddChildView(std::move(workspace_selector_host));
  workspace_header->SetSelector(workspace_selector_host_ptr,
                                workspace_button_);
  if (discovery_model_) {
    workspace_header->AddChildView(CreateSidebarHeaderActionButton(
        base::BindRepeating(&BrowserSidebarHostView::OnSidebarDiscoveryPressed,
                            weak_ptr_factory_.GetWeakPtr()),
        vector_icons::kSearchIcon,
        l10n_util::GetStringUTF16(IDS_AHOI_SIDEBAR_DISCOVERY_SEARCH)));
  }
  // The floating presentation lives in the "more" menu (design 2026-11-07):
  // the header keeps only search, hide and more.
  views::View* const hide_sidebar_button =
      workspace_header->AddChildView(CreateSidebarHeaderActionButton(
          base::BindRepeating(
              &BrowserSidebarHostView::OnSidebarHeaderActionPressed,
              weak_ptr_factory_.GetWeakPtr(),
              /*toggle_visibility=*/true),
          kLeftPanelCloseFlippableIcon,
          l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_HIDE_SIDEBAR)));
  hide_sidebar_button_ = hide_sidebar_button;
  // Hiding is also an item of the selector's own menu, so it is the action
  // that may collapse; search and more always stay.
  workspace_header->MarkCollapsibleAction(hide_sidebar_button);
  // Both optional sections remain recoverable from this persistent action,
  // including when the sidebar is narrow or both sections are hidden.
  sidebar_sections_button_ =
      workspace_header->AddChildView(CreateSidebarHeaderActionButton(
          base::BindRepeating(&BrowserSidebarHostView::ShowSidebarSectionsMenu,
                              weak_ptr_factory_.GetWeakPtr()),
          kMoreVertIcon,
          base::i18n::GetDefaultIcuLocale().language_subtag() == "de"
              ? u"Weitere Optionen"
              : u"More options"));
  sidebar_sections_button_->GetViewAccessibility().SetHasPopup(
      ax::mojom::HasPopup::kMenu);
  AddChildView(std::move(workspace_header));
  SetWorkspaceSelectorPresentation(workspace_button_, u"Ahoi", u"A",
                                   visual_style::kDefaultAccent);
  workspace_button_->set_context_menu_controller(this);

  auto favorites_section = std::make_unique<views::View>();
  auto* favorites_layout =
      favorites_section->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(),
          visual_style::kBookmarkShelfVerticalInset));
  favorites_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  favorites_view_ =
      favorites_section->AddChildView(std::make_unique<SidebarFavoritesView>(
          &controller_->view_model(), session_bridge_->tab_tree_store(),
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host) {
                return host ? host->SidebarFavoriteItems()
                            : std::vector<SidebarFavoritesView::Item>();
              },
              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(&BrowserSidebarHostView::ActivateSidebarFavorite,
                              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(&BrowserSidebarHostView::CloseSidebarFavorite,
                              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(&BrowserSidebarHostView::ShowSidebarFavoriteMenu,
                              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              &BrowserSidebarHostView::AddCurrentSidebarFavorite,
              weak_ptr_factory_.GetWeakPtr()),
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host) {
                return host && host->CanAddCurrentSidebarFavorite();
              },
              weak_ptr_factory_.GetWeakPtr())));
  favorites_section_ = AddChildView(std::move(favorites_section));

  // Bookmarks are durable navigation shortcuts, not saved or temporary tabs.
  // Keep their horizontally scrolling shelf fixed above the independently
  // scrolling tab surface so the three concepts remain visually and
  // behaviorally separate at every sidebar height.
  auto bookmark_shelf = CreateSidebarBookmarkShelfView(browser_);
  AddChildView(std::move(bookmark_shelf));

  auto tabs_surface = CreateSidebarTabsSurfaceView();
  auto* tabs_surface_layout =
      tabs_surface->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  tabs_surface_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  const bool german_sidebar =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  const auto add_section_gap = [&]() {
    auto gap = std::make_unique<views::View>();
    gap->SetPreferredSize(gfx::Size(0, visual_style::kSidebarSectionSpacing));
    tabs_surface->AddChildView(std::move(gap));
  };
  // WP-14: the three areas carry no section headings any more. The host's
  // section spacing separates favorites, bookmarks and the tab surface, and the
  // divider below separates saved pages from open tabs.
  auto tree = std::make_unique<SidebarTreeView>(
      controller_.get(), this,
      l10n_util::GetStringUTF16(IDS_AHOI_SIDEBAR_TREE_ACCESSIBLE_NAME),
      l10n_util::GetStringUTF16(IDS_AHOI_SPLIT_WITH_PREFIX));
  tree_view_ = tree.get();
  SidebarTabListAccess::Install(this);
  tabs_surface->AddChildView(std::move(tree));

  add_section_gap();
  // The divider keeps its hairline and the "Close all" action; only the
  // section name is gone, so the action stays reachable without a heading.
  open_tabs_header_ = tabs_surface->AddChildView(CreateSidebarSectionDivider(
      base::BindRepeating(&BrowserSidebarHostView::CloseAllTemporaryTabs,
                          base::Unretained(this)),
      german_sidebar ? u"Alle schließen" : u"Close all", std::u16string(),
      german_sidebar ? u"Alle nicht angehefteten Tabs schließen"
                     : u"Close all unpinned tabs"));
  // Design 2026-11-07: a fixed "+ Neuer Tab" row heads the temporary tabs.
  // It is a sibling of open_tabs_container_, which is rebuilt on refresh.
  tabs_surface->AddChildView(CreateSidebarNewTabRow(
      base::BindRepeating(&BrowserSidebarHostView::RunBrowserCommand,
                          weak_ptr_factory_.GetWeakPtr(), IDC_NEW_TAB),
      gfx::RemoveAccelerator(l10n_util::GetStringUTF16(IDS_NEW_TAB))));

  auto open_tabs = CreateOpenTabsDropTargetView(
      base::BindRepeating(&BrowserSidebarHostView::CanDropOpenTabToTemporary,
                          base::Unretained(this)),
      base::BindRepeating(&BrowserSidebarHostView::DropOpenTabToTemporary,
                          base::Unretained(this)),
      base::BindRepeating(&BrowserSidebarHostView::ClaimDropTargetPresentation,
                          weak_ptr_factory_.GetWeakPtr()));
  open_tabs->GetViewAccessibility().SetRole(ax::mojom::Role::kTabList);
  open_tabs->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_TAB_SEARCH_OPEN_TABS));
  open_tabs_container_ = tabs_surface->AddChildView(std::move(open_tabs));
  SidebarTabListAccess::InstallOpenTabs(this);
  // ScrollView expands its contents to at least the viewport. Giving the
  // temporary-tab target the remaining height makes the entire free lower
  // sidebar a valid saved-to-temporary or split-detach drop zone instead of
  // requiring a hit on the narrow list itself.
  tabs_surface_layout->SetFlexForView(open_tabs_container_, 1,
                                      /*use_min_size=*/true);

  auto remote_tabs_header = std::make_unique<views::View>();
  auto* remote_header_layout =
      remote_tabs_header->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal,
          gfx::Insets::TLBR(10, 8, 4, 8)));
  remote_header_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  auto* remote_header_label = remote_tabs_header->AddChildView(
      std::make_unique<views::Label>(l10n_util::GetStringUTF16(
          IDS_HISTORY_OPEN_TABS_MENU_ITEM)));
  remote_header_label->SetSubpixelRenderingEnabled(false);
  remote_header_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  remote_header_label->SetEnabledColor(visual_style::kMutedText);
  remote_tabs_header_ =
      tabs_surface->AddChildView(std::move(remote_tabs_header));
  remote_tabs_header_->SetVisible(false);

  auto remote_tabs = std::make_unique<views::View>();
  auto* remote_tabs_layout =
      remote_tabs->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  remote_tabs_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  remote_tabs_container_ = tabs_surface->AddChildView(std::move(remote_tabs));
  remote_tabs_container_->SetVisible(false);
  // Cross-device rows are part of the tab list, not a detached management
  // page. Keep them immediately below the saved tree and above temporary
  // local tabs; the latter may flex into otherwise unused sidebar height.
  tabs_surface->ReorderChildView(remote_tabs_header_, 3);
  tabs_surface->ReorderChildView(remote_tabs_container_, 4);
  auto* const mini_player_scroll_inset =
      tabs_surface->AddChildView(std::make_unique<views::View>());
  mini_player_scroll_inset->SetPreferredSize(gfx::Size());

  auto scroll = std::make_unique<views::ScrollView>();
  // ScrollView owns an additional viewport (and, with layered scrolling, a
  // contents layer). Clearing only this View's Background leaves those inner
  // surfaces filled with the default theme color after a theme change, making
  // the lower half of the sidebar look like a separate opaque panel.
  scroll->SetBackgroundColor(std::nullopt);
  scroll->SetDrawOverflowIndicator(false);
  scroll->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  // Re-query SidebarTabsSurfaceView with the live viewport width on every
  // layout pass. Without this, ScrollView keeps the contents' former preferred
  // width after a native sidebar resize, so the separator and "Clear all"
  // action remain at their old x position and are clipped by the new viewport.
  scroll->SetUseContentsPreferredSize(true);
  scroll->SetContents(std::move(tabs_surface));
  auto media_overlay =
      CreateMiniPlayerOverlay(std::move(scroll), mini_player_scroll_inset);
  media_overlay_view_ = media_overlay.get();
  if (discovery_model_) {
    auto discovery = std::make_unique<SidebarDiscoveryView>(
        discovery_model_.get(), std::move(media_overlay),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               const std::u16string& query,
               const std::vector<SidebarDiscoveryItem>& items) {
              return host ? host->ApplySidebarDiscoveryFilter(query, items)
                          : std::set<std::string>();
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               SidebarDiscoveryView::PrimaryResultAction action) {
              return host && host->HandleSidebarDiscoveryPrimaryResult(action);
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host,
               const CommandItem& item) {
              return host && host->ActivateSidebarDiscoveryCommand(item);
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host, SessionID entry_id) {
              return host && host->RestoreSidebarDiscoveryEntry(entry_id);
            },
            weak_ptr_factory_.GetWeakPtr()),
        base::BindRepeating(&BrowserSidebarHostView::CloseSidebarDiscovery,
                            weak_ptr_factory_.GetWeakPtr()));
    discovery_view_ = AddChildView(std::move(discovery));
    // Discovery's BoxLayout minimum includes the complete tab-tree height;
    // this outer viewport must shrink so the fixed footer stays in the window.
    layout->SetFlexForView(discovery_view_, 1, /*use_min_size=*/false);
  } else {
    media_overlay_view_ = AddChildView(std::move(media_overlay));
    layout->SetFlexForView(media_overlay_view_, 1, /*use_min_size=*/false);
  }

  // AC-58, P12, Z7: while an ACP client is connected the sidebar shows a calm
  // "Control active · Claude Code, Codex" line above the Workspace strip; a
  // click offers "Disconnect <name>" per client and "Disconnect all clients".
  // The endpoint is profile-owned, so the callbacks resolve it from the
  // window's profile instead of holding a service pointer.
  Profile* const control_profile = browser_->GetProfile();
  AddChildView(std::make_unique<SidebarControlIndicatorView>(
      base::BindRepeating(
          [](Profile* profile) {
            std::vector<SidebarControlClient> clients;
            auto* service =
                control::ControlServiceFactory::GetForProfile(profile);
            if (service && service->server()) {
              for (const control::ConnectedClient& client :
                   service->server()->ConnectedClients()) {
                clients.push_back({client.connection_id, client.name});
              }
            }
            return clients;
          },
          control_profile),
      base::BindRepeating(
          [](Profile* profile, int64_t connection_id) {
            auto* service =
                control::ControlServiceFactory::GetForProfile(profile);
            if (service && service->server()) {
              service->server()->DisconnectClient(connection_id);
            }
          },
          control_profile),
      base::BindRepeating(
          [](Profile* profile) {
            auto* service =
                control::ControlServiceFactory::GetForProfile(profile);
            if (service && service->server()) {
              service->server()->DisconnectAllClients();
            }
          },
          control_profile)));

  // WP-14: the Workspace slider closes the scrolling surface above the footer.
  // It follows the selector's switcher order (ADR 0011 step 2) and activates
  // through the same Workspace path as the selector's own dots.
  AddChildView(std::make_unique<SidebarWorkspaceDotsView>(
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host) {
            std::vector<SidebarWorkspaceDotItem> items;
            if (!host) {
              return items;
            }
            const std::vector<SwitcherWorkspace> switcher =
                host->SwitcherWorkspaces();
            const std::optional<size_t> active =
                host->ActiveSwitcherIndex(switcher);
            items.reserve(switcher.size());
            for (size_t index = 0; index < switcher.size(); ++index) {
              items.push_back(SidebarWorkspaceDotItem{
                  .workspace_id = switcher[index].key.workspace_id,
                  .name = switcher[index].name,
                  .active = active == index});
            }
            return items;
          },
          weak_ptr_factory_.GetWeakPtr()),
      base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const base::Uuid& workspace_id) {
            if (host) {
              (void)host->ActivateWorkspaceById(workspace_id);
            }
          },
          weak_ptr_factory_.GetWeakPtr())));

  auto actions = std::make_unique<views::View>();
  // No bar behind the row: each footer button carries its own quiet resting
  // surface (see CreateSidebarActionButton) and deepens it on hover.
  auto* actions_layout =
      actions->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(2, 0),
          visual_style::kSidebarFooterSpacing));
  actions_layout->set_main_axis_alignment(
      views::BoxLayout::MainAxisAlignment::kStart);
  actions_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  const auto add_action = [&](int command_id, const gfx::VectorIcon& icon,
                              int label_id) {
    auto* action = actions->AddChildView(CreateSidebarActionButton(
        base::BindRepeating(&BrowserSidebarHostView::RunBrowserCommand,
                            weak_ptr_factory_.GetWeakPtr(), command_id),
        // Chromium menu strings carry Windows mnemonics ("&Verlauf").
        icon, gfx::RemoveAccelerator(l10n_util::GetStringUTF16(label_id))));
    actions_layout->SetFlexForView(action, 1);
  };
  auto* split_action = actions->AddChildView(CreateSidebarSplitActionCell(
      base::BindRepeating(&BrowserSidebarHostView::RunBrowserCommand,
                          weak_ptr_factory_.GetWeakPtr(), IDC_NEW_TAB),
      vector_icons::kAddWeight500CustomIcon,
      gfx::RemoveAccelerator(l10n_util::GetStringUTF16(IDS_NEW_TAB)),
      base::BindRepeating(&BrowserSidebarHostView::RunBrowserCommand,
                          weak_ptr_factory_.GetWeakPtr(),
                          IDC_NEW_INCOGNITO_WINDOW),
      kIncognitoIcon,
      gfx::RemoveAccelerator(
          l10n_util::GetStringUTF16(IDS_NEW_INCOGNITO_WINDOW))));
  actions_layout->SetFlexForView(split_action, 2);
  add_action(IDC_SHOW_DOWNLOADS, vector_icons::kDownloadIcon,
             IDS_DOWNLOAD_HISTORY_TITLE);
  add_action(IDC_SHOW_HISTORY, vector_icons::kHistoryIcon, IDS_HISTORY_MENU);
  add_action(IDC_OPTIONS, vector_icons::kSettingsChromeRefreshOldIcon,
             IDS_SETTINGS);
  sidebar_actions_ = AddChildView(std::move(actions));

  // The drag-only action overlays the workspace pill at exactly the same
  // bounds. It therefore remains easy to hit without changing the scroll
  // viewport or moving any saved/temporary tab while AppKit owns the drag.

  workspace_service_->AddObserver(this);
  tab_strip_model_->AddObserver(this);
  session_presentation_subscription_ =
      session_bridge_->AddRuntimePresentationChangedCallback(
          base::BindRepeating(
              [](base::WeakPtr<BrowserSidebarHostView> host) {
                if (host) {
                  host->OnSessionPresentationChanged();
                  host->favorites_view_->ScheduleRefresh();
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
  // Parent-only mutations/Undo do not change a tab's temporary status or
  // Workspace. Reproject after every committed tree snapshot as well.
  tab_tree_presentation_subscription_ =
      session_bridge_->AddTabTreeSnapshotChangedCallback(base::BindRepeating(
          [](base::WeakPtr<BrowserSidebarHostView> host,
             const tab_tree::TabTreeSnapshot&) {
            if (host) {
              host->ScheduleRuntimePresentationRefresh();
            }
          },
          weak_ptr_factory_.GetWeakPtr()));
  window_id_ = session_bridge_->GetWindowId(browser_);
  shared_tab_capture_subscription_ =
      session_bridge_->AddSharedTabCaptureCallback(base::BindRepeating(
          &BrowserSidebarHostView::PublishRequestedSharedTabCapture,
          weak_ptr_factory_.GetWeakPtr()));
  ActivateInitialWorkspace();
  UpdateWorkspaceSelectorIndicators();
  SynchronizeSelection();
  // Project the local TabStrip/session state before attaching remote sync.
  // CloudKit transport, device snapshots and thumbnail work must never hold
  // the first interactive sidebar frame hostage.
  RefreshRuntimePresentation();

  profile_sync_service_ =
      sync::ProfileSyncServiceFactory::GetForProfile(browser_->GetProfile());

  appearance_signal_source_ =
      std::make_unique<appearance::AppearanceRuntimeSignalSource>(
          browser_->GetProfile()->GetPrefs(),
          base::BindRepeating(&BrowserSidebarHostView::OnAppearanceChanged,
                              weak_ptr_factory_.GetWeakPtr()));
  PrefService* const prefs = browser_->GetProfile()->GetPrefs();
  appearance_pref_change_registrar_.Init(prefs);
  // The unread badge only needs the open rows rebuilt, which the section
  // update ends with.
  for (const char* key : {appearance::kSidebarBookmarkShelfVisiblePref,
                          appearance::kSidebarFavoritesVisiblePref,
                          appearance::kSidebarUnreadBadgeEnabledPref,
                          bookmarks::prefs::kShowBookmarkBar}) {
    if (prefs->FindPreference(key)) {
      appearance_pref_change_registrar_.Add(
          key, base::BindRepeating(
                   &BrowserSidebarHostView::UpdateSidebarSectionsVisibility,
                   weak_ptr_factory_.GetWeakPtr()));
    }
  }
  if (prefs->FindPreference(appearance::kSidebarFavoritesPref)) {
    appearance_pref_change_registrar_.Add(
        appearance::kSidebarFavoritesPref,
        base::BindRepeating(
            [](base::WeakPtr<BrowserSidebarHostView> host) {
              if (host) {
                host->favorites_view_->ScheduleRefresh();
                host->SynchronizeSelection();
                host->ScheduleRuntimePresentationRefresh();
              }
            },
            weak_ptr_factory_.GetWeakPtr()));
  }
  UpdateSidebarSectionsVisibility();
  favorites_view_->Refresh();
  if (prefs->FindPreference(appearance::kSidebarPageTintEnabledPref)) {
    appearance_pref_change_registrar_.Add(
        appearance::kSidebarPageTintEnabledPref,
        base::BindRepeating(&BrowserSidebarHostView::RefreshPageTint,
                            weak_ptr_factory_.GetWeakPtr(),
                            /*allow_animation=*/true));
  }
  const auto refresh_density = base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        if (host) {
          appearance::SetSidebarDensityForView(
              host.get(), appearance::GetSidebarDensity(
                              *host->browser_->GetProfile()->GetPrefs()));
          host->tree_view_->OnSidebarDensityChanged();
        }
      },
      weak_ptr_factory_.GetWeakPtr());
  if (prefs->FindPreference(appearance::kSidebarDensityPref)) {
    appearance_pref_change_registrar_.Add(appearance::kSidebarDensityPref,
                                         refresh_density);
  }
  refresh_density.Run();
  OnAppearanceChanged(appearance_signal_source_->policy());
}

void BrowserSidebarHostView::VisibilityChanged(views::View* starting_from,
                                               bool is_visible) {
  views::View::VisibilityChanged(starting_from, is_visible);
  if (is_visible) {
    PresentSidebarVisibilityAction();
  }
}

// A hidden sidebar is drawn only while it is revealed at the window edge.
// There the header's visibility action pins it again (#106 K1), so the button
// is named after that action for its tooltip and VoiceOver.
void BrowserSidebarHostView::PresentSidebarVisibilityAction() {
  auto* const action = views::AsViewClass<views::Button>(hide_sidebar_button_);
  if (!action || !browser_) {
    return;
  }
  // Null while BrowserView is still being built (the host is created there).
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser_.get());
  if (!browser_view) {
    return;
  }
  const bool revealed = browser_view->GetAhoiSidebarPresentationMode() ==
                        SidebarPresentationMode::kHidden;
  const std::u16string name =
      revealed ? StructureText(u"Seitenleiste anheften", u"Pin sidebar")
               : l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_HIDE_SIDEBAR);
  action->SetAccessibleName(name);
  action->SetTooltipText(name);
}

}  // namespace ahoi::sidebar
