// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/window_actions.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/control/control_protocol.h"
#include "ahoi/browser/control/handlers/tab_actions.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/uuid.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::control::window_actions {
namespace {

// The smallest window the Ahoi layout still draws usefully: sidebar, toolbar
// and a page. The published schema already rejects sizes below 200 points;
// between those two values the window would open with no room for the page, so
// the applied bounds are clamped and reported instead of failing the call.
constexpr int kMinWindowWidth = 400;
constexpr int kMinWindowHeight = 300;

// `ReadOptionalInt` treats its bound as a floor, so this floor accepts every
// int. Coordinates are legitimately negative on a multi-display desktop.
constexpr int kAnyInt = std::numeric_limits<int>::min();

// `windowId` is required by the published contract even though the registry
// also resolves it: the registry's resolution falls back to the table's
// preferred window when the member is absent, and `window.close` must never
// close a window the caller did not name.
std::optional<ControlResult> ReadWindowId(const ControlParams& params) {
  std::string window_id;
  return tab_actions::ReadRequiredString(params, "windowId", &window_id);
}

// A required integer at or above `minimum`. The shared readers only know
// optional members, so the absence becomes invalid_params here.
std::optional<ControlResult> ReadRequiredInt(const ControlParams& params,
                                             std::string_view key,
                                             int minimum,
                                             int* value) {
  std::optional<int> number;
  if (auto error =
          tab_actions::ReadOptionalInt(params, key, minimum, &number)) {
    return error;
  }
  if (!number) {
    return tab_actions::InvalidParams(base::StrCat({key, " is required"}));
  }
  *value = *number;
  return std::nullopt;
}

ControlResult UnknownWindow() {
  return tab_actions::Fail(ErrorCode::kNotFound, "unknown windowId");
}

// The bridge of the window's own profile. Null for an off-the-record window:
// SessionBridgeFactory serves the original profile only, so an incognito
// window keeps a session-scoped id instead of borrowing the regular profile's
// bookkeeping.
SessionBridge* BridgeForWindow(BrowserWindowInterface* window) {
  if (!window) {
    return nullptr;
  }
  return SessionBridgeFactory::GetForProfile(window->GetProfile());
}

// The window identity `window.list` publishes: the bridge's durable window UUID
// for a tracked window, a session-scoped fallback otherwise
// (read_actions.cc, WindowIdForBrowser). Both sides derive it per call from the
// same authorities; a second, different derivation here would split the
// protocol's identity.
std::string WindowIdForWindow(BrowserWindowInterface* window,
                              SessionBridge* bridge) {
  if (bridge) {
    if (const std::optional<base::Uuid> window_id =
            bridge->GetWindowId(window)) {
      return window_id->AsLowercaseString();
    }
  }
  return base::StrCat(
      {"session:", base::NumberToString(window->GetSessionID().id())});
}

// Windows that are open right now. A window already in its close sequence is
// gone for the caller's purpose, so it is not counted.
size_t CountOpenWindows() {
  size_t count = 0;
  GlobalBrowserCollection* collection = GlobalBrowserCollection::GetInstance();
  if (!collection) {
    return 0;
  }
  collection->ForEach(
      [&count](BrowserWindowInterface* browser) {
        if (browser && !browser->IsDeleteScheduled()) {
          ++count;
        }
        return true;
      },
      BrowserCollection::Order::kCreation);
  return count;
}

base::DictValue BoundsToDict(const gfx::Rect& bounds) {
  base::DictValue value;
  value.Set("x", bounds.x());
  value.Set("y", bounds.y());
  value.Set("width", bounds.width());
  value.Set("height", bounds.height());
  return value;
}

}  // namespace

