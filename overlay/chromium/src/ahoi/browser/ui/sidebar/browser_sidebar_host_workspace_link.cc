// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// ADR 0015 V6.3 (#30): "Mit Profil verknüpfen …" and "Verknüpfung lösen" in
// the Workspace menu. Same-Profile moves (V6-AK3) stay the tree's own "Move
// to"; linked Workspaces of one Profile share that tree.

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_workspace_link.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"
#include "ahoi/browser/ui/sidebar/sidebar_tree_controller.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"
#include "ui/gfx/text_constants.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

namespace {

constexpr size_t kMaximumLinkTargets = 89;

bool IsGerman() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
}

PrefService* LocalState() {
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

// Adds `text`, followed for a Profile that stays without a listed Workspace by
// the way to open and delete it.
void AddProfileBody(views::View* contents,
                    const Profile* profile,
                    session::LinkedWorkspaceDeletion plan,
                    std::u16string text) {
  if (plan == session::LinkedWorkspaceDeletion::kKeepProfile) {
    std::u16string menu_name = session::ProfilesMenuName(profile);
    if (menu_name.empty()) {
      if (const std::optional<session::IsolatedProfileEntry> own =
              session::FindIsolatedWorkspaceProfile(profile)) {
        menu_name = session::IsolatedProfileName(*own);
      }
    }
    text += u" " + session::KeptProfileHint(menu_name, IsGerman());
  }
  auto* body = contents->AddChildView(std::make_unique<views::Label>(text));
  body->SetSubpixelRenderingEnabled(false);
  body->SetMultiLine(true);
  body->SetHorizontalAlignment(gfx::ALIGN_LEFT);
}

}  // namespace

session::LinkedWorkspaceDeletion PlanWorkspaceDeletion(
    Profile* profile,
    const base::Uuid& workspace_id) {
  const WorkspaceService* service =
      WorkspaceServiceFactory::GetForProfile(profile);
  // An unknown tree may hold another Workspace, so the Profile stays.
  return service ? session::PlanLinkedWorkspaceDeletion(
                       session::FindIsolatedWorkspaceProfile(profile),
                       service->ordered_workspaces(), workspace_id)
                 : session::LinkedWorkspaceDeletion::kStructureOnly;
}

bool DeleteConfirmedWorkspaceProfile(
    Profile* profile,
    const base::Uuid& workspace_id,
    session::LinkedWorkspaceDeletion confirmed) {
  if (!profile ||
      session::LimitToConfirmedDeletion(
          confirmed, PlanWorkspaceDeletion(profile, workspace_id)) !=
          session::LinkedWorkspaceDeletion::kDeleteProfile) {
    return false;
  }
  const base::FilePath path = profile->GetPath();
  session::DeleteIsolatedWorkspaceProfile(
      profile, base::DoNothing(),
      base::BindOnce(
          [](base::FilePath path, base::Uuid workspace_id,
             session::LinkedWorkspaceDeletion confirmed) {
            ProfileManager* manager =
                g_browser_process ? g_browser_process->profile_manager()
                                  : nullptr;
            Profile* live = manager ? manager->GetProfileByPath(path) : nullptr;
            return live &&
                   session::LimitToConfirmedDeletion(
                       confirmed, PlanWorkspaceDeletion(live, workspace_id)) ==
                       session::LinkedWorkspaceDeletion::kDeleteProfile;
          },
          path, workspace_id, confirmed));
  return true;
}

session::LinkedWorkspaceDeletion AddWorkspaceDeletionBody(
    views::View* contents,
    Profile* profile,
    const base::Uuid& workspace_id) {
  const std::optional<session::IsolatedProfileEntry> own =
      session::FindIsolatedWorkspaceProfile(profile);
  const session::LinkedWorkspaceDeletion plan =
      PlanWorkspaceDeletion(profile, workspace_id);
  AddProfileBody(
      contents, profile, plan,
      session::LinkedWorkspaceDeletionText(
          plan, own ? session::IsolatedProfileName(*own) : std::u16string(),
          IsGerman()));
  return plan;
}

