// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Z8 (#84) half of EventBridge: delivery with the per-subscriber rules, and
// the window, pin, media, page-error and system sources. The class contract
// lives in event_bridge.h.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_text.h"
#include "ahoi/browser/control/handlers/event_bridge.h"
#include "ahoi/browser/session/session_bridge.h"
#include "base/power_monitor/power_monitor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

// Longest page-error text in an event; the full line stays in `page.console`.
constexpr size_t kMaxPageErrorBytes = 1000;

// The payload members that carry a page URL.
constexpr std::string_view kUrlKeys[] = {"url", "sourceUrl"};

bool Listens(const std::vector<std::string>& names, std::string_view event) {
  for (const std::string& name : names) {
    if (std::string_view(name) == event) {
      return true;
    }
  }
  return false;
}

// The payload as a subscriber without `fullUrls` receives it.
base::DictValue WithoutQueries(const base::DictValue& payload) {
  base::DictValue trimmed = payload.Clone();
  for (std::string_view key : kUrlKeys) {
    if (const std::string* url = payload.FindString(key)) {
      trimmed.Set(key, UrlWithoutQuery(GURL(*url)));
    }
  }
  // Chromium's own error lines (CORS, CSP, failed loads) quote the request URL.
  if (const std::string* message = payload.FindString("message")) {
    trimmed.Set("message",
                OneLine(TextWithoutUrlQueries(*message), kMaxPageErrorBytes));
  }
  return trimmed;
}

}  // namespace

void EventBridge::Emit(std::string_view event,
                       base::DictValue payload,
                       bool is_private) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (subscriptions_.empty()) {
    return;
  }
  // Snapshot the targets: a callback may subscribe or unsubscribe while it
  // runs, and neither may invalidate this delivery.
  struct Target {
    Callback callback;
    bool full_urls = false;
  };
  std::vector<Target> targets;
  for (const Subscription& subscription : subscriptions_) {
    if (!Listens(subscription.events, event)) {
      continue;
    }
    // A private window stays invisible to a token without `read_private`,
    // as it is in `window.list` (AC-07).
    if (is_private && !subscription.options.include_private) {
      continue;
    }
    targets.push_back({subscription.callback, subscription.options.full_urls});
  }
  if (targets.empty()) {
    return;
  }

  const Revision revision =
      revision_source_ ? revision_source_.Run() : kInitialRevision;
  auto build = [&](base::DictValue body) {
    Notification notification;
    notification.method = std::string(event);
    base::DictValue params;
    params.Set("event", std::string(event));
    params.Set("revision", revision);
    params.Set("payload", std::move(body));
    notification.params = std::move(params);
    return notification;
  };
  const Notification trimmed = build(WithoutQueries(payload));
  const Notification full = build(std::move(payload));
  for (const Target& target : targets) {
    target.callback.Run(target.full_urls ? full : trimmed);
  }
}

// --- Profile-wide sources ----------------------------------------------------

void EventBridge::StartWindowAndPowerSources() {
  if (!browser_collection_observation_.IsObserving()) {
    if (BrowserCollection* collection = GlobalBrowserCollection::GetInstance()) {
      browser_collection_observation_.Observe(collection);
    }
  }
  if (!power_observed_) {
    base::PowerMonitor::GetInstance()->AddPowerSuspendObserver(this);
    power_observed_ = true;
  }
}

void EventBridge::StopWindowAndPowerSources() {
  browser_collection_observation_.Reset();
  if (power_observed_) {
    base::PowerMonitor::GetInstance()->RemovePowerSuspendObserver(this);
    power_observed_ = false;
  }
}

std::optional<bool> EventBridge::ClassifyWindow(
    BrowserWindowInterface* browser) const {
  Profile* profile = browser ? browser->GetProfile() : nullptr;
  if (!profile || !profile_) {
    return std::nullopt;
  }
  if (profile == profile_) {
    return false;
  }
  if (profile->IsOffTheRecord() && profile->GetOriginalProfile() == profile_) {
    return true;
  }
  return std::nullopt;
}

