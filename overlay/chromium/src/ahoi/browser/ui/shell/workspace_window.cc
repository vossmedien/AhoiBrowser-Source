// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/workspace_window.h"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/linked_profile_runtime.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_directory_order.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "ui/base/base_window.h"

namespace ahoi::workspace_window {
namespace {

bool IsKnownWorkspace(Profile* profile, const base::Uuid& workspace_id) {
  WorkspaceService* service = WorkspaceServiceFactory::GetForProfile(profile);
  return service && std::ranges::any_of(service->ordered_workspaces(),
                                        [&workspace_id](const auto& workspace) {
                                          return workspace.id == workspace_id;
                                        });
}

void ShowAndActivate(BrowserWindowInterface* browser) {
  if (ui::BaseWindow* window = browser ? browser->GetWindow() : nullptr) {
    if (window->IsMinimized()) {
      window->Restore();
    }
    window->Show();
    window->Activate();
  }
}

// A main Profile loaded just now selects its Workspaces once its tab tree is
// read; until then a Workspace cannot be chosen for a window. Bounded so a
// Profile that never gets ready still shows its window.
constexpr int kReadyAttempts = 50;
constexpr base::TimeDelta kReadyRetryDelay = base::Milliseconds(100);

void ShowMainWorkspaceWhenReady(base::Uuid workspace_id,
                                base::WeakPtr<Profile> weak_profile,
                                int attempts_left) {
  Profile* const profile = weak_profile.get();
  if (!profile) {
    return;
  }
  SessionBridge* const bridge = SessionBridgeFactory::GetForProfile(profile);
  if (bridge && bridge->is_ready() && ShowInWindow(profile, workspace_id)) {
    return;
  }
  if (bridge && !bridge->is_ready() && bridge->is_operational() &&
      attempts_left > 0) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&ShowMainWorkspaceWhenReady, workspace_id,
                       std::move(weak_profile), attempts_left - 1),
        kReadyRetryDelay);
    return;
  }
  // Unknown Workspace or a Profile that does not get ready: its normal window
  // with its last Workspace.
  session::PresentProfileWindow(profile, /*source=*/nullptr, base::DoNothing());
}

}  // namespace

BrowserWindowInterface* OpenInNewWindow(Profile* profile,
                                        const base::Uuid& workspace_id) {
  if (!profile || profile->IsOffTheRecord() || !workspace_id.is_valid()) {
    return nullptr;
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  if (!bridge || !bridge->is_ready() ||
      !IsKnownWorkspace(profile, workspace_id)) {
    LOG(WARNING) << "Ahoi cannot open the Workspace in a new window: its "
                    "Profile is not ready or the Workspace is unknown.";
    return nullptr;
  }
  BrowserWindowCreateParams params(profile, /*from_user_gesture=*/true);
  // A new window for one Workspace never restores a previous session.
  params.should_trigger_session_restore = false;
  BrowserWindowInterface* browser = CreateBrowserWindow(std::move(params));
  if (!browser) {
    return nullptr;
  }
  // Before the window is shown, so it never appears with another Workspace.
  if (!bridge->SetActiveWorkspaceForWindow(
          browser, workspace_id, WorkspaceActivationSource::kSidebar)) {
    LOG(WARNING) << "Ahoi opened a new window but could not select the "
                    "Workspace in it.";
  }
  ShowAndActivate(browser);
  return browser;
}

BrowserWindowInterface* ShowInWindow(Profile* profile,
                                     const base::Uuid& workspace_id) {
  if (!profile || profile->IsOffTheRecord()) {
    return nullptr;
  }
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  BrowserWindowInterface* existing = nullptr;
  if (bridge && bridge->is_ready()) {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          ui::BaseWindow* window = browser->GetWindow();
          if (browser->GetProfile() == profile &&
              browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              !browser->IsDeleteScheduled() && window &&
              (window->IsVisible() || window->IsMinimized()) &&
              bridge->GetActiveWorkspaceForWindow(browser) == workspace_id) {
            existing = browser;
            return false;
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }
  if (existing) {
    ShowAndActivate(existing);
    return existing;
  }
  return OpenInNewWindow(profile, workspace_id);
}

std::vector<DockEntry> DockEntries(Profile* main_profile) {
  const bool german =
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de";
  std::vector<session::DirectoryWorkspace> main_keys;
  std::map<base::Uuid, DockEntry> details;
  WorkspaceService* service =
      main_profile && !main_profile->IsOffTheRecord()
          ? WorkspaceServiceFactory::GetForProfile(main_profile)
          : nullptr;
  if (service) {
    for (const auto& workspace : service->ordered_workspaces()) {
      main_keys.push_back(
          {.workspace_id = workspace.id, .sort_key = workspace.sort_key});
      details.emplace(workspace.id,
                      DockEntry{.title = DockEntryTitle(workspace.name,
                                                        std::nullopt, german),
                                .workspace_id = workspace.id});
    }
  }
  const std::vector<session::IsolatedProfileEntry> isolated =
      session::GetOpenableIsolatedWorkspaces();
  // ADR 0015: one entry per linked Workspace of a separated Profile.
  for (const session::OpenableLinkedWorkspace& item :
       session::FlattenOpenableMembers(isolated)) {
    details.emplace(
        item.workspace.workspace_id,
        DockEntry{.title = DockEntryTitle(item.workspace.name,
                                          item.profile_name, german),
                  .workspace_id = item.workspace.workspace_id,
                  .profile_dir = item.profile_dir});
  }
  std::vector<DockEntry> result;
  for (const session::DirectoryWorkspace& key :
       session::OrderDirectoryWorkspaces(main_keys, isolated)) {
    if (auto it = details.find(key.workspace_id); it != details.end()) {
      result.push_back(it->second);
    }
  }
  return result;
}

void OpenDockEntry(const DockEntry& entry) {
  if (!entry.profile_dir.empty()) {
    session::PresentIsolatedWorkspaceAt(entry.profile_dir, entry.workspace_id,
                                        /*source=*/nullptr, base::DoNothing());
    return;
  }
  session::LoadMainProfile(base::BindOnce(
      [](base::Uuid workspace_id, Profile* main_profile) {
        if (main_profile) {
          ShowMainWorkspaceWhenReady(workspace_id, main_profile->GetWeakPtr(),
                                     kReadyAttempts);
        }
      },
      entry.workspace_id));
}

std::u16string DockEntryTitle(
    const std::u16string& name,
    const std::optional<std::u16string>& separated_profile_name,
    bool german) {
  if (!separated_profile_name) {
    return name;
  }
  return base::StrCat(
      {name, session::WorkspaceLevelSuffix(session::WorkspaceLevel::kSeparated,
                                           *separated_profile_name, german)});
}

}  // namespace ahoi::workspace_window
