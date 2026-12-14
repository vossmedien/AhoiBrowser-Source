// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/linked_profile_runtime.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_id.h"
#include "ui/base/window_open_disposition.h"

namespace ahoi::session {

namespace {

// A Profile loaded just now reads its tree first; until then no Workspace
// can be created or selected. Bounded like the Dock menu's wait.
constexpr int kReadyAttempts = 50;
constexpr base::TimeDelta kReadyRetryDelay = base::Milliseconds(100);

std::string DirOf(const Profile* profile) {
  return profile->GetPath().BaseName().AsUTF8Unsafe();
}

PrefService* LocalState() {
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

// Runs `done` with the Profile's SessionBridge once it is ready, or with
// nullptr when the Profile went away or never got ready.
void RunWhenBridgeReady(base::WeakPtr<Profile> weak_profile,
                        int attempts_left,
                        base::OnceCallback<void(SessionBridge*)> done) {
  Profile* profile = weak_profile.get();
  SessionBridge* bridge =
      profile ? SessionBridgeFactory::GetForProfile(profile) : nullptr;
  if (bridge && bridge->is_ready()) {
    std::move(done).Run(bridge);
    return;
  }
  if (!bridge || !bridge->is_operational() || attempts_left <= 0) {
    std::move(done).Run(nullptr);
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&RunWhenBridgeReady, std::move(weak_profile),
                     attempts_left - 1, std::move(done)),
      kReadyRetryDelay);
}

BrowserWindowInterface* FindWindow(const SessionID& id) {
  BrowserWindowInterface* found = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&found, &id](BrowserWindowInterface* browser) {
        if (browser->GetSessionID() == id) {
          found = browser;
          return false;
        }
        return true;
      },
      BrowserCollection::Order::kCreation);
  return found;
}

std::set<base::Uuid>& HandOversInFlight() {
  static base::NoDestructor<std::set<base::Uuid>> in_flight;
  return *in_flight;
}

// Whether a Profile other than `own_dir` still carries `workspace_id`: a
// settled member of another separated Profile, or a live Workspace of the
// main Profile. nullopt while that cannot be known (main Profile not loaded).
std::optional<bool> LivesElsewhere(PrefService* local_state,
                                   const std::string& own_dir,
                                   const base::Uuid& workspace_id) {
  // Only a live Profile carries it; one being deleted (K3) gave it away.
  for (const IsolatedProfileEntry& other : GetIsolatedProfiles(local_state)) {
    if (other.profile_dir != own_dir &&
        (other.state == IsolatedProfileState::kActive ||
         other.state == IsolatedProfileState::kCreating) &&
        FindOpenableMember(other, workspace_id)) {
      return true;
    }
  }
  // The main Profile's Workspaces are known once its tree has been read.
  Profile* main_profile = GetLoadedMainProfile();
  SessionBridge* main_bridge =
      main_profile ? SessionBridgeFactory::GetForProfile(main_profile)
                   : nullptr;
  WorkspaceService* main_service =
      main_profile ? WorkspaceServiceFactory::GetForProfile(main_profile)
                   : nullptr;
  if (!main_bridge || !main_bridge->is_ready() || !main_service) {
    return std::nullopt;
  }
  for (const tab_tree::Workspace& workspace :
       main_service->ordered_workspaces()) {
    if (workspace.id == workspace_id && !workspace.tombstone) {
      return true;
    }
  }
  return false;
}

