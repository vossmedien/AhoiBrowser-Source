// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/link_routing_dispatch.h"
#include "ahoi/browser/navigation/link_routing_dispatch_window.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "ahoi/browser/command_bar/quick_window.h"
#include "ahoi/browser/navigation/link_routing_editor.h"
#include "ahoi/browser/navigation/link_routing_target_chooser.h"
#include "ahoi/browser/navigation/open_link_in_workspace.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_profile_creation.h"
#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/session_prefs.h"
#include "ahoi/browser/session/workspace_directory_order.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "url/url_constants.h"

namespace ahoi::navigation {

namespace routing_dispatch {

using PendingRouteKey = std::pair<base::FilePath, GURL>;

std::set<PendingRouteKey>& PendingRoutes() {
  static base::NoDestructor<std::set<PendingRouteKey>> pending;
  return *pending;
}

// The per-URL fallback closure carries this lease through the existing async
// callback chain. Finishing/cancelling/destroying it releases the pending key.
struct PendingRoute {
  explicit PendingRoute(PendingRouteKey key) : key(std::move(key)) {}
  ~PendingRoute() { PendingRoutes().erase(key); }
  PendingRouteKey key;
};

std::shared_ptr<PendingRoute> AcquirePendingRoute(base::FilePath profile_path,
                                                  GURL url) {
  PendingRouteKey key(std::move(profile_path), std::move(url));
  if (!PendingRoutes().insert(key).second) {
    return nullptr;
  }
  return std::make_shared<PendingRoute>(std::move(key));
}

std::string DirName(const Profile* profile) {
  return profile->GetPath().BaseName().AsUTF8Unsafe();
}

bool IsRoutingProfile(Profile* profile, Profile* main_profile) {
  return profile && profile->IsRegularProfile() && !profile->IsOffTheRecord() &&
         (profile == main_profile ||
          session::IsIsolatedWorkspaceProfile(profile));
}

// The most recently activated visible normal window of the main Profile or
// of a fully separated Workspace; windows hidden by a hand-over are skipped.
BrowserWindowInterface* FindLastActiveWindow(Profile* main_profile) {
  BrowserWindowInterface* match = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&match, main_profile](BrowserWindowInterface* browser) {
        ui::BaseWindow* window = browser->GetWindow();
        if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
            browser->IsDeleteScheduled() || !window || !window->IsVisible() ||
            !IsRoutingProfile(browser->GetProfile(), main_profile)) {
          return true;
        }
        match = browser;
        return false;
      },
      BrowserCollection::Order::kActivation);
  return match;
}

gfx::Rect AnchorBounds(BrowserWindowInterface* source) {
  if (source && source->GetWindow()) {
    return source->GetWindow()->GetBounds();
  }
  display::Screen* screen = display::Screen::Get();
  return screen ? screen->GetPrimaryDisplay().work_area() : gfx::Rect();
}

std::u16string WorkspaceName(Profile* profile,
                             const std::optional<base::Uuid>& id) {
  if (id) {
    if (WorkspaceService* service =
            WorkspaceServiceFactory::GetForProfile(profile)) {
      for (const auto& workspace : service->ordered_workspaces()) {
        if (workspace.id == *id) {
          return workspace.name;
        }
      }
    }
  }
  return {};
}

void ShowTargetChooser(base::WeakPtr<Profile> main_profile,
                       GURL url,
                       LinkOpenMode mode,
                       ExternalUrlFallback fallback,
                       BrowserWindowInterface* window);

