// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_RESOLVE_H_
#define AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_RESOLVE_H_

#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_types.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi {
class SessionBridge;
class WorkspaceService;
}  // namespace ahoi

namespace ahoi::control {

// Handlers run on the UI thread long after the dispatch table was built, so the
// services a call needs are resolved per call. The table holds at most a hint;
// in production those hints are null because ControlService builds the table
// before any window exists.
SessionBridge* ResolveBridge(Profile* profile, SessionBridge* preferred);
WorkspaceService* ResolveWorkspaceService(Profile* profile,
                                          WorkspaceService* preferred);

// The window a call acts on. A named `windowId` wins; otherwise the caller's own
// window and then the first window of the endpoint's profile. Returns nullptr
// when no window qualifies, which the handlers answer with `not_found`.
//
// The endpoint belongs to exactly one profile, so a token for profile A never
// reaches profile B's window - not even a regular one. `read_private` widens
// this to the endpoint's own off-the-record profile and nothing else (AC-07).
BrowserWindowInterface* ResolveWindow(Profile* profile,
                                      BrowserWindowInterface* preferred,
                                      const ControlParams& params,
                                      const ClientContext& context);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_REGISTRY_RESOLVE_H_