void ReconcileOne(Profile* profile) {
  PrefService* local_state = LocalState();
  WorkspaceService* service =
      profile ? WorkspaceServiceFactory::GetForProfile(profile) : nullptr;
  SessionBridge* bridge =
      profile ? SessionBridgeFactory::GetForProfile(profile) : nullptr;
  if (!local_state || !service || !bridge || !bridge->is_ready()) {
    return;
  }
  const std::optional<IsolatedProfileEntry> entry =
      FindIsolatedProfile(local_state, DirOf(profile));
  if (!entry || entry->state != IsolatedProfileState::kActive) {
    return;
  }
  const std::vector<LinkedWorkspace> registered =
      IsolatedProfileMembers(*entry);
  std::vector<LinkedWorkspace> members;
  std::vector<base::Uuid> discarded;
  for (LinkedWorkspace member :
       MembersFromTree(*entry, service->ordered_workspaces())) {
    const bool known = std::ranges::any_of(
        registered, [&member](const LinkedWorkspace& old) {
          return old.workspace_id == member.workspace_id;
        });
    const bool interrupted =
        member.pending && !HandOversInFlight().contains(member.workspace_id);
    if (!known || interrupted) {
      const std::optional<bool> elsewhere =
          LivesElsewhere(local_state, entry->profile_dir, member.workspace_id);
      // Unknown placement (main Profile not loaded) lets a new Workspace of
      // this Profile join, so creating one here never waits for it.
      if (!known && elsewhere.value_or(false)) {
        // Live in another Profile (a hand-over this side never finished, or
        // a move still arriving by sync): it joins once that copy is gone.
        // It is never deleted here, which could undo another device's move.
        continue;
      }
      if (interrupted) {
        if (!elsewhere) {
          members.push_back(std::move(member));  // decided once main loads
          continue;
        }
        if (*elsewhere) {
          // The source kept it (crash or failed release): drop this copy.
          discarded.push_back(member.workspace_id);
          continue;
        }
        member.pending = false;  // The source released it already.
      }
    }
    members.push_back(std::move(member));
  }
  SetIsolatedProfileMembers(local_state, entry->profile_dir,
                            std::move(members));
  if (!discarded.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<Profile> profile, std::vector<base::Uuid> ids) {
              SessionBridge* bridge =
                  profile ? SessionBridgeFactory::GetForProfile(profile.get())
                          : nullptr;
              for (const base::Uuid& id : ids) {
                if (bridge &&
                    bridge->DeleteWorkspace(id) !=
                        tab_tree::TabTreeStore::Result::kOk) {
                  LOG(WARNING) << "Ahoi kept the copy of an interrupted "
                                  "Workspace hand-over";
                }
              }
            },
            profile->GetWeakPtr(), std::move(discarded)));
  }
}

}  // namespace

void ReconcileLinkedProfileMembers(Profile* profile) {
  static bool reconciling = false;
  PrefService* local_state = LocalState();
  if (reconciling || !profile || !local_state) {
    return;
  }
  reconciling = true;
  const base::Value before = local_state->GetValue(kIsolatedProfilesPref)
                                 .Clone();
  ReconcileOne(profile);
  // A change of the main Profile's Workspaces (its tree read, a hand-over's
  // source released, a move arriving by sync) decides what the separated
  // Profiles left pending or kept out (LivesElsewhere()).
  const bool main_changed = profile == GetLoadedMainProfile();
  if (main_changed ||
      local_state->GetValue(kIsolatedProfilesPref) != before) {
    if (ProfileManager* manager = g_browser_process->profile_manager()) {
      for (Profile* other : manager->GetLoadedProfiles()) {
        if (other != profile && other->IsRegularProfile()) {
          ReconcileOne(other);
        }
      }
    }
  }
  reconciling = false;
}

void SetLinkedWorkspaceSortKey(Profile* profile,
                               const base::Uuid& workspace_id,
                               const std::string& sort_key) {
  PrefService* local_state = LocalState();
  if (!profile || !local_state) {
    return;
  }
  ReconcileLinkedProfileMembers(profile);
  const std::optional<IsolatedProfileEntry> entry =
      FindIsolatedProfile(local_state, DirOf(profile));
  if (!entry) {
    return;
  }
  std::vector<LinkedWorkspace> members = IsolatedProfileMembers(*entry);
  for (LinkedWorkspace& member : members) {
    if (member.workspace_id == workspace_id) {
      member.sort_key = sort_key;
    }
  }
  SetIsolatedProfileMembers(local_state, entry->profile_dir,
                            std::move(members));
}