ControlResult CreateWindow(Profile* profile,
                           SessionBridge* bridge,
                           WorkspaceService* workspace_service,
                           const ControlParams& params) {
  bool incognito = false;
  std::optional<base::Uuid> workspace_id;
  if (auto error = tab_actions::ReadOptionalBool(params, "incognito", false,
                                                 &incognito)) {
    return std::move(*error);
  }
  if (auto error =
          tab_actions::ReadOptionalUuid(params, "workspaceId", &workspace_id)) {
    return std::move(*error);
  }
  if (!profile) {
    return tab_actions::Fail(ErrorCode::kInternal, "no profile");
  }

  // The destination is validated before the window exists: a rejected
  // workspaceId must not leave an extra empty window behind.
  if (workspace_id) {
    // Workspaces belong to the regular profile, and `workspace.list` reports an
    // empty list for an incognito window, so this pair cannot be honoured.
    if (incognito) {
      return tab_actions::InvalidParams(
          "workspaceId is not available for an incognito window");
    }
    if (auto error = tab_actions::RequireReadyBridge(bridge)) {
      return std::move(*error);
    }
    if (!tab_actions::FindWorkspace(workspace_service, *workspace_id)) {
      return tab_actions::Fail(ErrorCode::kNotFound, "unknown workspaceId");
    }
  }

  // The product's own window path: chrome::NewIncognitoWindow is
  // NewEmptyWindow(GetPrimaryOTRProfile()), and OpenEmptyWindow is that same
  // normal-window creation with the created window handed back. No second
  // window type and no second profile is invented here.
  Profile* target =
      incognito ? profile->GetPrimaryOTRProfile(/*create_if_needed=*/true)
                : profile;
  if (!target) {
    return tab_actions::Fail(ErrorCode::kInternal,
                             "the incognito profile is not available");
  }
  if (GetBrowserWindowCreationStatusForProfile(*target) !=
      BrowserWindowInterface::CreationStatus::kOk) {
    return tab_actions::Fail(ErrorCode::kNotAllowed,
                             "the browser cannot open a window now");
  }

  // A control call is not a session start: the window opens empty instead of
  // replaying startup URLs or a restored session.
  BrowserWindowInterface* window =
      chrome::OpenEmptyWindow(target, /*should_trigger_session_restore=*/false);
  if (!window) {
    return tab_actions::Fail(ErrorCode::kInternal,
                             "the window was not created");
  }

  if (workspace_id && !bridge->SetActiveWorkspaceForWindow(
                          window, *workspace_id,
                          WorkspaceActivationSource::kDataReconciliation)) {
    // The caller asked for a window in a workspace it cannot get. Take the
    // fresh window back so the failed call leaves no state behind.
    if (ui::BaseWindow* created = window->GetWindow()) {
      created->Close();
    }
    return tab_actions::Fail(ErrorCode::kConflict,
                             "the workspace did not switch");
  }
  return tab_actions::OkWith(
      "windowId", WindowIdForWindow(window, BridgeForWindow(window)));
}

ControlResult CloseWindow(BrowserWindowInterface* window,
                          const ControlParams& params) {
  if (auto error = ReadWindowId(params)) {
    return std::move(*error);
  }
  if (!window) {
    return UnknownWindow();
  }
  ui::BaseWindow* native = window->GetWindow();
  if (!native) {
    return tab_actions::Fail(ErrorCode::kUnsupported,
                             "the window has no native window");
  }
  // Closing the only window would end the process where the browser quits with
  // its last window. Quitting stays an explicit `app.quit`.
  if (CountOpenWindows() <= 1) {
    return tab_actions::Fail(
        ErrorCode::kNotAllowed,
        "the last window cannot be closed through the control surface; use "
        "app.quit");
  }
  // The same call chrome::CloseWindow makes. The OS close is asynchronous, so
  // the response is written while the window is still there.
  native->Close();
  return tab_actions::Ok();
}

ControlResult FocusWindow(BrowserWindowInterface* window,
                          const ControlParams& params) {
  if (auto error = ReadWindowId(params)) {
    return std::move(*error);
  }
  if (!window) {
    return UnknownWindow();
  }
  ui::BaseWindow* native = window->GetWindow();
  if (!native) {
    return tab_actions::Fail(ErrorCode::kUnsupported,
                             "the window has no native window");
  }
  // Activate() also restores a minimized window, which is what "focus" means
  // for a caller that cannot see the screen.
  native->Activate();
  return tab_actions::Ok();
}