void OpenInWindow(base::WeakPtr<Profile> main_profile,
                  GURL url,
                  std::optional<base::Uuid> workspace_id,
                  ExternalUrlFallback fallback,
                  BrowserWindowInterface* window) {
  if (!main_profile || !g_browser_process ||
      !g_browser_process->local_state()) {
    return;
  }
  if (!window || window->IsDeleteScheduled() ||
      window->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !window->GetProfile()->IsRegularProfile() ||
      window->GetProfile()->IsOffTheRecord()) {
    if (workspace_id) {
      ShowTargetChooser(main_profile, std::move(url), LinkOpenMode::kNormalTab,
                        std::move(fallback),
                        FindLastActiveWindow(main_profile.get()));
      return;
    }
    LOG(WARNING) << "Link routing found no target window; default open.";
    fallback.Run({std::move(url)});
    return;
  }
  if (workspace_id) {
    if (window->GetProfile() != main_profile.get()) {
      const auto entry = session::FindIsolatedProfileByWorkspaceId(
          g_browser_process->local_state(), *workspace_id);
      if (!entry || entry->state == session::IsolatedProfileState::kDeleting ||
          entry->state == session::IsolatedProfileState::kConverting ||
          entry->profile_dir != DirName(window->GetProfile()) ||
          !session::FindOpenableMember(*entry, *workspace_id)) {
        ShowTargetChooser(main_profile, std::move(url),
                          LinkOpenMode::kNormalTab, std::move(fallback), window);
        return;
      }
    }
    // The Workspace is selected before the tab exists, so the new
    // WebContents is created with that Workspace's website session.
    SessionBridge* bridge =
        SessionBridgeFactory::GetForProfile(window->GetProfile());
    if (!bridge || !bridge->is_ready() ||
        !bridge->SetActiveWorkspaceForWindow(
            window, *workspace_id, WorkspaceActivationSource::kRouting) ||
        !bridge->GetWebsiteSessionBindingForWindow(window)) {
      // An explicit target cannot silently become another account's session.
      ShowTargetChooser(main_profile, std::move(url), LinkOpenMode::kNormalTab,
                        std::move(fallback), window);
      return;
    }
  }
  // OpenGURL uses a web-triggerable LINK transition. It would inherit the
  // native active tab's session, even if that tab belongs to another Workspace.
  NavigateParams params(window, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.url_typed_with_http_scheme = url.SchemeIs(url::kHttpScheme);
  const auto window_weak = window->GetWeakPtr();
  ::Navigate(&params);
  if (!params.navigated_or_inserted_contents || !window_weak ||
      window_weak->IsDeleteScheduled()) {
    return;
  }
  if (ui::BaseWindow* base_window = window_weak->GetWindow()) {
    base_window->Show();
    base_window->Activate();
  }
}

void ConfirmNormalTabFallback(base::WeakPtr<Profile> main_profile,
                              GURL url,
                              std::optional<base::Uuid> workspace_id,
                              ExternalUrlFallback fallback,
                              BrowserWindowInterface* window) {
  if (!main_profile || !window || window->IsDeleteScheduled() ||
      !window->GetWindow()) {
    return;
  }
  SessionBridge* bridge =
      SessionBridgeFactory::GetForProfile(window->GetProfile());
  if (!workspace_id && bridge) {
    workspace_id = bridge->GetActiveWorkspaceForWindow(window);
  }
  const auto name = WorkspaceName(window->GetProfile(), workspace_id);
  if (!workspace_id || name.empty()) {
    ShowTargetChooser(main_profile, std::move(url), LinkOpenMode::kQuickWindow,
                      std::move(fallback), window);
    return;
  }
  ShowWebsiteSessionChangeConfirmation(
      window->GetWindow()->GetNativeWindow(), name,
      /*adopting_quick_window=*/false,
      base::BindOnce(
          [](base::WeakPtr<Profile> main_profile,
             base::WeakPtr<BrowserWindowInterface> window, GURL url,
             base::Uuid workspace_id, ExternalUrlFallback fallback,
             bool accepted) {
            if (accepted && main_profile && window &&
                !window->IsDeleteScheduled()) {
              OpenInWindow(main_profile, std::move(url), workspace_id,
                           std::move(fallback), window.get());
            }
          },
          main_profile, window->GetWeakPtr(), std::move(url), *workspace_id,
          std::move(fallback)));
}

// Same window contract as quick_window::CreateAndShowQuickWindow(), but the
// popup's only tab is created directly with `url` instead of about:blank and
// the Command Bar, so the first navigation already is the routed one.
void OpenQuickWindow(GURL url,
                     gfx::Rect anchor_bounds,
                     ExternalUrlFallback fallback,
                     Profile* profile,
                     std::u16string workspace_name = {},
                     std::u16string profile_name = {}) {
  if (!profile || !profile->IsRegularProfile() || profile->IsOffTheRecord()) {
    fallback.Run({std::move(url)});
    return;
  }
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, profile,
                                   /*from_user_gesture=*/true);
  params.is_trusted_source = true;
  params.omit_from_session_restore = true;
  params.should_trigger_session_restore = false;
  params.initial_bounds =
      quick_window::CalculateQuickWindowBounds(anchor_bounds);
  params.initial_origin_specified =
      BrowserWindowCreateParams::ValueSpecified::kSpecified;
  // ADR 0015 (#67): a separated Workspace's Quick Window names its Profile.
  params.user_title = base::UTF16ToUTF8(LinkQuickWindowTitle(
      l10n_util::GetStringUTF16(IDS_AHOI_QUICK_WINDOW_TITLE), workspace_name,
      profile_name, base::i18n::GetConfiguredLocale().starts_with("de")));
  BrowserWindowInterface* const quick_window =
      CreateBrowserWindow(std::move(params));
  if (!quick_window) {
    fallback.Run({std::move(url)});
    return;
  }
  // An empty popup accepts the new tab itself (browser_navigator's
  // WindowCanOpenTabs), so nothing is redirected to a normal window.
  const auto quick_weak = quick_window->GetWeakPtr();
  quick_window->OpenGURL(url, WindowOpenDisposition::kNewForegroundTab);
  if (!quick_weak || quick_weak->IsDeleteScheduled()) {
    return;
  }
  if (ui::BaseWindow* window = quick_weak->GetWindow()) {
    window->Show();
    window->Activate();
  }
}