void PresentIsolatedWorkspaceAt(
    const std::string& profile_dir,
    const base::Uuid& workspace_id,
    BrowserWindowInterface* source,
    base::OnceCallback<void(BrowserWindowInterface*)> done) {
  PresentIsolatedWorkspace(
      profile_dir, source,
      base::BindOnce(
          [](base::Uuid workspace_id,
             base::OnceCallback<void(BrowserWindowInterface*)> done,
             BrowserWindowInterface* window) {
            if (!window) {
              std::move(done).Run(nullptr);
              return;
            }
            const SessionID window_id = window->GetSessionID();
            RunWhenBridgeReady(
                window->GetProfile()->GetWeakPtr(), kReadyAttempts,
                base::BindOnce(
                    [](base::Uuid workspace_id, SessionID window_id,
                       base::OnceCallback<void(BrowserWindowInterface*)> done,
                       SessionBridge* bridge) {
                      BrowserWindowInterface* window = FindWindow(window_id);
                      if (bridge && window) {
                        std::ignore = bridge->SetActiveWorkspaceForWindow(
                            window, workspace_id,
                            WorkspaceActivationSource::kSidebar);
                      }
                      std::move(done).Run(window);
                    },
                    workspace_id, window_id, std::move(done)));
          },
          workspace_id, std::move(done)));
}

void CreateWorkspaceInIsolatedProfile(const std::string& profile_dir,
                                      std::u16string name,
                                      std::u16string icon,
                                      std::optional<uint32_t> accent_argb,
                                      std::optional<themes::SpaceTheme> theme,
                                      std::string sort_key,
                                      BrowserWindowInterface* source,
                                      base::OnceCallback<void(bool)> done) {
  const SessionID source_id =
      source ? source->GetSessionID() : SessionID::InvalidValue();
  LoadWorkspaceProfile(
      profile_dir,
      base::BindOnce(
          [](std::string profile_dir, std::u16string name, std::u16string icon,
             std::optional<uint32_t> accent_argb,
             std::optional<themes::SpaceTheme> theme, std::string sort_key,
             SessionID source_id, base::OnceCallback<void(bool)> done,
             Profile* profile) {
            if (!profile) {
              std::move(done).Run(false);
              return;
            }
            RunWhenBridgeReady(
                profile->GetWeakPtr(), kReadyAttempts,
                base::BindOnce(
                    [](base::WeakPtr<Profile> weak_profile,
                       std::string profile_dir, std::u16string name,
                       std::u16string icon,
                       std::optional<uint32_t> accent_argb,
                       std::optional<themes::SpaceTheme> theme,
                       std::string sort_key, SessionID source_id,
                       base::OnceCallback<void(bool)> done,
                       SessionBridge* bridge) {
                      // The Profile's own level `shared` is the link: the
                      // new Workspace uses this Profile's default partition.
                      const std::optional<base::Uuid> created =
                          bridge ? bridge->CreateWorkspace(
                                       std::move(name), std::move(icon),
                                       accent_argb,
                                       /*own_website_sessions=*/false,
                                       std::move(theme))
                                 : std::nullopt;
                      if (!created) {
                        std::move(done).Run(false);
                        return;
                      }
                      SetLinkedWorkspaceSortKey(weak_profile.get(), *created,
                                                sort_key);
                      PresentIsolatedWorkspaceAt(
                          profile_dir, *created,
                          source_id.is_valid() ? FindWindow(source_id)
                                               : nullptr,
                          base::BindOnce(
                              [](base::OnceCallback<void(bool)> done,
                                 BrowserWindowInterface* window) {
                                std::move(done).Run(window != nullptr);
                              },
                              std::move(done)));
                    },
                    profile->GetWeakPtr(), std::move(profile_dir),
                    std::move(name), std::move(icon), accent_argb,
                    std::move(theme), std::move(sort_key), source_id,
                    std::move(done)));
          },
          profile_dir, std::move(name), std::move(icon), accent_argb,
          std::move(theme), std::move(sort_key), source_id, std::move(done)));
}

void BeginLinkHandOver(const base::Uuid& workspace_id) {
  HandOversInFlight().insert(workspace_id);
}

void EndLinkHandOver(const base::Uuid& workspace_id) {
  HandOversInFlight().erase(workspace_id);
}

void SettleLinkedWorkspace(const base::Uuid& workspace_id) {
  EndLinkHandOver(workspace_id);
  PrefService* local_state = LocalState();
  // After the source released it, the pending claim is the only one left.
  const std::optional<IsolatedProfileEntry> target =
      FindIsolatedProfileByWorkspaceId(local_state, workspace_id);
  if (target) {
    FinishIsolatedProfileMember(local_state, target->profile_dir,
                                workspace_id);
  }
}

