// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_ACTIONS_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_ACTIONS_H_

#include "ahoi/browser/control/control_types.h"

class BrowserWindowInterface;
class Profile;

namespace ahoi {

class SessionBridge;
class WorkspaceService;

// The window and application lifecycle mutations of the control surface
// (schemas/control-tools.json): `window.create`, `window.close`,
// `window.focus`, `window.set_bounds`, `app.activate`, `app.quit` and
// `tab.stop`.
//
// Every function drives the primitive the UI itself drives — chrome's own
// empty-window creation, ui::BaseWindow for geometry and focus,
// chrome::AttemptExit for the clean shutdown, WebContents::Stop() for the
// interrupted load — and keeps no state of its own. BrowserWindowInterface,
// GlobalBrowserCollection, SessionBridge/WorkspaceService and TabStripModel
// stay the only authorities, so a call here is observable through
// `window.list`/`tab.list` with no second bookkeeping.
//
// The window a `window.*` call acts on is resolved by the registry from the
// published `windowId` and passed in. Each handler still validates the member
// itself: the registry's resolution falls back to the table's preferred window
// when `windowId` is absent, and a destructive tool must never act on a window
// the caller did not name.
//
// Signatures are shaped for the registry's adapters, which bind the profile and
// the services and pass the resolved window:
//   (BrowserWindowInterface*, const ControlParams&)  close/focus/set_bounds
//   (SessionBridge*, const ControlParams&)           tab.stop
//   (Profile*, SessionBridge*, WorkspaceService*, const ControlParams&)
//                                                    window.create
//   ()  /  (const ControlParams&)                    app.activate / app.quit
//
// Scope is not decided here: the handlers carry no ClientContext. The registry
// owns it, including the still-open contract question of whether
// `window.create` with `incognito: true` needs `read_private`
// (docs/CONTROL.md, contract gap 14).
namespace control::window_actions {

// `window.create`: a new normal window, or an incognito one when `incognito` is
// true, optionally switched to `workspaceId`. Returns the created window's
// published id. A rejected `workspaceId` is answered before the window exists
// and a refused workspace switch closes the fresh window again, so a failed
// call leaves no extra window behind.
ControlResult CreateWindow(Profile* profile,
                           SessionBridge* bridge,
                           WorkspaceService* workspace_service,
                           const ControlParams& params);

// `window.close`: closes exactly the named window. The last remaining window is
// refused with `not_allowed`, because on platforms where the browser quits with
// its last window that would be an implicit `app.quit`.
ControlResult CloseWindow(BrowserWindowInterface* window,
                          const ControlParams& params);

// `window.focus`: raises the named window (restoring it from minimized).
ControlResult FocusWindow(BrowserWindowInterface* window,
                          const ControlParams& params);

// `window.set_bounds`: position and size in screen points. Sizes below the
// layout's usable minimum are clamped, and the applied bounds are returned
// because the platform may clamp further to the visible screen.
ControlResult SetWindowBounds(BrowserWindowInterface* window,
                              const ControlParams& params);

// `app.activate`: raises the most recently active browser window, which is what
// brings the product to the front on every platform the product ships on.
ControlResult ActivateApp();

// `app.quit`: the clean shutdown, gated by `confirm: true`. The exit starts on
// a later task so the caller receives its response first; a `beforeunload` or
// download prompt can still cancel it, so the result reports the request, not a
// finished exit.
ControlResult QuitApp(const ControlParams& params);

// `tab.stop`: stops the load in the named tab. A tab without a pending load is
// already stopped, so a retry is harmless and still answers `ok`.
ControlResult StopTab(SessionBridge* bridge, const ControlParams& params);

}  // namespace control::window_actions
}  // namespace ahoi

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_WINDOW_ACTIONS_H_