std::optional<bool> HasOwnWebsiteSessions(
    Profile* profile,
    BrowserWindowInterface* window,
    const std::optional<base::Uuid>& workspace_id) {
  SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
  if (!bridge) {
    return std::nullopt;
  }
  std::optional<base::Uuid> id = workspace_id;
  if (!id && window) {
    id = bridge->GetActiveWorkspaceForWindow(window);
  }
  if (!id) {
    return false;
  }
  // Without website sessions (the shipped state) every Workspace shares the
  // Profile's session, and the binding store has no root to read from: that
  // is "shared", not "unknown" (#95).
  if (!session::ShouldUseWorkspaceWebsiteSessions(profile->GetPrefs())) {
    return false;
  }
  const auto binding =
      session::GetOrCreateWebsiteSessionBinding(profile->GetPrefs(), *id);
  return binding ? std::make_optional(!binding->is_default()) : std::nullopt;
}

std::set<base::Uuid> MainWorkspaceIds(Profile* main_profile) {
  std::set<base::Uuid> ids;
  if (WorkspaceService* service =
          WorkspaceServiceFactory::GetForProfile(main_profile)) {
    for (const tab_tree::Workspace& workspace : service->ordered_workspaces()) {
      ids.insert(workspace.id);
    }
  }
  return ids;
}

void OpenLastActive(const GURL& url,
                    LinkOpenMode mode,
                    Profile* main_profile,
                    const ExternalUrlFallback& fallback) {
  BrowserWindowInterface* window = FindLastActiveWindow(main_profile);
  Profile* profile = window ? window->GetProfile() : main_profile;
  const auto own_sessions =
      HasOwnWebsiteSessions(profile, window, std::nullopt);
  if (mode == LinkOpenMode::kQuickWindow && !own_sessions) {
    ShowTargetChooser(main_profile->GetWeakPtr(), url, mode, fallback, window);
    return;
  }
  if (mode == LinkOpenMode::kQuickWindow &&
      !*own_sessions) {
    SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile);
    const auto workspace_id = window && bridge
                                  ? bridge->GetActiveWorkspaceForWindow(window)
                                  : std::nullopt;
    OpenQuickWindow(url, AnchorBounds(window), fallback, profile,
                    WorkspaceName(profile, workspace_id));
    return;
  }
  if (mode == LinkOpenMode::kQuickWindow && window) {
    ConfirmNormalTabFallback(main_profile->GetWeakPtr(), url, std::nullopt,
                             fallback, window);
    return;
  }
  if (window) {
    OpenInWindow(main_profile->GetWeakPtr(), url, std::nullopt, fallback, window);
    return;
  }
  session::PresentProfileWindow(
      main_profile, nullptr,
      base::BindOnce(&OpenInWindow, main_profile->GetWeakPtr(), url,
                     std::optional<base::Uuid>(),
                     fallback));
}

