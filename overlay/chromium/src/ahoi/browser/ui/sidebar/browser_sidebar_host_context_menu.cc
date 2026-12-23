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
#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/other_profile_media.h"
#include "ahoi/browser/ui/sidebar/other_profile_media_chromium.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_builders.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_split_preset_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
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
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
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

// A hidden sidebar opens its menus only while it is revealed at the window
// edge, where "hide" becomes "pin" (#106 K1).
bool IsSidebarHidden(BrowserWindowInterface* browser) {
  return BrowserView::GetBrowserViewForBrowser(browser)
             ->GetAhoiSidebarPresentationMode() ==
         SidebarPresentationMode::kHidden;
}

}  // namespace

// views::ContextMenuController:
void BrowserSidebarHostView::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (source == workspace_button_) {
    ShowWorkspaceMenu(screen_point, source_type);
    return;
  }
  if (const std::optional<base::Uuid> saved_node_id =
          GetSavedNodeForOpenTabView(source);
      saved_node_id.has_value() &&
      controller_->view_model().GetNode(*saved_node_id)) {
    ShowNodeContextMenu(saved_node_id, screen_point, source_type);
    return;
  }
  if (base::WeakPtr<tabs::TabInterface> open_tab = GetOpenTabForView(source)) {
    if (const auto id = session_bridge_->FindSharedTreeNodeIdForTab(open_tab.get());
        id && ShowMultiSelectionMenu(*id, screen_point, source_type)) {
      return;
    }
    ShowOpenTabContextMenu(std::move(open_tab), screen_point, source_type);
  }
}

void BrowserSidebarHostView::ShowOpenTabContextMenu(
    base::WeakPtr<tabs::TabInterface> tab,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (!tab || !GetWidget() || context_.scope != ContextMenuScope::kNone) {
    return;
  }
  context_.runtime_tab = tab;
  context_.scope = ContextMenuScope::kOpenTab;
  context_.node_id.reset();
  const bool has_page_action_target = CaptureContextPageActionTarget(tab.get());
  auto tab_menu = std::make_unique<menus::ActionMenuModel>(this);
  menus::ActionMenuModel& tab_menu_model = *tab_menu;
  context_.model = std::move(tab_menu);
  // #110: one builder for open and saved tabs (sidebar_menu_builders.h).
  TabMenuSpec spec;
  spec.open = true;
  spec.sleeping = ahoi::memory::IsTabSleeping(tab.get());
  spec.split = tab->GetSplit().has_value();
  spec.archive_split = spec.split;
  spec.page_actions = has_page_action_target;
  spec.reading_mode_available = CanOpenActivePageInReadingMode(browser_);
  if (spec.split) {
    context_.split_arrange_model = SidebarSplitPresetMenuModel::CreateFor(
        session_bridge_->FindTabStripModelForTab(tab.get()), tab.get());
    spec.split_arrange = context_.split_arrange_model.get();
  }
  const bool has_move_menu = BuildMoveToMenu(nullptr);
  if (AppendCrossLevelMoveItems(CrossLevelRootsForTab(tab.get()),
                                has_move_menu)) {
    spec.move_to = context_move_menu_model_.get();
  }
  context_.site_group_model = site_groups_->CreateTabMenu(tab.get());
  spec.site_group = context_.site_group_model.get();
  spec.destructive_color =
      GetColorProvider()->GetColor(visual_style::kErrorText);
  BuildTabMenu(spec, tab_menu_model, context_.tab_submenus, this,
               GetColorProvider()->GetColor(ui::kColorMenuIcon));

  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_.model.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  base::WeakPtr<BrowserSidebarHostView> alive =
      weak_ptr_factory_.GetWeakPtr();
  context_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, gfx::Rect(screen_point, gfx::Size()),
      views::MenuAnchorPosition::kTopLeft, source_type);
  if (!alive) {
    // A command closed the window inside the nested menu loop; the
    // members below belong to the destroyed view.
    return;
  }
  context_menu_runner_.reset();
  context_.model.reset();
  context_.tab_submenus = {};
  context_.split_arrange_model.reset();
  context_.site_group_model.reset();
  context_move_menu_model_.reset();
  context_move_submenu_models_.clear();
  context_.move_destinations.clear();
  context_.runtime_tab.reset();
  ClearContextPageActionTarget();
  context_.scope = ContextMenuScope::kNone;
}


