// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/extensions/ubo_bundled_navigation_throttle.h"

#include <memory>

#include "ahoi/browser/extensions/ubo_service_factory.h"
#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace ahoi::extensions {

// static
void UboBundledNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  content::WebContents* contents = handle.GetWebContents();
  if (!contents || !handle.IsInPrimaryMainFrame() ||
      !handle.GetURL().SchemeIsHTTPOrHTTPS()) {
    return;
  }
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  // A private window of the profile waits for the same install: the bundled
  // copy is allowed there (V2).
  UboService* service =
      profile ? UboServiceFactory::GetForProfile(profile->GetOriginalProfile())
              : nullptr;
  if (!service || !service->IsBundledInstallPending()) {
    return;
  }
  registry.AddThrottle(
      std::make_unique<UboBundledNavigationThrottle>(registry, service));
}

UboBundledNavigationThrottle::UboBundledNavigationThrottle(
    content::NavigationThrottleRegistry& registry,
    UboService* service)
    : content::NavigationThrottle(registry),
      service_(service ? service->GetWeakPtr() : nullptr) {}

UboBundledNavigationThrottle::~UboBundledNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
UboBundledNavigationThrottle::WillStartRequest() {
  if (!service_ || !service_->IsBundledInstallPending()) {
    return PROCEED;
  }
  deferred_ = true;
  observation_.Observe(service_.get());
  timeout_.Start(FROM_HERE, kMaxWait,
                 base::BindOnce(&UboBundledNavigationThrottle::ResumeOnce,
                                base::Unretained(this)));
  return DEFER;
}

const char* UboBundledNavigationThrottle::GetNameForLogging() {
  return "AhoiUboBundledNavigationThrottle";
}

void UboBundledNavigationThrottle::OnUboServiceStatusChanged(
    const UboServiceStatus& status) {
  if (!service_ || !service_->IsBundledInstallPending()) {
    ResumeOnce();
  }
}

void UboBundledNavigationThrottle::OnUboServiceShuttingDown(
    UboService* service) {
  observation_.Reset();
  service_.reset();
  ResumeOnce();
}

void UboBundledNavigationThrottle::ResumeOnce() {
  if (!deferred_) {
    return;
  }
  deferred_ = false;
  timeout_.Stop();
  observation_.Reset();
  // Resume() may delete this throttle; nothing runs after it.
  Resume();
}

}  // namespace ahoi::extensions