void OpenInMainWorkspace(const GURL& url,
                         const base::Uuid& workspace_id,
                         LinkOpenMode mode,
                         Profile* main_profile,
                         const ExternalUrlFallback& fallback) {
  BrowserWindowInterface* source = FindLastActiveWindow(main_profile);
  if (mode == LinkOpenMode::kQuickWindow) {
    // A Quick Window has no Workspace binding, so it can only carry the
    // Profile's shared website session.
    const auto own_sessions =
        HasOwnWebsiteSessions(main_profile, nullptr, workspace_id);
    if (!own_sessions) {
      ShowTargetChooser(main_profile->GetWeakPtr(), url, mode, fallback, source);
      return;
    }
    if (!*own_sessions) {
      OpenQuickWindow(url, AnchorBounds(source), fallback, main_profile,
                      WorkspaceName(main_profile, workspace_id));
      return;
    }
    if (source && source->GetProfile() == main_profile) {
      ConfirmNormalTabFallback(main_profile->GetWeakPtr(), url, workspace_id,
                               fallback, source);
    } else {
      session::PresentProfileWindow(
          main_profile, source,
          base::BindOnce(&ConfirmNormalTabFallback, main_profile->GetWeakPtr(),
                         url, std::optional<base::Uuid>(workspace_id), fallback));
    }
    return;
  }
  if (source && source->GetProfile() == main_profile) {
    OpenInWindow(main_profile->GetWeakPtr(), url, workspace_id, fallback, source);
    return;
  }
  session::PresentProfileWindow(
      main_profile, source,
      base::BindOnce(&OpenInWindow, main_profile->GetWeakPtr(), url, workspace_id,
                     fallback));
}

// #69: the Workspace hint is only tried, never an explicit target. When it
// cannot be activated in `window`, the tab opens in the window's active
// Workspace; the target chooser never appears and no binding is created.
void OpenHandoffInWindow(base::WeakPtr<Profile> main_profile,
                         GURL url,
                         std::optional<base::Uuid> workspace_hint,
                         ExternalUrlFallback fallback,
                         BrowserWindowInterface* window) {
  if (workspace_hint && main_profile && window &&
      !window->IsDeleteScheduled() &&
      window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
      window->GetProfile() == main_profile.get()) {
    SessionBridge* bridge =
        SessionBridgeFactory::GetForProfile(window->GetProfile());
    if (bridge && bridge->is_ready()) {
      bridge->SetActiveWorkspaceForWindow(window, *workspace_hint,
                                          WorkspaceActivationSource::kRouting);
    }
  }
  OpenInWindow(std::move(main_profile), std::move(url), std::nullopt,
               std::move(fallback), window);
}

// #69: a Handoff tab stays in the main Profile, in `workspace_hint` or, without
// one, in the Workspace of its last active window.
void OpenInMainProfile(const GURL& url,
                       const std::optional<base::Uuid>& workspace_hint,
                       Profile* main_profile,
                       const ExternalUrlFallback& fallback) {
  BrowserWindowInterface* source = FindLastActiveWindow(main_profile);
  if (source && source->GetProfile() == main_profile) {
    OpenHandoffInWindow(main_profile->GetWeakPtr(), url, workspace_hint,
                        fallback, source);
    return;
  }
  session::PresentProfileWindow(
      main_profile, source,
      base::BindOnce(&OpenHandoffInWindow, main_profile->GetWeakPtr(), url,
                     workspace_hint, fallback));
}

// Opens `url` in `target` (nullopt: the last active Workspace). A target that
// is neither a main Workspace nor an openable fully separated Workspace asks
// again; the route never silently changes the chosen website session.
void OpenRouted(const GURL& url,
                const std::optional<base::Uuid>& target,
                LinkOpenMode mode,
                Profile* main_profile,
                const ExternalUrlFallback& fallback) {
  if (!target) {
    OpenLastActive(url, mode, main_profile, fallback);
    return;
  }
  if (MainWorkspaceIds(main_profile).contains(*target)) {
    OpenInMainWorkspace(url, *target, mode, main_profile, fallback);
    return;
  }
  std::optional<session::IsolatedProfileEntry> entry =
      session::FindIsolatedProfileByWorkspaceId(
          g_browser_process->local_state(), *target);
  if (entry && entry->state != session::IsolatedProfileState::kDeleting &&
      entry->state != session::IsolatedProfileState::kConverting &&
      session::FindOpenableMember(*entry, *target)) {
    OpenInIsolatedWorkspace(url, *entry, *target, mode, main_profile,
                            fallback);
    return;
  }
  ShowTargetChooser(main_profile->GetWeakPtr(), url, mode, fallback,
                    FindLastActiveWindow(main_profile));
}

// The main Profile's Workspaces and the openable fully separated ones, in
// the process-wide order (ADR 0011 step 2, handoff 054). Only logical
// Workspace ids leave this function.
std::vector<LinkRoutingTargetOption> TargetOptions(Profile* main_profile) {
  std::vector<LinkRoutingTargetOption> options;
  for (const LinkWorkspaceCandidate& candidate :
       CollectLinkWorkspaceCandidates(main_profile)) {
    options.push_back({.workspace_id = candidate.workspace_id,
                       .name = candidate.name,
                       .separated = candidate.separated});
  }
  return options;
}