void BrowserSidebarHostView::ShowWorkspaceMenu(
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (!GetWidget() || context_.scope != ContextMenuScope::kNone) {
    return;
  }
  if (!window_id_.has_value()) {
    window_id_ = session_bridge_->GetWindowId(browser_);
  }
  context_.scope = ContextMenuScope::kWorkspace;
  context_.node_id.reset();
  ClearContextPageActionTarget();
  context_.workspace_ids.clear();
  auto workspace_menu = std::make_unique<menus::ActionMenuModel>(this);
  workspace_menu->SetDestructive(kDeleteWorkspace);
  context_.model = std::move(workspace_menu);
  const bool isolated_profile =
      session::IsIsolatedWorkspaceProfile(browser_->GetProfile());
  context_.isolated_workspaces.clear();
  context_.main_workspace_ids.clear();
  context_.workspace_positions.clear();
  context_.offers_main_workspaces = false;
  context_.media_pause_targets.clear();
  const bool german =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  std::vector<std::u16string> media_pause_names;
  // ADR 0011 step 2 (handoff 048): one list in the process-wide order. The
  // check mark shows this window's Workspace; items of another Profile hand
  // this window's frame over to that Profile's window.
  const std::vector<SwitcherWorkspace> switcher = SwitcherWorkspaces();
  if (!switcher.empty()) {
    context_.model->AddTitle(StructureText(u"Workspaces", u"Workspaces"));
  }
  // One icon pipeline (sidebar_menu_icons.h, #110): every row carries an
  // icon, a Workspace its colour and emoji or initial.
  const SkColor icon_color = GetColorProvider()->GetColor(ui::kColorMenuIcon);
  const SkColor mark_fallback =
      GetColorProvider()->GetColor(visual_style::kAccent);
  for (size_t position = 0; position < switcher.size(); ++position) {
    const SwitcherWorkspace& workspace = switcher[position];
    // ADR 0011/0015 (V6-AK6): every non-shared Workspace states its level and
    // a separated one its Profile, in the title because native macOS menus
    // do not show minor text.
    std::u16string title = SwitcherWorkspaceTitle(workspace, german);
    // WS-ISO-18: a hidden window of another Profile may still play.
    if (!workspace.own && context_.media_pause_targets.size() < 99 &&
        OtherProfileWorkspacePlaysAudio(workspace.key.profile_dir,
                                        workspace.key.workspace_id)) {
      title = AudibleSwitcherTitle(title, german);
      context_.media_pause_targets.push_back(workspace.key);
      media_pause_names.push_back(workspace.name);
    }
    int command_id = 0;
    if (workspace.own) {
      command_id = kActivateWorkspaceCommandBase +
                   static_cast<int>(context_.workspace_ids.size());
      context_.workspace_ids.push_back(workspace.key.workspace_id);
      context_.model->AddCheckItem(command_id, title);
    } else if (workspace.key.profile_dir.empty()) {
      if (context_.main_workspace_ids.size() >= 99) {
        continue;
      }
      command_id = kOpenMainWorkspaceCommandBase +
                   static_cast<int>(context_.main_workspace_ids.size());
      context_.main_workspace_ids.push_back(workspace.key.workspace_id);
      context_.model->AddItem(command_id, title);
    } else {
      if (context_.isolated_workspaces.size() >= 99) {
        continue;
      }
      command_id = kOpenIsolatedWorkspaceCommandBase +
                   static_cast<int>(context_.isolated_workspaces.size());
      context_.isolated_workspaces.push_back(workspace.key);
      context_.model->AddItem(command_id, title);
    }
    context_.model->SetIcon(
        context_.model->GetItemCount() - 1,
        menus::WorkspaceMenuIcon(workspace.accent_argb, workspace.icon,
                                 workspace.name, mark_fallback));
    context_.workspace_positions.emplace(command_id, position);
  }
  // In a separated window whose main Profile is not loaded, its Workspaces
  // are not known yet; this entry loads it.
  if (isolated_profile && !session::GetLoadedMainProfile()) {
    context_.offers_main_workspaces = true;
    context_.model->AddItemWithIcon(
        kOpenMainWorkspacesCommand,
        StructureText(u"Haupt-Workspaces öffnen", u"Open main Workspaces"),
        menus::MenuIcon(vector_icons::kFolderFlippableIcon, icon_color));
  }
  // ADR 0015: in a separated Profile a new or duplicated Workspace is linked
  // to it and shares its logins.
  context_.model->AddItemWithIcon(
      kCreateWorkspace,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_NEW_WORKSPACE),
      menus::MenuIcon(vector_icons::kAddWeight500CustomIcon, icon_color));
  context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
  context_.model->AddItem(
      kEditWorkspace,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_EDIT_WORKSPACE));
  context_.model->AddItem(kDuplicateWorkspace, l10n_util::GetStringUTF16(
                                                   IDS_AHOI_CONTEXT_DUPLICATE));
  context_.model->AddItem(
      kCopyAllLinks,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_COPY_ALL_LINKS));
  // #110 "Mehr ›": the rarer structure actions.
  context_.workspace_more_model = std::make_unique<ui::SimpleMenuModel>(this);
  ui::SimpleMenuModel& more = *context_.workspace_more_model;
  // ADR 0012 (handoff 080): merge into another Workspace of this Profile.
  const std::optional<base::Uuid> shown_workspace =
      controller_->view_model().workspace_id();
  context_move_menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  for (size_t index = 0; index < context_.workspace_ids.size() && index < 99;
       ++index) {
    const tab_tree::Workspace* target =
        FindWorkspace(context_.workspace_ids[index]);
    if (target && context_.workspace_ids[index] != shown_workspace) {
      context_move_menu_model_->AddItemWithIcon(
          kMergeWorkspaceCommandBase + static_cast<int>(index), target->name,
          menus::WorkspaceMenuIcon(target->accent_argb, target->icon,
                                   target->name, mark_fallback));
    }
  }
  if (shown_workspace && context_move_menu_model_->GetItemCount() > 0) {
    more.AddSubMenu(kMergeWorkspace,
                    StructureText(u"Zusammenführen mit", u"Merge into"),
                    context_move_menu_model_.get());
  }
  AppendWorkspaceLinkItems(isolated_profile, more);
  if (!isolated_profile) {
    more.AddItem(kConvertWorkspaceToIsolated,
                 StructureText(u"In getrennten Workspace umwandeln …",
                               u"Convert to separated Workspace …"));
  }
  more.AddSeparator(ui::NORMAL_SEPARATOR);
  more.AddItem(kCreateRootGroup,
               l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_NEW_ROOT_GROUP));
  more.AddItem(kCollapseAllFolders, StructureText(u"Alle Ordner einklappen",
                                                  u"Collapse all folders"));
  more.AddItem(kAddCurrentFavorite,
               StructureText(u"Aktuelle Seite zu Favoriten",
                             u"Add current page to favorites"));
  // WS-ISO-18: only while another Profile's Workspace plays; its row in the
  // list above already shows the speaker.
  if (!media_pause_names.empty()) {
    context_.media_pause_model = std::make_unique<ui::SimpleMenuModel>(this);
    for (size_t index = 0; index < media_pause_names.size(); ++index) {
      context_.media_pause_model->AddItemWithIcon(
          kPauseOtherProfileMediaCommandBase + static_cast<int>(index),
          PauseOtherProfileMediaLabel(media_pause_names[index], german),
          menus::MenuIcon(vector_icons::kPauseIcon, icon_color));
    }
    more.AddSeparator(ui::NORMAL_SEPARATOR);
    more.AddSubMenu(kPauseMediaMenu,
                    StructureText(u"Wiedergabe pausieren", u"Pause playback"),
                    context_.media_pause_model.get());
  }
  context_.model->AddSubMenu(kWorkspaceMoreMenu,
                             StructureText(u"Mehr", u"More"), &more);
  context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
  context_.workspace_archive_model =
      std::make_unique<ui::SimpleMenuModel>(this);
  BuildArchiveMenus(*context_.workspace_archive_model);
  context_.model->AddSubMenu(kWorkspaceArchiveMenu,
                             StructureText(u"Archiv", u"Archive"),
                             context_.workspace_archive_model.get());
  context_.workspace_view_model = std::make_unique<ui::SimpleMenuModel>(this);
  AppendSidebarViewItems(*context_.workspace_view_model,
                         IsSidebarHidden(browser_.get()), icon_color);
  context_.model->AddSubMenu(kWorkspaceViewMenu,
                             StructureText(u"Ansicht", u"View"),
                             context_.workspace_view_model.get());
  context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
  context_.model->AddItem(
      kDeleteWorkspace,
      l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_DELETE_WORKSPACE));
  static constexpr menus::MenuIconSpec kWorkspaceMenuIcons[] = {
      {kEditWorkspace, &vector_icons::kEditIcon},
      {kDuplicateWorkspace, &vector_icons::kContentCopyIcon},
      {kCopyAllLinks, &vector_icons::kLinkIcon},
      {kWorkspaceMoreMenu, &kMoreVertIcon},
      {kWorkspaceArchiveMenu, &vector_icons::kHistoryIcon},
      {kWorkspaceViewMenu, &vector_icons::kVisibilityIcon},
  };
  menus::SetMenuIcons(*context_.model, icon_color, kWorkspaceMenuIcons);
  // Destructive: red, at the end (board 20 Nov).
  static constexpr menus::MenuIconSpec kDestructiveIcons[] = {
      {kDeleteWorkspace, &kDeleteIcon},
  };
  menus::SetMenuIcons(*context_.model,
                      GetColorProvider()->GetColor(visual_style::kErrorText),
                      kDestructiveIcons);
  static constexpr menus::MenuIconSpec kMoreMenuIcons[] = {
      {kMergeWorkspace, &kMoveGroupIcon},
      {kLinkWorkspaceSubmenuCommand, &vector_icons::kLinkIcon},
      {kUnlinkWorkspaceCommand, &vector_icons::kLinkIcon},
      {kConvertWorkspaceToIsolated, &vector_icons::kLockIcon},
      {kCreateRootGroup, &vector_icons::kFolderFlippableIcon},
      {kCollapseAllFolders, &vector_icons::kFolderFlippableIcon},
      {kAddCurrentFavorite, &kStarIcon},
      {kPauseMediaMenu, &vector_icons::kPauseIcon},
  };
  menus::SetMenuIcons(more, icon_color, kMoreMenuIcons);
  static constexpr menus::MenuIconSpec kArchiveMenuIcons[] = {
      {kArchiveList, &vector_icons::kSearchIcon},
      {kArchivePolicy, &vector_icons::kHistoryIcon},
  };
  menus::SetMenuIcons(*context_.workspace_archive_model, icon_color,
                      kArchiveMenuIcons);
  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_.model.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  base::WeakPtr<BrowserSidebarHostView> alive =
      weak_ptr_factory_.GetWeakPtr();
  context_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, gfx::Rect(screen_point, gfx::Size()),
      views::MenuAnchorPosition::kTopLeft, source_type);
  if (!alive) {
    // A command closed the window inside the nested menu loop; the
    // members below belong to the destroyed view.
    return;
  }
  context_menu_runner_.reset();
  context_.model.reset();
  context_.workspace_more_model.reset();
  context_.workspace_archive_model.reset();
  context_.workspace_view_model.reset();
  context_.media_pause_model.reset();
  context_move_menu_model_.reset();
  context_.workspace_ids.clear();
  context_.isolated_workspaces.clear();
  context_.main_workspace_ids.clear();
  context_.offers_main_workspaces = false;
  context_.archive_policy_model.reset();
  context_.archive_workspace_id.reset();
  context_.scope = ContextMenuScope::kNone;
}

