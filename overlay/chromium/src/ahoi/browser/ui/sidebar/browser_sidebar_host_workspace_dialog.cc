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
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/themes/space_theme.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/linked_profile_runtime.h"
#include "ahoi/browser/session/workspace_directory_order.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/dialog_style.h"
#include "ahoi/browser/ui/modal_overlay_controller.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_workspace_dialog_profile.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_workspace_link.h"
#include "ahoi/browser/ui/sidebar/move_destination_menu_model.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_drag_image.h"
#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_tab_thumbnail_cache.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_view_delegate.h"
#include "ahoi/browser/ui/sidebar/workspace_theme_editor_view.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/rtl.h"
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
#include "ui/base/ime/input_method.h"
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
#include "ui/gfx/text_utils.h"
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
#include "ui/views/controls/button/radio_button.h"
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

const tab_tree::Workspace* BrowserSidebarHostView::FindWorkspace(
    const base::Uuid& workspace_id) const {
  auto workspace = std::ranges::find(workspace_service_->ordered_workspaces(),
                                     workspace_id, &tab_tree::Workspace::id);
  return workspace == workspace_service_->ordered_workspaces().end()
             ? nullptr
             : &*workspace;
}

void BrowserSidebarHostView::ShowWorkspaceDialog(
    PendingWorkspaceAction action,
    std::optional<base::Uuid> workspace_id) {
  CHECK(action != PendingWorkspaceAction::kNone);
  VLOG(1) << "Ahoi Workspace dialog requested: " << static_cast<int>(action);
  CHECK_EQ(action != PendingWorkspaceAction::kCreate, workspace_id.has_value());
  if (workspace_dialog_.widget || group_dialog_.widget) {
    LOG(WARNING) << "Ahoi Workspace dialog not shown: another dialog is open";
    return;
  }

  const tab_tree::Workspace* existing =
      workspace_id.has_value() ? FindWorkspace(*workspace_id) : nullptr;
  if (action != PendingWorkspaceAction::kCreate && !existing) {
    LOG(WARNING) << "Ahoi Workspace dialog not shown: Workspace not listed";
    return;
  }
  workspace_dialog_.action = action;
  workspace_dialog_.workspace_id = workspace_id;

  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      visual_style::kDialogLabelSpacing));
  if (action == PendingWorkspaceAction::kDelete) {
    auto* warning = contents->AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_DELETE_WORKSPACE_BODY)));
    warning->SetSubpixelRenderingEnabled(false);
    warning->SetMultiLine(true);
    warning->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    if (const std::optional<session::IsolatedProfileEntry> profile =
            session::FindIsolatedWorkspaceProfile(browser_->GetProfile())) {
      // ADR 0015 (V6.2): only the last linked Workspace takes the Profile.
      auto* isolated = contents->AddChildView(std::make_unique<views::Label>(
          session::LinkedWorkspaceDeletionText(
              session::PlanLinkedWorkspaceDeletion(profile, *workspace_id),
              session::IsolatedProfileName(*profile),
              base::i18n::GetConfiguredLocale().starts_with("de"))));
      isolated->SetSubpixelRenderingEnabled(false);
      isolated->SetMultiLine(true);
      isolated->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    } else if (workspace_id.has_value() && session_bridge_ &&
               session_bridge_->HasOwnWebsiteSessions(*workspace_id)) {
      // Handoff 003: say what happens to the Workspace's own accounts.
      auto* sessions = contents->AddChildView(std::make_unique<views::Label>(
          StructureText(u"Dieser Workspace hat eigene Website-Sitzungen: Seine "
                        u"offenen Tabs werden geschlossen, seine Anmeldungen "
                        u"und Websitedaten werden gelöscht.",
                        u"This Workspace has its own website sessions: its "
                        u"open tabs close, and its logins and site data are "
                        u"deleted.")));
      sessions->SetSubpixelRenderingEnabled(false);
      sessions->SetMultiLine(true);
      sessions->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    }
  } else if (action == PendingWorkspaceAction::kMerge) {
    AddWorkspaceMergeChoice(contents.get());
  } else if (action == PendingWorkspaceAction::kConvertToIsolated) {
    // ADR 0011 step 2 (handoff 052): say what moves and what stays.
    auto* body = contents->AddChildView(std::make_unique<views::Label>(
        StructureText(
            u"Der Workspace wird zu einem eigenen, vollständig getrennten "
            u"Profil mit eigenem Fenster. Ordner, Reihenfolge, Splits, "
            u"Ausgangsadressen und Archiv ziehen mit um. Anmeldungen, "
            u"Passwörter, Verlauf und Websitedaten ziehen nicht mit; du "
            u"meldest dich dort neu an. Offene Tabs werden hier geschlossen "
            u"und temporäre Tabs dort neu geöffnet. Abbrechen ändert nichts.",
            u"The Workspace becomes its own fully separated profile with its "
            u"own window. Folders, order, splits, home addresses and the "
            u"archive move along. Logins, passwords, history and site data "
            u"do not; you sign in there again. Open tabs close here, and "
            u"temporary tabs reopen there. Cancel changes nothing.")));
    body->SetSubpixelRenderingEnabled(false);
    body->SetMultiLine(true);
    body->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  } else if (action == PendingWorkspaceAction::kLinkToProfile ||
             action == PendingWorkspaceAction::kUnlinkFromProfile) {
    AddWorkspaceLinkBody(
        contents.get(), browser_->GetProfile(), *workspace_id,
        action == PendingWorkspaceAction::kLinkToProfile
            ? workspace_dialog_.link_target_dir
            : std::string());
  } else {
    auto* name_label = contents->AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_NAME)));
    name_label->SetSubpixelRenderingEnabled(false);
    name_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name_label->SetEnabledColor(visual_style::kMutedText);
    workspace_dialog_.name_field =
        contents->AddChildView(std::make_unique<views::Textfield>());
    workspace_dialog_.name_field->SetText(
        existing ? existing->name
                 : l10n_util::GetStringUTF16(
                       IDS_AHOI_DIALOG_NEW_WORKSPACE_DEFAULT_NAME));
    workspace_dialog_.name_field->SetPlaceholderText(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_NAME));
    workspace_dialog_.name_field->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_NAME));
    dialog_style::StyleDialogField(*workspace_dialog_.name_field);
    workspace_dialog_.name_error =
        contents->AddChildView(dialog_style::CreateFieldErrorLabel());

    auto* icon_label = contents->AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_ICON)));
    icon_label->SetSubpixelRenderingEnabled(false);
    icon_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    icon_label->SetEnabledColor(visual_style::kMutedText);
    workspace_dialog_.icon_field =
        contents->AddChildView(std::make_unique<views::Textfield>());
    workspace_dialog_.icon_field->SetText(existing ? existing->icon : u"N");
    workspace_dialog_.icon_field->SetPlaceholderText(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_ICON));
    workspace_dialog_.icon_field->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_WORKSPACE_ICON));
    dialog_style::StyleDialogField(*workspace_dialog_.icon_field);

    // V8 (#39): colour 1 is the accent, from two colours on a gradient.
    workspace_dialog_.theme_editor =
        contents->AddChildView(std::make_unique<WorkspaceThemeEditorView>(
            existing ? existing->theme : std::nullopt,
            existing ? existing->accent_argb : std::nullopt));
    if (action == PendingWorkspaceAction::kCreate) {
      AddWorkspaceLevelChoice(contents.get());
    }
  }

  views::View* const modal_anchor = modal_overlay_controller_->center_anchor();
  if (!modal_anchor || !modal_anchor->GetWidget()) {
    LOG(WARNING) << "Ahoi Workspace dialog not shown: no modal anchor";
    OnWorkspaceDialogClosed();
    return;
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      modal_anchor, views::BubbleBorder::FLOAT,
      views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
  const int title_id = action == PendingWorkspaceAction::kCreate ||
                               action == PendingWorkspaceAction::kDuplicate
                           ? IDS_AHOI_DIALOG_NEW_WORKSPACE
                       : action == PendingWorkspaceAction::kEdit
                           ? IDS_AHOI_DIALOG_EDIT_WORKSPACE
                           : IDS_AHOI_DIALOG_DELETE_WORKSPACE;
  delegate->SetTitle(
      action == PendingWorkspaceAction::kMerge
          ? StructureText(u"Workspaces zusammenführen", u"Merge Workspaces")
      : action == PendingWorkspaceAction::kConvertToIsolated
          ? StructureText(u"In vollständig getrennten Workspace umwandeln",
                          u"Convert to fully separated Workspace")
      : action == PendingWorkspaceAction::kLinkToProfile
          ? StructureText(u"Mit Profil verknüpfen", u"Link to profile")
      : action == PendingWorkspaceAction::kUnlinkFromProfile
          ? StructureText(u"Verknüpfung lösen", u"Unlink from profile")
          : l10n_util::GetStringUTF16(title_id));
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kOk) |
                       static_cast<int>(ui::mojom::DialogButton::kCancel));
  // IDS_DELETE is a menu string with a Windows mnemonic ("&Löschen").
  delegate->SetButtonLabel(
      ui::mojom::DialogButton::kOk,
      action == PendingWorkspaceAction::kMerge
          ? StructureText(u"Zusammenführen", u"Merge")
      : action == PendingWorkspaceAction::kConvertToIsolated
          ? StructureText(u"Umwandeln", u"Convert")
      : action == PendingWorkspaceAction::kLinkToProfile
          ? StructureText(u"Verknüpfen", u"Link")
      : action == PendingWorkspaceAction::kUnlinkFromProfile
          ? StructureText(u"Lösen", u"Unlink")
          : gfx::RemoveAccelerator(l10n_util::GetStringUTF16(
          action == PendingWorkspaceAction::kCreate ||
                  action == PendingWorkspaceAction::kDuplicate
              ? IDS_AHOI_DIALOG_CREATE
          : action == PendingWorkspaceAction::kEdit ? IDS_AHOI_DIALOG_SAVE
                                                    : IDS_DELETE)));
  delegate->SetButtonLabel(ui::mojom::DialogButton::kCancel,
                           l10n_util::GetStringUTF16(IDS_AHOI_DIALOG_CANCEL));
  delegate->SetAcceptCallbackWithClose(base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        if (!host) {
          return true;
        }
        if (!host->AcceptWorkspaceDialog()) {
          return false;
        }
        return !host || !host->RequestWorkspaceDialogClose();
      },
      weak_ptr_factory_.GetWeakPtr()));
  delegate->SetCancelCallbackWithClose(base::BindRepeating(
      [](base::WeakPtr<BrowserSidebarHostView> host) {
        return !host || !host->RequestWorkspaceDialogClose();
      },
      weak_ptr_factory_.GetWeakPtr()));
  delegate->SetBackgroundColor(visual_style::kChromeSurface);
  delegate->set_close_on_deactivate(false);
  dialog_style::ApplyDialogFrame(*delegate,
                                 visual_style::kWorkspaceDialogWidth);
  if (workspace_dialog_.name_field) {
    delegate->SetInitiallyFocusedView(workspace_dialog_.name_field);
  }
  delegate->SetContentsView(std::move(contents));

  std::unique_ptr<views::Widget> widget =
      views::BubbleDialogDelegate::CreateBubble(
          delegate.get(),
          base::IgnoreArgs<views::Widget::ClosedReason>(
              base::BindOnce(&BrowserSidebarHostView::OnWorkspaceDialogClosed,
                             weak_ptr_factory_.GetWeakPtr())));
  if (!widget) {
    LOG(WARNING) << "Ahoi Workspace dialog not shown: bubble not created";
    OnWorkspaceDialogClosed();
    return;
  }
  workspace_dialog_.delegate = std::move(delegate);
  workspace_dialog_.widget = std::move(widget);
  dialog_style::ApplyDialogChrome(*workspace_dialog_.delegate);
  if (!modal_overlay_controller_->ShowPanel(
          workspace_dialog_.widget.get(),
          base::BindRepeating(&BrowserSidebarHostView::CloseWorkspaceDialogNow,
                              weak_ptr_factory_.GetWeakPtr()))) {
    LOG(WARNING) << "Ahoi Workspace dialog not shown: overlay refused panel";
    workspace_dialog_.name_field = nullptr;
    workspace_dialog_.name_error = nullptr;
    workspace_dialog_.icon_field = nullptr;
    workspace_dialog_.own_sessions_radio = nullptr;
    workspace_dialog_.isolated_radio = nullptr;
    workspace_dialog_.profile_choice = nullptr;
    workspace_dialog_.link_target_dir.clear();
    workspace_dialog_.merge_target_id.reset();
    workspace_dialog_.merge_into_folder = nullptr;
    workspace_dialog_.theme_editor = nullptr;
    workspace_dialog_.widget.reset();
    workspace_dialog_.delegate.reset();
    workspace_dialog_.action = PendingWorkspaceAction::kNone;
    workspace_dialog_.workspace_id.reset();
    return;
  }
  if (workspace_dialog_.name_field) {
    workspace_dialog_.name_field->RequestFocus();
    workspace_dialog_.name_field->SelectAll(false);
  }
}

