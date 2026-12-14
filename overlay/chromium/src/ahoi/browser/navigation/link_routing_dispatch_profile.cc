// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Profile-loading paths are deliberately separate from the rule dispatcher.
// They may create or present a Chromium window, while the dispatcher only
// resolves a logical Workspace and keeps its per-URL lease.

#include "ahoi/browser/navigation/link_routing_dispatch_window.h"

#include <map>
#include <memory>
#include <utility>

#include "ahoi/browser/navigation/link_routing_editor.h"
#include "ahoi/browser/navigation/open_link_in_workspace.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/session/workspace_directory_order.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/functional/bind.h"
#include "base/files/file_util.h"
#include "base/memory/weak_ptr.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/common/chrome_constants.h"
#include "components/prefs/pref_service.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::navigation {

namespace routing_dispatch {

// ADR 0015: `workspace_id` is one of the linked Workspaces of `entry`.
void OpenInIsolatedWorkspace(const GURL& url,
                             const session::IsolatedProfileEntry& entry,
                             const base::Uuid& workspace_id,
                             LinkOpenMode mode,
                             Profile* main_profile,
                             const ExternalUrlFallback& fallback) {
  BrowserWindowInterface* source = FindLastActiveWindow(main_profile);
  if (mode != LinkOpenMode::kQuickWindow && source &&
      source->GetProfile()->GetPath().BaseName().AsUTF8Unsafe() ==
          entry.profile_dir) {
    OpenInWindow(main_profile->GetWeakPtr(), url, workspace_id, fallback,
                 source);
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager) {
    return;
  }
  const base::FilePath path =
      manager->user_data_dir().AppendASCII(entry.profile_dir);
  auto loaded = base::BindOnce(
      [](base::WeakPtr<Profile> main_profile,
         base::WeakPtr<BrowserWindowInterface> source,
         session::IsolatedProfileEntry expected, base::Uuid workspace_id,
         GURL url, LinkOpenMode mode, ExternalUrlFallback fallback,
         Profile* profile) {
        if (!main_profile || !g_browser_process ||
            !g_browser_process->local_state()) {
          return;
        }
        if (source && source->IsDeleteScheduled()) {
          source.reset();
        }
        const auto current = session::FindIsolatedProfileByWorkspaceId(
            g_browser_process->local_state(), workspace_id);
        const auto member =
            current ? session::FindOpenableMember(*current, workspace_id)
                    : std::nullopt;
        if (!profile || !profile->IsRegularProfile() ||
            profile->IsOffTheRecord() || !current || !member ||
            current->state == session::IsolatedProfileState::kDeleting ||
            current->state == session::IsolatedProfileState::kConverting ||
            current->profile_dir != expected.profile_dir ||
            profile->GetPath().BaseName().AsUTF8Unsafe() !=
                expected.profile_dir) {
          ShowTargetChooser(main_profile, url, mode, fallback,
                            FindLastActiveWindow(main_profile.get()));
          return;
        }
        if (mode == LinkOpenMode::kQuickWindow) {
          OpenQuickWindow(url, AnchorBounds(source.get()), fallback, profile,
                          member->name,
                          session::IsolatedProfileName(*current));
          return;
        }
        session::PresentProfileWindow(
            profile, source.get(),
            base::BindOnce(&OpenInWindow, main_profile, url,
                           std::optional<base::Uuid>(workspace_id), fallback));
      },
      main_profile->GetWeakPtr(),
      source ? source->GetWeakPtr()
             : base::WeakPtr<BrowserWindowInterface>(),
      entry, workspace_id, url, mode, fallback);
  if (manager->GetProfileByPath(path)) {
    manager->LoadProfileByPath(path, false, std::move(loaded));
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&base::PathExists,
                     path.Append(chrome::kPreferencesFilename)),
      base::BindOnce(
          [](base::WeakPtr<Profile> main_profile,
             session::IsolatedProfileEntry expected, base::Uuid workspace_id,
             base::FilePath path, base::OnceCallback<void(Profile*)> loaded,
             bool exists) {
            if (!main_profile || !g_browser_process ||
                !g_browser_process->local_state()) {
              return;
            }
            ProfileManager* manager = g_browser_process->profile_manager();
            const auto current = session::FindIsolatedProfileByWorkspaceId(
                g_browser_process->local_state(), workspace_id);
            if (!exists || !manager || !current ||
                current->profile_dir != expected.profile_dir ||
                current->state == session::IsolatedProfileState::kDeleting ||
                current->state == session::IsolatedProfileState::kConverting) {
              std::move(loaded).Run(nullptr);
              return;
            }
            manager->LoadProfileByPath(path, false, std::move(loaded));
          },
          main_profile->GetWeakPtr(), entry, workspace_id, path,
          std::move(loaded)));
}

}  // namespace routing_dispatch