void LinkIntoIsolatedProfile(const std::string& profile_dir,
                             LinkedWorkspace member,
                             PendingWorkspaceConversion pending,
                             BrowserWindowInterface* source) {
  const base::Uuid workspace_id = member.workspace_id;
  member.pending = true;
  BeginLinkHandOver(workspace_id);
  auto fail = base::BindOnce(
      [](std::string profile_dir, base::Uuid workspace_id,
         base::OnceCallback<void(bool)> done) {
        RemoveWorkspaceFromIsolatedProfile(LocalState(), profile_dir,
                                           workspace_id);
        EndLinkHandOver(workspace_id);
        std::move(done).Run(false);
      },
      profile_dir, workspace_id);
  if (!AddWorkspaceToIsolatedProfile(LocalState(), profile_dir, member)) {
    EndLinkHandOver(workspace_id);
    std::move(pending.done).Run(false);
    return;
  }
  const SessionID source_id =
      source ? source->GetSessionID() : SessionID::InvalidValue();
  LoadWorkspaceProfile(
      profile_dir,
      base::BindOnce(
          [](std::string profile_dir, base::Uuid workspace_id,
             SessionID source_id, PendingWorkspaceConversion pending,
             base::OnceCallback<void(base::OnceCallback<void(bool)>)> fail,
             Profile* profile) {
            if (!profile) {
              std::move(fail).Run(std::move(pending.done));
              return;
            }
            RunWhenBridgeReady(
                profile->GetWeakPtr(), kReadyAttempts,
                base::BindOnce(
                    [](std::string profile_dir, base::Uuid workspace_id,
                       SessionID source_id, PendingWorkspaceConversion pending,
                       base::OnceCallback<void(base::OnceCallback<void(bool)>)>
                           fail,
                       SessionBridge* bridge) {
                      if (!bridge) {
                        std::move(fail).Run(std::move(pending.done));
                        return;
                      }
                      std::vector<GURL> reopen_urls =
                          std::move(pending.reopen_urls);
                      base::OnceCallback<void(bool)> done =
                          std::move(pending.done);
                      pending.done = base::BindOnce(
                          [](std::string profile_dir, base::Uuid workspace_id,
                             SessionID source_id, std::vector<GURL> urls,
                             base::OnceCallback<void(bool)> done,
                             base::OnceCallback<void(
                                 base::OnceCallback<void(bool)>)> fail,
                             bool imported) {
                            if (!imported) {
                              std::move(fail).Run(std::move(done));
                              return;
                            }
                            // The source deletes its copy next; the window
                            // shows the Workspace in its new Profile, where
                            // its open temporary pages reopen.
                            std::move(done).Run(true);
                            // A source Profile deleted with its last
                            // Workspace no longer anchors the window.
                            BrowserWindowInterface* anchor =
                                source_id.is_valid() ? FindWindow(source_id)
                                                     : nullptr;
                            if (anchor && anchor->IsDeleteScheduled()) {
                              anchor = nullptr;
                            }
                            PresentIsolatedWorkspaceAt(
                                profile_dir, workspace_id, anchor,
                                base::BindOnce(
                                    [](std::vector<GURL> urls,
                                       BrowserWindowInterface* window) {
                                      for (const GURL& url : urls) {
                                        if (window) {
                                          window->OpenGURL(
                                              url, WindowOpenDisposition::
                                                       NEW_BACKGROUND_TAB);
                                        }
                                      }
                                    },
                                    std::move(urls)));
                          },
                          profile_dir, workspace_id, source_id,
                          std::move(reopen_urls), std::move(done),
                          std::move(fail));
                      bridge->ImportLinkedWorkspace(std::move(pending),
                                                    /*attempt=*/0);
                    },
                    std::move(profile_dir), workspace_id, source_id,
                    std::move(pending), std::move(fail)));
          },
          profile_dir, workspace_id, source_id, std::move(pending),
          std::move(fail)));
}

}  // namespace ahoi::session