session::LinkedWorkspaceDeletion AddWorkspaceLinkBody(
    views::View* contents,
    Profile* profile,
    const base::Uuid& workspace_id,
    const std::string& target_dir) {
  const bool german = IsGerman();
  const std::optional<session::IsolatedProfileEntry> own =
      session::FindIsolatedWorkspaceProfile(profile);
  session::LinkedWorkspaceDeletion plan =
      PlanWorkspaceDeletion(profile, workspace_id);
  std::u16string text;
  if (target_dir.empty()) {
    plan = session::LimitToConfirmedDeletion(
        session::LinkedWorkspaceDeletion::kStructureOnly, plan);
    text = own ? session::UnlinkWorkspaceConfirmation(
                     session::IsolatedProfileName(*own), german)
               : std::u16string();
  } else {
    const std::optional<session::IsolatedProfileEntry> target =
        session::FindIsolatedProfile(LocalState(), target_dir);
    text = session::LinkWorkspaceConfirmation(
        target ? session::IsolatedProfileName(*target) : std::u16string(),
        own ? session::IsolatedProfileName(*own) : std::u16string(),
        plan == session::LinkedWorkspaceDeletion::kDeleteProfile, german);
  }
  AddProfileBody(contents, profile, plan, std::move(text));
  return plan;
}

void BrowserSidebarHostView::AppendWorkspaceLinkItems(
    bool isolated_profile,
    ui::SimpleMenuModel& into) {
  context_.link_profile_dirs.clear();
  context_.link_profile_model.reset();
  if (!controller_->view_model().workspace_id().has_value()) {
    return;
  }
  const std::optional<session::IsolatedProfileEntry> own =
      session::FindIsolatedWorkspaceProfile(browser_->GetProfile());
  const size_t own_count = workspace_service_->ordered_workspaces().size();
  // The main Profile keeps one Workspace; a separated Profile may give its
  // last one away, after the dialog said the Profile is deleted (K3).
  if (isolated_profile || own_count > 1) {
    context_.link_profile_model = std::make_unique<ui::SimpleMenuModel>(this);
    for (const session::LinkableProfile& target :
         session::LinkableProfiles(session::GetIsolatedProfiles(LocalState()))) {
      if ((own && target.profile_dir == own->profile_dir) ||
          context_.link_profile_dirs.size() >= kMaximumLinkTargets) {
        continue;
      }
      context_.link_profile_model->AddItem(
          kLinkWorkspaceToProfileCommandBase +
              static_cast<int>(context_.link_profile_dirs.size()),
          target.name);
      context_.link_profile_dirs.push_back(target.profile_dir);
    }
    if (!context_.link_profile_dirs.empty()) {
      into.AddSubMenu(
          kLinkWorkspaceSubmenuCommand,
          StructureText(u"Mit Profil verknüpfen …", u"Link to profile …"),
          context_.link_profile_model.get());
    }
  }
  if (isolated_profile && own_count > 1) {
    into.AddItem(
        kUnlinkWorkspaceCommand,
        StructureText(u"Verknüpfung lösen …", u"Unlink from profile …"));
  }
}

bool BrowserSidebarHostView::RunWorkspaceLinkCommand(int command_id) {
  if (context_.scope != ContextMenuScope::kWorkspace ||
      command_id < kUnlinkWorkspaceCommand ||
      command_id >= kOpenMainWorkspaceCommandBase) {
    return false;
  }
  const std::optional<base::Uuid> shown =
      controller_->view_model().workspace_id();
  if (!shown) {
    return true;
  }
  if (command_id == kUnlinkWorkspaceCommand) {
    ShowWorkspaceDialog(PendingWorkspaceAction::kUnlinkFromProfile, *shown);
    return true;
  }
  const size_t index =
      static_cast<size_t>(command_id - kLinkWorkspaceToProfileCommandBase);
  if (command_id >= kLinkWorkspaceToProfileCommandBase &&
      index < context_.link_profile_dirs.size()) {
    workspace_dialog_.link_target_dir = context_.link_profile_dirs[index];
    ShowWorkspaceDialog(PendingWorkspaceAction::kLinkToProfile, *shown);
  }
  return true;
}

}  // namespace ahoi::sidebar