ControlResult SetWindowBounds(BrowserWindowInterface* window,
                              const ControlParams& params) {
  if (auto error = ReadWindowId(params)) {
    return std::move(*error);
  }
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  if (auto error = ReadRequiredInt(params, "x", kAnyInt, &x)) {
    return std::move(*error);
  }
  if (auto error = ReadRequiredInt(params, "y", kAnyInt, &y)) {
    return std::move(*error);
  }
  // The schema's own floor; the usable minimum is applied below.
  if (auto error = ReadRequiredInt(params, "width", 200, &width)) {
    return std::move(*error);
  }
  if (auto error = ReadRequiredInt(params, "height", 200, &height)) {
    return std::move(*error);
  }
  if (!window) {
    return UnknownWindow();
  }
  ui::BaseWindow* native = window->GetWindow();
  if (!native) {
    return tab_actions::Fail(ErrorCode::kUnsupported,
                             "the window has no native window");
  }
  // A zoomed or minimized window ignores a new frame on macOS, so the applied
  // bounds would silently differ from the request without this restore.
  if (native->IsMaximized() || native->IsMinimized()) {
    native->Restore();
  }
  native->SetBounds(gfx::Rect(x, y, std::max(width, kMinWindowWidth),
                              std::max(height, kMinWindowHeight)));

  // Report what the platform applied: the OS may clamp the frame to the
  // visible screen, and the caller must not believe its own request instead.
  base::DictValue value;
  value.Set("ok", true);
  value.Set("bounds", BoundsToDict(native->GetBounds()));
  return ControlResult::Success(std::move(value));
}

ControlResult ActivateApp() {
  GlobalBrowserCollection* collection = GlobalBrowserCollection::GetInstance();
  if (!collection) {
    return tab_actions::Fail(ErrorCode::kNotFound, "no browser window is open");
  }
  // The documented way to name the most recently active window, so the product
  // comes forward without the caller naming a window.
  BrowserWindowInterface* window = collection->GetLastActiveBrowser();
  if (!window || window->IsDeleteScheduled()) {
    // Every window is mid-close or the activation history is empty; any open
    // window still puts the product in front.
    window = nullptr;
    collection->ForEach(
        [&window](BrowserWindowInterface* browser) {
          if (browser && !browser->IsDeleteScheduled() &&
              browser->GetWindow()) {
            window = browser;
            return false;
          }
          return true;
        },
        BrowserCollection::Order::kCreation);
  }
  ui::BaseWindow* native = window ? window->GetWindow() : nullptr;
  if (!native) {
    return tab_actions::Fail(ErrorCode::kNotFound, "no browser window is open");
  }
  native->Activate();
  return tab_actions::Ok();
}

ControlResult QuitApp(const ControlParams& params) {
  if (auto error = tab_actions::ReadConfirm(params)) {
    return std::move(*error);
  }
  // The dispatcher writes the response after this handler returns, so the exit
  // must start on a later task: chrome::AttemptExit closes every browser and
  // can run a beforeunload or download prompt, which must not run inside a
  // handler.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&chrome::AttemptExit));
  return tab_actions::Ok();
}

ControlResult StopTab(SessionBridge* bridge, const ControlParams& params) {
  std::string tab_id;
  if (auto error = tab_actions::ReadRequiredString(params, "tabId", &tab_id)) {
    return std::move(*error);
  }
  if (auto error = tab_actions::RequireBridge(bridge)) {
    return std::move(*error);
  }
  tabs::TabInterface* tab = tab_actions::ResolveTab(bridge, tab_id);
  if (!tab) {
    return tab_actions::Fail(ErrorCode::kNotFound, "unknown tabId");
  }
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return tab_actions::Fail(ErrorCode::kConflict, "the tab has no contents");
  }
  // The call chrome::Stop makes for the active tab. It is a no-op without a
  // pending load, so a retry stays harmless.
  contents->Stop();
  return tab_actions::Ok();
}

}  // namespace ahoi::control::window_actions
