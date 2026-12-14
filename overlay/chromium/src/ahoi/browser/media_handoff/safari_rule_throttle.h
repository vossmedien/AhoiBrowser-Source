// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_SAFARI_RULE_THROTTLE_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_SAFARI_RULE_THROTTLE_H_

#include "content/public/browser/navigation_throttle.h"

namespace content {
class NavigationThrottleRegistry;
}  // namespace content

namespace ahoi::media_handoff {

// "Immer für diese Website" (ADR 0014): a main-frame navigation to a site with
// a Safari rule opens Safari and is cancelled before its request, so Ahoi never
// loads the page. Covers typed addresses, links and external opens. Only
// browser-initiated navigations and those with a user gesture qualify, so a
// page cannot open Safari by script; restores, reloads and back/forward stay in
// Ahoi, and so do app, popup and other non-tab windows. Private windows never auto-open; they
// show the notice, which warns first (MediaHandoffNotice).
class SafariRuleNavigationThrottle final : public content::NavigationThrottle {
 public:
  // Also attaches MediaHandoffNotice to every tab with a main-frame navigation.
  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry);

  // `prerender`: the navigation loads a prerendered page; a rule site is then
  // only cancelled, so its activation falls back to a regular navigation that
  // this throttle hands off.
  SafariRuleNavigationThrottle(content::NavigationThrottleRegistry& registry,
                               bool prerender);
  SafariRuleNavigationThrottle(const SafariRuleNavigationThrottle&) = delete;
  SafariRuleNavigationThrottle& operator=(const SafariRuleNavigationThrottle&) =
      delete;
  ~SafariRuleNavigationThrottle() override;

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult Check();

  const bool prerender_;
  // The tab was newly created and blank when the navigation started (a new
  // tab for an external open), so it may be closed; restored or cloned tabs
  // never are.
  bool fresh_tab_ = false;
};

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_SAFARI_RULE_THROTTLE_H_