void BrowserSidebarHostView::AddWorkspaceLevelChoice(views::View* contents) {
  // ADR 0011: the level is chosen once, when the Workspace is created.
  constexpr int kLevelGroup = 0x41686f69;  // Radio group of this dialog.
  auto* level_label = contents->AddChildView(std::make_unique<views::Label>(
      StructureText(u"Trennung", u"Separation")));
  level_label->SetSubpixelRenderingEnabled(false);
  level_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  level_label->SetEnabledColor(visual_style::kMutedText);
  auto* shared = contents->AddChildView(std::make_unique<views::RadioButton>(
      StructureText(u"Gemeinsam", u"Shared"), kLevelGroup));
  // Inside a separated Profile a new Workspace is linked to it and shares its
  // logins (ADR 0015, V6-AK1): no other level; another separated Profile is
  // chosen from a main window.
  const bool in_separated_profile =
      session::IsIsolatedWorkspaceProfile(browser_->GetProfile());
  shared->SetChecked(true);
  if (!in_separated_profile) {
    workspace_dialog_.own_sessions_radio =
        contents->AddChildView(std::make_unique<views::RadioButton>(
            StructureText(u"Eigene Website-Sitzungen",
                          u"Own website sessions"),
            kLevelGroup));
    // The development gate isolates every new Workspace; preselect that.
    const bool own_default =
        base::FeatureList::IsEnabled(session::kAhoiWorkspaceWebsiteSessions);
    shared->SetChecked(!own_default);
    workspace_dialog_.own_sessions_radio->SetChecked(own_default);
    workspace_dialog_.isolated_radio =
        contents->AddChildView(std::make_unique<views::RadioButton>(
            StructureText(u"Vollständig getrennt", u"Fully separated"),
            kLevelGroup));
  }
  auto* explanation = contents->AddChildView(std::make_unique<views::Label>(
      StructureText(
          u"Gemeinsam teilt Anmeldungen, Cookies und Websitedaten mit den "
          u"anderen gemeinsamen Workspaces dieses Profils. Eigene "
          u"Website-Sitzungen trennen diese Daten für den Workspace. Verlauf, "
          u"Passwörter, Berechtigungen und Erweiterungen bleiben innerhalb "
          u"dieses Profils gemeinsam. Zwischen diesen beiden Stufen kannst "
          u"du später nicht wechseln.",
          u"Shared uses the same logins, cookies and site data as other "
          u"shared Workspaces in this profile. Own website sessions separate "
          u"these data for the Workspace. History, passwords, permissions "
          u"and extensions remain shared within this profile. You cannot "
          u"switch between these two levels later.")));
  if (workspace_dialog_.isolated_radio) {
    auto* isolated_explanation =
        contents->AddChildView(std::make_unique<views::Label>(StructureText(
            u"Vollständig getrennt öffnet den Workspace in einem eigenen "
            u"Fenster mit eigenem Verlauf, eigenen Passwörtern, Erweiterungen, "
            u"Berechtigungen und Einstellungen. Das ist eine Datentrennung im "
            u"Browser, kein Schutz vor anderer Software auf diesem Mac.",
            u"Fully separated opens the Workspace in its own window with its "
            u"own history, passwords, extensions, permissions and settings. "
            u"This separates data inside the browser; it does not protect "
            u"against other software on this Mac.")));
    isolated_explanation->SetSubpixelRenderingEnabled(false);
    isolated_explanation->SetMultiLine(true);
    isolated_explanation->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    isolated_explanation->SetEnabledColor(visual_style::kMutedText);
    workspace_dialog_.profile_choice = AddWorkspaceProfileChoice(
        contents, &workspace_dialog_.profile_choice_dirs);
  }
  explanation->SetSubpixelRenderingEnabled(false);
  explanation->SetMultiLine(true);
  explanation->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  explanation->SetEnabledColor(visual_style::kMutedText);
}