void BrowserSidebarHostView::ShowNodeContextMenu(
    std::optional<base::Uuid> node_id,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  // Search rows are a transient projection. Mutating their normal-tree
  // context menu would either fail in the controller or act on hidden
  // siblings, so keep this state navigation-only.
  if (!discovery_state_.query.empty() && !favorite_context_workspace_) {
    return;
  }
  if (node_id.has_value() && !favorite_context_workspace_ &&
      ShowMultiSelectionMenu(*node_id, screen_point, source_type)) {
    return;
  }
  const tab_tree::TreeNode* node =
      node_id.has_value() ? controller_->view_model().GetNode(*node_id)
                          : nullptr;
  if ((node_id.has_value() && !node) || !GetWidget() ||
      context_.scope != ContextMenuScope::kNone) {
    return;
  }
  context_.node_id = node_id;
  context_.scope = ContextMenuScope::kTree;
  ClearContextPageActionTarget();
  auto tree_menu = std::make_unique<menus::ActionMenuModel>(this);
  menus::ActionMenuModel& tree_menu_model = *tree_menu;
  tree_menu_model.SetDestructive(kDeleteNode);
  context_.model = std::move(tree_menu);
  const SkColor icon_color = GetColorProvider()->GetColor(ui::kColorMenuIcon);
  if (!node) {
    context_.model->AddItemWithIcon(
        kCreateRootGroup,
        l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_NEW_ROOT_GROUP),
        menus::MenuIcon(vector_icons::kFolderFlippableIcon, icon_color));
  } else if (node->type == tab_tree::TreeNodeType::kSavedPage) {
    // #110: the same menu as an open tab's (sidebar_menu_builders.h).
    tabs::TabInterface* tab = session_bridge_->FindTabByTreeNodeId(node->id);
    TabMenuSpec spec;
    spec.saved = true;
    spec.temporary = node->is_temporary;
    spec.favorites_available = true;
    spec.favorite = IsSidebarFavorite(node->id);
    spec.open = tab != nullptr;
    spec.sleeping = tab && ahoi::memory::IsTabSleeping(tab);
    spec.split = tab && tab->GetSplit().has_value();
    spec.archive_split = spec.split;
    spec.page_actions = CaptureContextPageActionTarget(tab);
    spec.reading_mode_available = CanOpenActivePageInReadingMode(browser_);
    if (spec.split) {
      context_.split_arrange_model = SidebarSplitPresetMenuModel::CreateFor(
          session_bridge_->FindTabStripModelForTab(tab), tab);
      spec.split_arrange = context_.split_arrange_model.get();
    }
    const bool has_move_menu = BuildMoveToMenu(node);
    if (AppendCrossLevelMoveItems(GetMoveGroupNodeIds(node->id),
                                  has_move_menu)) {
      spec.move_to = context_move_menu_model_.get();
    }
    spec.destructive_color =
        GetColorProvider()->GetColor(visual_style::kErrorText);
    BuildTabMenu(spec, tree_menu_model, context_.tab_submenus, this,
                 icon_color);
  } else {
    context_.model->AddItem(
        kToggleGroupExpanded,
        l10n_util::GetStringUTF16(controller_->view_model().IsExpanded(node->id)
                                      ? IDS_AHOI_CONTEXT_COLLAPSE_GROUP
                                      : IDS_AHOI_CONTEXT_EXPAND_GROUP));
    context_.model->AddItem(
        kCreateSubgroup,
        l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_NEW_SUBGROUP));
    context_.model->AddItem(
        kCopyAllLinks,
        l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_COPY_ALL_LINKS));
    context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
    context_.model->AddItem(
        kCustomizeGroup,
        l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_CUSTOMIZE_GROUP));
    context_.model->AddItem(
        kDuplicateNode, l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_DUPLICATE));
    const bool has_move_menu = BuildMoveToMenu(node);
    if (AppendCrossLevelMoveItems(GetMoveGroupNodeIds(node->id),
                                  has_move_menu)) {
      context_.model->AddSubMenu(
          kMoveTo, l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_MOVE_TO),
          context_move_menu_model_.get());
    }
    context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
    context_.model->AddItem(
        kRenameNode, l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_RENAME));
    context_.model->AddSeparator(ui::NORMAL_SEPARATOR);
    context_.model->AddItem(
        kDeleteNode, l10n_util::GetStringUTF16(IDS_AHOI_CONTEXT_MOVE_TO_TRASH));
    static constexpr menus::MenuIconSpec kGroupIcons[] = {
        {kToggleGroupExpanded, &kUnfoldMoreIcon},
        {kCreateSubgroup, &vector_icons::kFolderFlippableIcon},
        {kCopyAllLinks, &vector_icons::kLinkIcon},
        {kCustomizeGroup, &kGroupCustomIcon},
        {kDuplicateNode, &vector_icons::kContentCopyIcon},
        {kMoveTo, &kMoveGroupIcon},
        {kRenameNode, &vector_icons::kEditIcon},
    };
    menus::SetMenuIcons(*context_.model, icon_color, kGroupIcons);
    static constexpr menus::MenuIconSpec kDestructiveIcons[] = {
        {kDeleteNode, &kDeleteIcon},
    };
    menus::SetMenuIcons(*context_.model,
                        GetColorProvider()->GetColor(visual_style::kErrorText),
                        kDestructiveIcons);
  }

  context_menu_runner_ = std::make_unique<views::MenuRunner>(
      context_.model.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  base::WeakPtr<BrowserSidebarHostView> alive =
      weak_ptr_factory_.GetWeakPtr();
  context_menu_runner_->RunMenuAt(
      GetWidget(), nullptr, gfx::Rect(screen_point, gfx::Size()),
      views::MenuAnchorPosition::kTopLeft, source_type);
  if (!alive) {
    // A command closed the window inside the nested menu loop; the
    // members below belong to the destroyed view.
    return;
  }
  context_menu_runner_.reset();
  context_.model.reset();
  context_.tab_submenus = {};
  context_.split_arrange_model.reset();
  context_move_menu_model_.reset();
  context_move_submenu_models_.clear();
  context_.move_destinations.clear();
  context_.node_id.reset();
  ClearContextPageActionTarget();
  context_.scope = ContextMenuScope::kNone;
}

}  // namespace ahoi::sidebar