// The user's explicit answer to the target chooser. Only a checked
// "Für diese Website merken" writes a rule; nothing is learned implicitly.
void OnTargetChosen(GURL url,
                    LinkOpenMode mode,
                    ExternalUrlFallback fallback,
                    base::WeakPtr<Profile> main_profile,
                    std::optional<LinkRoutingTargetChoice> choice) {
  if (!choice) {
    LOG(WARNING) << "Link routing target choice was cancelled; the link is "
                    "not opened.";
    return;
  }
  if (!main_profile) {
    return;
  }
  bool target_available = false;
  for (const auto& option : TargetOptions(main_profile.get())) {
    target_available |= option.workspace_id == choice->workspace_id;
  }
  if (!target_available) {
    ShowTargetChooser(main_profile, url, mode, fallback,
                      FindLastActiveWindow(main_profile.get()));
    return;
  }
  if (choice->remember) {
    PrefService* prefs = main_profile->GetPrefs();
    RoutingSettings settings = ReadRoutingSettings(*prefs);
    if (!RememberSiteChoice(settings, url, choice->workspace_id, mode,
                            base::Uuid::GenerateRandomV4()) ||
        !WriteRoutingSettings(prefs, settings)) {
      LOG(WARNING) << "Link routing could not remember the chosen Workspace "
                      "for this website.";
    }
  }
  OpenRouted(url, choice->workspace_id, mode, main_profile.get(), fallback);
}

// Asks for a new target over `window` because the winning explicit target no
// longer exists. Without a chooser the link stays unopened.
void ShowTargetChooser(base::WeakPtr<Profile> main_profile,
                       GURL url,
                       LinkOpenMode mode,
                       ExternalUrlFallback fallback,
                       BrowserWindowInterface* window) {
  if (!main_profile || !g_browser_process ||
      !g_browser_process->local_state()) {
    return;
  }
  gfx::NativeWindow parent;
  if (window && !window->IsDeleteScheduled() && window->GetWindow()) {
    window->GetWindow()->Show();
    window->GetWindow()->Activate();
    parent = window->GetWindow()->GetNativeWindow();
  }
  if (!ShowLinkRoutingTargetChooser(
          parent, url, TargetOptions(main_profile.get()),
          base::BindOnce(&OnTargetChosen, url, mode, fallback,
                         main_profile))) {
    LOG(WARNING) << "Link routing target Workspace is no longer available and "
                    "no chooser could be shown; leaving the link unopened.";
  }
}

void Dispatch(Profile* main_profile,
              const RoutingSettings& settings,
              const std::vector<GURL>& urls,
              const ExternalUrlFallback& fallback) {
  std::set<base::Uuid> available = MainWorkspaceIds(main_profile);
  for (const session::OpenableLinkedWorkspace& item :
       session::GetOpenableLinkedWorkspaces()) {
    available.insert(item.workspace.workspace_id);
  }

  for (const GURL& url : urls) {
    auto pending = AcquirePendingRoute(main_profile->GetPath(), url);
    if (!pending) {
      continue;
    }
    ExternalUrlFallback request_fallback = base::BindRepeating(
        [](std::shared_ptr<PendingRoute> /*pending*/,
           ExternalUrlFallback fallback, std::vector<GURL> urls) {
          fallback.Run(std::move(urls));
        },
        std::move(pending), fallback);
    const RouteResult route = ResolveRoute(settings, url, available);
    if (route.disposition == RouteDisposition::kNeedsTargetChoice) {
      // Verständliche Zielauswahl: the explicit target is gone, so the user
      // picks a Workspace (optionally remembered for this website).
      if (BrowserWindowInterface* window = FindLastActiveWindow(main_profile)) {
        ShowTargetChooser(main_profile->GetWeakPtr(), url, route.mode,
                          request_fallback, window);
      } else {
        session::PresentProfileWindow(
            main_profile, nullptr,
            base::BindOnce(&ShowTargetChooser, main_profile->GetWeakPtr(), url,
                           route.mode, request_fallback));
      }
      continue;
    }
    OpenRouted(url, route.target_workspace_id, route.mode, main_profile,
               request_fallback);
  }
}

}  // namespace routing_dispatch

}  // namespace ahoi::navigation
