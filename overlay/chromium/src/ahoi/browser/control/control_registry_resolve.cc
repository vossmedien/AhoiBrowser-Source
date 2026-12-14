// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_registry_resolve.h"

#include <string>

#include "ahoi/browser/control/handlers/read_actions.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/session/workspace_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"

namespace ahoi::control {
namespace {

// The endpoint belongs to exactly one profile, so a token for profile A must
// never reach profile B's window - not even a regular one, and even when control
// is disabled in B. `read_private` widens this to the endpoint's own
// off-the-record profile and nothing else.
//
// AC-07: a token without `read_private` never reaches an incognito window,
// whatever tool asked for it. Returning nullptr makes the caller answer
// `not_found`, so the private window's existence is not disclosed either.
bool WindowIsAllowed(Profile* endpoint_profile,
                     const ClientContext& context,
                     BrowserWindowInterface* window) {
  if (!window) {
    return true;
  }
  Profile* window_profile = window->GetProfile();
  if (!window_profile || !endpoint_profile) {
    return false;
  }
  if (window_profile->GetOriginalProfile() !=
      endpoint_profile->GetOriginalProfile()) {
    return false;
  }
  if (context.scopes.Has(Scope::kReadPrivate)) {
    return true;
  }
  return !window_profile->IsOffTheRecord();
}

}  // namespace

BrowserWindowInterface* ResolveWindow(Profile* profile,
                                      BrowserWindowInterface* preferred,
                                      const ControlParams& params,
                                      const ClientContext& context) {
  if (const std::string* window_id = params.FindString("windowId")) {
    BrowserWindowInterface* window = FindWindowById(*window_id);
    return WindowIsAllowed(profile, context, window) ? window : nullptr;
  }
  GlobalBrowserCollection* collection = GlobalBrowserCollection::GetInstance();
  if (!collection) {
    return nullptr;
  }
  bool preferred_is_open = false;
  BrowserWindowInterface* first_of_profile = nullptr;
  collection->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (!browser || browser->IsDeleteScheduled()) {
          return true;
        }
        if (preferred && browser == preferred) {
          preferred_is_open = true;
          return false;
        }
        if (!first_of_profile && profile && browser->GetProfile() == profile) {
          first_of_profile = browser;
        }
        return true;
      },
      BrowserCollection::Order::kCreation);
  return preferred_is_open ? preferred : first_of_profile;
}

// Handlers run on the UI thread long after the table was built, so resolving
// the profile services per call is both correct and free of the dependency
// cycle that an eager lookup inside SessionBridgeFactory's build would create.
SessionBridge* ResolveBridge(Profile* profile, SessionBridge* preferred) {
  if (preferred) {
    return preferred;
  }
  return profile ? SessionBridgeFactory::GetForProfile(profile) : nullptr;
}

WorkspaceService* ResolveWorkspaceService(Profile* profile,
                                          WorkspaceService* preferred) {
  if (preferred) {
    return preferred;
  }
  return profile ? WorkspaceServiceFactory::GetForProfile(profile) : nullptr;
}

}  // namespace ahoi::control