// ADR 0011 step 2: a new separated Workspace is appended after every
// Workspace of the main Profile and every separated one. From a separated
// window the main Profile's Workspaces are read from its loaded service.
std::string BrowserSidebarHostView::NextProcessWideWorkspaceSortKey() const {
  std::vector<session::DirectoryWorkspace> main_workspaces;
  Profile* main_profile = session::GetLoadedMainProfile();
  if (WorkspaceService* service =
          main_profile ? WorkspaceServiceFactory::GetForProfile(main_profile)
                       : nullptr) {
    for (const tab_tree::Workspace& workspace :
         service->ordered_workspaces()) {
      main_workspaces.push_back(
          {.workspace_id = workspace.id, .sort_key = workspace.sort_key});
    }
  }
  return session::NextDirectorySortKey(session::OrderDirectoryWorkspaces(
      main_workspaces, session::GetOpenableIsolatedWorkspaces()));
}

bool BrowserSidebarHostView::AcceptWorkspaceDialog() {
  if (workspace_dialog_.action == PendingWorkspaceAction::kMerge) {
    return AcceptWorkspaceMerge();
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kConvertToIsolated) {
    if (workspace_dialog_.workspace_id.has_value()) {
      // The Workspace's pages are asked as one before-unload group first; a
      // veto changes nothing (kCancelled).
      session_bridge_->ConvertWorkspaceToIsolated(
          *workspace_dialog_.workspace_id,
          base::BindOnce(
              [](base::WeakPtr<BrowserSidebarHostView> view,
                 SessionBridge::WorkspaceConversionResult result) {
                if (view &&
                    (result ==
                         SessionBridge::WorkspaceConversionResult::kFailed ||
                     result == SessionBridge::WorkspaceConversionResult::
                                   kUnavailable)) {
                  view->OnMutationFailed(
                      tab_tree::TabTreeStore::Result::kDatabaseError);
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
    }
    return true;
  }
  if ((workspace_dialog_.action == PendingWorkspaceAction::kLinkToProfile ||
       workspace_dialog_.action ==
           PendingWorkspaceAction::kUnlinkFromProfile) &&
      workspace_dialog_.workspace_id.has_value()) {
    // ADR 0015 (#30): the pages are asked first; a veto changes nothing.
    session_bridge_->LinkWorkspaceToProfile(
        *workspace_dialog_.workspace_id,
        workspace_dialog_.action == PendingWorkspaceAction::kLinkToProfile
            ? workspace_dialog_.link_target_dir
            : std::string(),
        browser_,
        base::BindOnce(
            [](base::WeakPtr<BrowserSidebarHostView> view,
               SessionBridge::WorkspaceConversionResult result) {
              if (view &&
                  (result == SessionBridge::WorkspaceConversionResult::kFailed ||
                   result == SessionBridge::WorkspaceConversionResult::
                                 kUnavailable)) {
                view->OnMutationFailed(
                    tab_tree::TabTreeStore::Result::kDatabaseError);
              }
            },
            weak_ptr_factory_.GetWeakPtr()));
    return true;
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kDelete &&
      workspace_dialog_.workspace_id.has_value() &&
      session::PlanLinkedWorkspaceDeletion(
          session::FindIsolatedWorkspaceProfile(browser_->GetProfile()),
          *workspace_dialog_.workspace_id) ==
          session::LinkedWorkspaceDeletion::kDeleteProfile) {
    // The Profile's last Workspace: Chromium deletes both after the pages
    // agreed. A veto keeps everything. Any other linked Workspace leaves
    // with its structure below; the registry follows the tree.
    session::DeleteIsolatedWorkspaceProfile(browser_->GetProfile(),
                                            base::DoNothing());
    return true;
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kDelete) {
    if (workspace_dialog_.workspace_id.has_value()) {
      // Pages in the Workspace's own website-session partition are asked as
      // one before-unload group; a veto keeps everything (kCancelled).
      session_bridge_->DeleteWorkspaceClosingIsolatedPages(
          *workspace_dialog_.workspace_id,
          base::BindOnce(
              [](base::WeakPtr<BrowserSidebarHostView> view,
                 tab_tree::TabTreeStore::Result result) {
                if (view && result != tab_tree::TabTreeStore::Result::kOk &&
                    result != tab_tree::TabTreeStore::Result::kCancelled) {
                  view->OnMutationFailed(result);
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
    }
    return true;
  }
  if (!workspace_dialog_.name_field || !workspace_dialog_.icon_field) {
    return false;
  }
  std::u16string name(workspace_dialog_.name_field->GetText());
  std::u16string icon(workspace_dialog_.icon_field->GetText());
  base::TrimWhitespace(name, base::TRIM_ALL, &name);
  base::TrimWhitespace(icon, base::TRIM_ALL, &icon);
  if (name.empty()) {
    if (workspace_dialog_.name_error) {
      dialog_style::ShowFieldError(
          *workspace_dialog_.name_field, *workspace_dialog_.name_error,
          StructureText(u"Gib dem Workspace einen Namen.",
                        u"Give the Workspace a name."));
    }
    return false;
  }
  if (icon.empty()) {
    icon = name.substr(0, std::min<size_t>(1, name.size()));
  }
  // V8 (#39): the accent is colour 1 of the edited theme.
  std::optional<themes::SpaceTheme> theme;
  std::optional<uint32_t> accent_argb;
  if (workspace_dialog_.theme_editor) {
    theme = workspace_dialog_.theme_editor->draft().ToTheme();
    accent_argb = workspace_dialog_.theme_editor->draft().AccentArgb();
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kCreate &&
      workspace_dialog_.isolated_radio && workspace_dialog_.isolated_radio->GetChecked()) {
    const std::string profile_dir = SelectedWorkspaceProfile(
        workspace_dialog_.profile_choice, workspace_dialog_.profile_choice_dirs);
    if (!profile_dir.empty()) {
      // ADR 0015 (V6-AK1): joins the chosen Profile and shares its logins.
      session::CreateWorkspaceInIsolatedProfile(
          profile_dir, std::move(name), std::move(icon), accent_argb,
          std::move(theme), NextProcessWideWorkspaceSortKey(),
          browser_,
          base::BindOnce(
              [](base::WeakPtr<BrowserSidebarHostView> view, bool created) {
                if (view && !created) {
                  view->OnMutationFailed(
                      tab_tree::TabTreeStore::Result::kDatabaseError);
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
      return true;
    }
    // ADR 0011 level `isolated`: a new Profile with its own window; this
    // window's Workspaces stay unchanged.
    session::CreateIsolatedWorkspace(
        std::move(name), std::move(icon), accent_argb,
        NextProcessWideWorkspaceSortKey(),
        base::BindOnce(
            [](base::WeakPtr<BrowserSidebarHostView> view, bool created) {
              if (view && !created) {
                view->OnMutationFailed(
                    tab_tree::TabTreeStore::Result::kDatabaseError);
              }
            },
            weak_ptr_factory_.GetWeakPtr()));
    return true;
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kCreate) {
    const std::optional<base::Uuid> workspace_id =
        session_bridge_->CreateWorkspace(
            std::move(name), std::move(icon), accent_argb,
            workspace_dialog_.own_sessions_radio &&
                workspace_dialog_.own_sessions_radio->GetChecked(),
            std::move(theme));
    if (!workspace_id.has_value()) {
      OnMutationFailed(tab_tree::TabTreeStore::Result::kDatabaseError);
      return false;
    }
    // ADR 0015: a Workspace created in a separated Profile is linked to it
    // and placed after the last one of the shared switcher.
    session::SetLinkedWorkspaceSortKey(browser_->GetProfile(), *workspace_id,
                                       NextProcessWideWorkspaceSortKey());
    std::ignore = session_bridge_->SetActiveWorkspaceForWindow(
        browser_, *workspace_id, WorkspaceActivationSource::kSidebar);
    return true;
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kDuplicate &&
      workspace_dialog_.workspace_id.has_value()) {
    const std::optional<base::Uuid> workspace_id =
        session_bridge_->DuplicateWorkspace(*workspace_dialog_.workspace_id,
                                            std::move(name), std::move(icon),
                                            accent_argb, std::move(theme));
    if (!workspace_id.has_value()) {
      OnMutationFailed(tab_tree::TabTreeStore::Result::kDatabaseError);
      return false;
    }
    session::SetLinkedWorkspaceSortKey(browser_->GetProfile(), *workspace_id,
                                       NextProcessWideWorkspaceSortKey());
    std::ignore = session_bridge_->SetActiveWorkspaceForWindow(
        browser_, *workspace_id, WorkspaceActivationSource::kSidebar);
    return true;
  }
  if (workspace_dialog_.action == PendingWorkspaceAction::kEdit &&
      workspace_dialog_.workspace_id.has_value()) {
    const tab_tree::TabTreeStore::Result result =
        session_bridge_->UpdateWorkspacePresentation(
            *workspace_dialog_.workspace_id, std::move(name), std::move(icon),
            accent_argb, std::move(theme));
    if (result != tab_tree::TabTreeStore::Result::kOk) {
      OnMutationFailed(result);
      return false;
    }
    return true;
  }
  return false;
}

bool BrowserSidebarHostView::RequestWorkspaceDialogClose() {
  return workspace_dialog_.widget && modal_overlay_controller_->RequestClose(
                                         workspace_dialog_.widget.get());
}

void BrowserSidebarHostView::CloseWorkspaceDialogNow() {
  if (workspace_dialog_.widget) {
    workspace_dialog_.widget->Close();
  }
}

// static
void BrowserSidebarHostView::PrepareDialogWidgetForDestruction(
    views::Widget* widget,
    bool remove_views) {
  if (!widget) {
    return;
  }
  if (views::FocusManager* focus_manager = widget->GetFocusManager()) {
    focus_manager->ClearFocus();
    // ClearFocus() keeps the stored view, and the first-responder answer from
    // Cocoa restores it asynchronously (build 37 crash); drop it so nothing
    // comes back before the Widget is destroyed.
    focus_manager->SetStoredFocusView(nullptr);
  }
  // Fallback: without a text input client the focus check in
  // NativeWidgetMac::OnDidChangeFocus holds regardless.
  if (ui::InputMethod* input_method = widget->GetInputMethod()) {
    input_method->SetFocusedTextInputClient(nullptr);
  }
  // Build 39 still crashed with both of the above: when the closing window
  // becomes key again (the app was not frontmost), views re-focuses the
  // dialog's initially focused name field inside ~Widget. Removing the
  // dialog's views first destroys every text field, which detaches it from
  // the input method, so nothing can become a text input client again.
  // Only the dialog's own body: GetContentsView() is the NonClientView, and
  // emptying it destroyed the ClientView and frame under the live Widget
  // (build 40: SEGV in ~Widget at widget_delegate_->WindowClosing()).
  views::View* const contents =
      remove_views ? widget->GetClientContentsView() : nullptr;
  if (contents) {
    contents->RemoveAllChildViews();
  }
}

void BrowserSidebarHostView::OnWorkspaceDialogClosed() {
  if (workspace_dialog_.widget) {
    modal_overlay_controller_->NotifyPanelClosed(
        workspace_dialog_.widget.get());
  }
  workspace_dialog_.action = PendingWorkspaceAction::kNone;
  workspace_dialog_.workspace_id.reset();
  workspace_dialog_.theme_editor = nullptr;
  workspace_dialog_.name_field = nullptr;
  workspace_dialog_.name_error = nullptr;
  workspace_dialog_.icon_field = nullptr;
  workspace_dialog_.own_sessions_radio = nullptr;
  workspace_dialog_.isolated_radio = nullptr;
  workspace_dialog_.profile_choice = nullptr;
  workspace_dialog_.link_target_dir.clear();
  workspace_dialog_.merge_target_id.reset();
  workspace_dialog_.merge_into_folder = nullptr;
  // The name field may still be the input method's text input client; a
  // widget destroyed with it attached trips NativeWidgetMac's focus check
  // (crash after "Erstellen", HTTP-auth journey on build 35). Blurring it
  // first detaches the client.
  PrepareDialogWidgetForDestruction(workspace_dialog_.widget.get());
  std::unique_ptr<views::Widget> closed_widget =
      std::move(workspace_dialog_.widget);
  std::unique_ptr<views::BubbleDialogDelegate> closed_delegate =
      std::move(workspace_dialog_.delegate);
  if (closed_widget || closed_delegate) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<views::Widget> widget,
               std::unique_ptr<views::BubbleDialogDelegate> delegate) {
              PrepareDialogWidgetForDestruction(widget.get(),
                                                /*remove_views=*/true);
              widget.reset();
              delegate.reset();
            },
            std::move(closed_widget), std::move(closed_delegate)));
  }
}

}  // namespace ahoi::sidebar