std::vector<LinkWorkspaceCandidate> CollectLinkWorkspaceCandidates(
    Profile* main_profile) {
  std::vector<LinkWorkspaceCandidate> candidates;
  if (!main_profile) {
    return candidates;
  }
  std::vector<session::DirectoryWorkspace> main_keys;
  std::map<base::Uuid, LinkWorkspaceCandidate> by_id;
  if (WorkspaceService* service =
          WorkspaceServiceFactory::GetForProfile(main_profile)) {
    for (const tab_tree::Workspace& workspace : service->ordered_workspaces()) {
      main_keys.push_back(
          {.workspace_id = workspace.id, .sort_key = workspace.sort_key});
      const auto binding = session::FindWebsiteSessionBinding(
          main_profile->GetPrefs(), workspace.id);
      by_id.emplace(workspace.id, LinkWorkspaceCandidate{
                                      .workspace_id = workspace.id,
                                      .name = workspace.name,
                                      .icon = workspace.icon,
                                      .accent_argb = workspace.accent_argb,
                                      .own_website_sessions =
                                          binding && !binding->is_default()});
    }
  }
  const std::vector<session::IsolatedProfileEntry> isolated =
      session::GetOpenableIsolatedWorkspaces();
  for (const session::OpenableLinkedWorkspace& item :
       session::FlattenOpenableMembers(isolated)) {
    by_id.emplace(
        item.workspace.workspace_id,
        LinkWorkspaceCandidate{.workspace_id = item.workspace.workspace_id,
                               .name = item.workspace.name,
                               .icon = item.workspace.icon,
                               .accent_argb = item.workspace.accent_argb,
                               .separated = true,
                               .profile_name = item.profile_name});
  }
  for (const session::DirectoryWorkspace& key :
       session::OrderDirectoryWorkspaces(main_keys, isolated)) {
    if (auto it = by_id.find(key.workspace_id); it != by_id.end()) {
      candidates.push_back(it->second);
    }
  }
  return candidates;
}

void OpenLinkInWorkspaceQuickWindow(const GURL& url,
                                    const base::Uuid& workspace_id,
                                    BrowserWindowInterface* source) {
  Profile* main_profile = session::GetLoadedMainProfile();
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!main_profile || !local_state || !IsRoutableUrl(url)) {
    return;
  }
  const ExternalUrlFallback fallback = base::BindRepeating(
      [](base::WeakPtr<BrowserWindowInterface> source, std::vector<GURL> urls) {
        for (const GURL& url : urls) {
          if (source && !source->IsDeleteScheduled()) {
            source->OpenGURL(url, WindowOpenDisposition::kNewForegroundTab);
          }
        }
      },
      source ? source->GetWeakPtr() : base::WeakPtr<BrowserWindowInterface>());
  if (routing_dispatch::MainWorkspaceIds(main_profile).contains(workspace_id)) {
    routing_dispatch::OpenInMainWorkspace(url, workspace_id,
                                           LinkOpenMode::kQuickWindow,
                                           main_profile, fallback);
    return;
  }
  const auto entry =
      session::FindIsolatedProfileByWorkspaceId(local_state, workspace_id);
  if (entry && entry->state == session::IsolatedProfileState::kActive &&
      session::FindOpenableMember(*entry, workspace_id)) {
    routing_dispatch::OpenInIsolatedWorkspace(
        url, *entry, workspace_id, LinkOpenMode::kQuickWindow, main_profile,
        fallback);
    return;
  }
  fallback.Run({url});
}

bool OpenHandoffUrl(const GURL& url,
                    const std::optional<base::Uuid>& workspace_hint,
                    ExternalUrlFallback fallback) {
  if (!IsRoutableUrl(url) || !g_browser_process ||
      !g_browser_process->profile_manager() || !fallback) {
    return false;
  }
  auto open = [](GURL url, std::optional<base::Uuid> hint,
                 ExternalUrlFallback fallback, Profile* main_profile) {
    if (!main_profile) {
      fallback.Run({std::move(url)});
      return;
    }
    if (hint) {
      const auto binding =
          session::FindWebsiteSessionBinding(main_profile->GetPrefs(), *hint);
      if (!routing_dispatch::MainWorkspaceIds(main_profile).contains(*hint) ||
          (session::ShouldUseWorkspaceWebsiteSessions(main_profile->GetPrefs()) &&
           !(binding && binding->is_default()))) {
        hint.reset();
      }
    }
    routing_dispatch::OpenInMainProfile(url, hint, main_profile, fallback);
  };
  if (Profile* main_profile = session::GetLoadedMainProfile()) {
    open(url, workspace_hint, std::move(fallback), main_profile);
    return true;
  }
  session::LoadMainProfile(
      base::BindOnce(open, url, workspace_hint, std::move(fallback)));
  return true;
}

bool RouteExternalUrls(const std::vector<GURL>& urls,
                       ExternalUrlFallback fallback) {
  std::vector<GURL> routable = NormalizeAndDedupUrls(urls);
  if (routable.empty() || !g_browser_process ||
      !g_browser_process->profile_manager() || !fallback) {
    return false;
  }
  if (Profile* main_profile = session::GetLoadedMainProfile()) {
    const RoutingSettings settings =
        ReadRoutingSettings(*main_profile->GetPrefs());
    if (!settings.enabled) {
      return false;
    }
    routing_dispatch::Dispatch(main_profile, settings, routable, fallback);
    return true;
  }
  std::vector<GURL> loading_urls;
  std::vector<std::shared_ptr<routing_dispatch::PendingRoute>> loading_leases;
  for (const auto& url : routable) {
    auto pending = routing_dispatch::AcquirePendingRoute(base::FilePath(), url);
    if (pending) {
      loading_urls.push_back(url);
      loading_leases.push_back(std::move(pending));
    }
  }
  if (loading_urls.empty()) {
    return true;
  }
  session::LoadMainProfile(base::BindOnce(
      [](std::vector<std::shared_ptr<routing_dispatch::PendingRoute>>
             /*loading_leases*/,
         std::vector<GURL> urls, ExternalUrlFallback fallback,
         Profile* main_profile) {
        if (!main_profile) {
          fallback.Run(std::move(urls));
          return;
        }
        const RoutingSettings settings =
            ReadRoutingSettings(*main_profile->GetPrefs());
        if (!settings.enabled) {
          fallback.Run(std::move(urls));
          return;
        }
        routing_dispatch::Dispatch(main_profile, settings, urls, fallback);
      },
      std::move(loading_leases), std::move(loading_urls), std::move(fallback)));
  return true;
}

}  // namespace ahoi::navigation