void EventBridge::EmitWindowEvent(std::string_view event,
                                  BrowserWindowInterface* browser) {
  const std::optional<bool> is_private = ClassifyWindow(browser);
  if (!is_private) {
    return;
  }
  // The same identity `window.list` publishes: the durable SessionBridge id
  // of a tracked window, a session-scoped id otherwise (private windows).
  std::optional<base::Uuid> window_id;
  if (!*is_private && session_bridge_) {
    window_id = session_bridge_->GetWindowId(browser);
  }
  base::DictValue payload;
  payload.Set("windowId",
              window_id ? window_id->AsLowercaseString()
                        : base::StrCat({"session:",
                                        base::NumberToString(
                                            browser->GetSessionID().id())}));
  payload.Set("isPrivate", *is_private);
  Emit(event, std::move(payload), *is_private);
}

void EventBridge::OnBrowserCreated(BrowserWindowInterface* browser) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::optional<bool> is_private = ClassifyWindow(browser);
  if (!is_private) {
    return;
  }
  // A new regular window is observed from its first tab on, so its tab and
  // navigation events reach the existing subscribers.
  if (!*is_private && session_bridge_) {
    Start(browser->GetTabStripModel(), session_bridge_, browser);
  }
  EmitWindowEvent(kWindowOpened, browser);
}

void EventBridge::OnBrowserClosed(BrowserWindowInterface* browser) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  EmitWindowEvent(kWindowClosed, browser);
}

void EventBridge::OnSuspend() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Emit(kSystemSuspended, base::DictValue());
}

void EventBridge::OnResume() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  Emit(kSystemResumed, base::DictValue());
}

// --- Tab sources ---------------------------------------------------------------

void EventBridge::OnTabPinnedStateChanged(tabs::TabInterface* tab,
                                          int index) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!tab || !session_bridge_) {
    return;
  }
  // M157 no longer names the strip; the observed strip holding `tab` at
  // `index` is the one that changed.
  for (auto& [tab_strip, state] : windows_) {
    if (!tab_strip->ContainsIndex(index) ||
        tab_strip->GetTabAtIndex(index) != tab) {
      continue;
    }
    base::DictValue payload;
    AddTabIdentity(payload, tab, tab->GetContents());
    AddWindowId(payload, state);
    payload.Set("index", index);
    payload.Set("pinned", tab->IsPinned());
    Emit(kTabPinned, std::move(payload));
    return;
  }
}

void EventBridge::OnTabAudioChanged(tabs::TabHandle tab_handle,
                                    const std::optional<base::Uuid>& window_id,
                                    bool audible) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  tabs::TabInterface* tab = tab_handle.Get();
  if (!tab || !session_bridge_) {
    return;
  }
  base::DictValue payload;
  if (window_id) {
    payload.Set("windowId", window_id->AsLowercaseString());
  }
  AddTabIdentity(payload, tab, /*contents=*/nullptr);
  Emit(audible ? kMediaStarted : kMediaStopped, std::move(payload));
}

void EventBridge::OnTabPageError(tabs::TabHandle tab_handle,
                                 const std::optional<base::Uuid>& window_id,
                                 const std::u16string& message,
                                 const std::u16string& source,
                                 int line) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  tabs::TabInterface* tab = tab_handle.Get();
  if (!tab || !session_bridge_) {
    return;
  }
  base::DictValue payload;
  if (window_id) {
    payload.Set("windowId", window_id->AsLowercaseString());
  }
  AddTabIdentity(payload, tab, /*contents=*/nullptr);
  payload.Set("message",
              OneLine(base::UTF16ToUTF8(message), kMaxPageErrorBytes));
  const GURL source_url(base::UTF16ToUTF8(source));
  if (source_url.is_valid()) {
    payload.Set("sourceUrl", source_url.spec());
  }
  if (line > 0) {
    payload.Set("line", line);
  }
  Emit(kPageError, std::move(payload));
}

}  // namespace ahoi::control
