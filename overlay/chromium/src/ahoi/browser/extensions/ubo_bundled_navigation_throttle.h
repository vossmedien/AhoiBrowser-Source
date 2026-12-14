// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_NAVIGATION_THROTTLE_H_
#define AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_NAVIGATION_THROTTLE_H_

#include "ahoi/browser/extensions/ubo_service.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "content/public/browser/navigation_throttle.h"

namespace content {
class NavigationThrottleRegistry;
}  // namespace content

namespace ahoi::extensions {

// Closes the start race of the bundled preinstall (V2, AK2): while a
// profile's bundled uBO copy is still being verified and installed, a web
// navigation of that profile (also in its private windows) waits until uBO is
// installed, enabled and authorized. uBO loads its filter lists after that, so
// this narrows the window but cannot prove a filtered first page. A failed
// install or a slow one (`kMaxWait`) lets the navigation go on; it never
// blocks browsing.
class UboBundledNavigationThrottle final : public content::NavigationThrottle,
                                           public UboService::Observer {
 public:
  static constexpr base::TimeDelta kMaxWait = base::Seconds(10);

  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry);

  UboBundledNavigationThrottle(content::NavigationThrottleRegistry& registry,
                               UboService* service);
  UboBundledNavigationThrottle(const UboBundledNavigationThrottle&) = delete;
  UboBundledNavigationThrottle& operator=(const UboBundledNavigationThrottle&) =
      delete;
  ~UboBundledNavigationThrottle() override;

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  const char* GetNameForLogging() override;

  // UboService::Observer:
  void OnUboServiceStatusChanged(const UboServiceStatus& status) override;
  void OnUboServiceShuttingDown(UboService* service) override;

 private:
  void ResumeOnce();

  base::WeakPtr<UboService> service_;
  bool deferred_ = false;
  base::OneShotTimer timeout_;
  base::ScopedObservation<UboService, UboService::Observer> observation_{this};
};

}  // namespace ahoi::extensions

#endif  // AHOI_BROWSER_EXTENSIONS_UBO_BUNDLED_NAVIGATION_THROTTLE_H_
