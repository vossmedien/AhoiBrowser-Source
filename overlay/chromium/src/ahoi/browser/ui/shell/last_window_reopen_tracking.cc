// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/last_window_reopen_tracking.h"

#include <utility>

#include "ahoi/browser/ui/shell/last_window_reopen.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"

namespace ahoi::last_window {
namespace {

// Regular, on-the-record normal windows only: incognito and app windows have
// no Ahoi pages to keep, and their Profile path would alias the regular one.
bool IsTrackedWindow(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile() && !browser->GetProfile()->IsOffTheRecord();
}

class ReopenTracking final : public BrowserCollectionObserver {
 public:
  explicit ReopenTracking(
      base::RepeatingCallback<std::optional<int32_t>(BrowserWindowInterface*)>
          restore_entry_id)
      : restore_entry_id_(std::move(restore_entry_id)) {
    observation_.Observe(GlobalBrowserCollection::GetInstance());
  }
  ReopenTracking(const ReopenTracking&) = delete;
  ReopenTracking& operator=(const ReopenTracking&) = delete;
  ~ReopenTracking() override = default;

  std::optional<int32_t> Consume(Profile* profile) {
    if (!profile || profile->IsOffTheRecord()) {
      return std::nullopt;
    }
    return tracker_.ConsumeRestoreOnReopen(profile->GetPath());
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    if (IsTrackedWindow(browser)) {
      tracker_.OnWindowOpened(browser->GetProfile()->GetPath());
    }
  }

  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    if (!IsTrackedWindow(browser)) {
      return;
    }
    Profile* const profile = browser->GetProfile();
    bool other_window_open = false;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* other) {
          if (other != browser && IsTrackedWindow(other) &&
              other->GetProfile() == profile && !other->IsDeleteScheduled()) {
            other_window_open = true;
            return false;
          }
          return true;
        });
    const bool quitting = browser_shutdown::IsTryingToQuit() ||
                          browser_shutdown::HasShutdownStarted();
    std::optional<int32_t> entry_id;
    if (!quitting && !other_window_open && restore_entry_id_) {
      entry_id = restore_entry_id_.Run(browser);
    }
    tracker_.OnWindowClosed(profile->GetPath(),
                            /*was_last_window=*/!other_window_open, entry_id,
                            quitting);
  }

 private:
  base::RepeatingCallback<std::optional<int32_t>(BrowserWindowInterface*)>
      restore_entry_id_;
  ReopenTracker tracker_;
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      observation_{this};
};

ReopenTracking*& Instance() {
  static ReopenTracking* instance = nullptr;
  return instance;
}

}  // namespace

void InstallReopenTracking(
    base::RepeatingCallback<std::optional<int32_t>(BrowserWindowInterface*)>
        restore_entry_id) {
  if (Instance() || !GlobalBrowserCollection::GetInstance()) {
    return;
  }
  // Lives for the rest of the process, like the app controller that installs
  // it; the browser collection outlives every window it reports.
  Instance() = new ReopenTracking(std::move(restore_entry_id));
}

std::optional<int32_t> ConsumeRestoreOnReopen(Profile* profile) {
  return Instance() ? Instance()->Consume(profile) : std::nullopt;
}

}  // namespace ahoi::last_window
