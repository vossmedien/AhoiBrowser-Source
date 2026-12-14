// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/safari_rule_throttle.h"

#include <memory>
#include <string>

#include "ahoi/browser/media_handoff/media_handoff.h"
#include "ahoi/browser/media_handoff/media_handoff_notice.h"
#include "ahoi/browser/media_handoff/media_handoff_prefs.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"

namespace ahoi::media_handoff {
namespace {

// Normal tabbed windows only; a tab not yet in a window (a new tab for an
// external open) qualifies.
bool IsInNonTabWindow(content::WebContents* contents) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  return window && window->GetType() != BrowserWindowInterface::TYPE_NORMAL;
}

// A tab that only existed for this navigation (an external link, a new tab
// with the typed address) is closed, unless it is its window's only tab.
void CloseEmptyTab(base::WeakPtr<content::WebContents> contents) {
  if (!contents || !contents->GetController().IsInitialBlankNavigation()) {
    return;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(
      contents.get());
  BrowserWindowInterface* window =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (window && window->GetTabStripModel() &&
      window->GetTabStripModel()->count() > 1) {
    tab->Close();
  }
}

}  // namespace

void SafariRuleNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  content::WebContents* const contents = handle.GetWebContents();
  if (!contents) {
    return;
  }
  const bool prerender = handle.IsInPrerenderedMainFrame();
  if (!prerender && !handle.IsInPrimaryMainFrame()) {
    return;
  }
  if (!prerender) {
    MediaHandoffNotice::CreateForWebContents(contents);
  }
  if (contents->GetBrowserContext()->IsOffTheRecord()) {
    return;
  }
  registry.AddThrottle(
      std::make_unique<SafariRuleNavigationThrottle>(registry, prerender));
}

SafariRuleNavigationThrottle::SafariRuleNavigationThrottle(
    content::NavigationThrottleRegistry& registry,
    bool prerender)
    : content::NavigationThrottle(registry), prerender_(prerender) {
  content::WebContents* const contents =
      registry.GetNavigationHandle().GetWebContents();
  fresh_tab_ =
      contents && contents->GetController().IsInitialBlankNavigation();
}

SafariRuleNavigationThrottle::~SafariRuleNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
SafariRuleNavigationThrottle::WillStartRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
SafariRuleNavigationThrottle::WillRedirectRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
SafariRuleNavigationThrottle::Check() {
  content::NavigationHandle* const handle = navigation_handle();
  content::WebContents* const contents = handle->GetWebContents();
  if (!prerender_ &&
      (handle->IsPost() ||
       (handle->IsRendererInitiated() && !handle->HasUserGesture()) ||
       handle->GetRestoreType() == content::RestoreType::kRestored ||
       handle->GetReloadType() != content::ReloadType::NONE ||
       (handle->GetPageTransition() & ui::PAGE_TRANSITION_FORWARD_BACK) ||
       IsInNonTabWindow(contents))) {
    return PROCEED;
  }
  Profile* const profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  const PrefService* const prefs = profile ? profile->GetPrefs() : nullptr;
  const std::string site = SiteForURL(handle->GetURL());
  if (!prefs || !prefs->FindPreference(kSafariSitesPref) ||
      !HasSite(*prefs, kSafariSitesPref, site)) {
    return PROCEED;
  }
  if (prerender_) {
    return CANCEL;
  }
  if (!OpenInSafari(handle->GetURL())) {
    return PROCEED;
  }
  if (fresh_tab_) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CloseEmptyTab, contents->GetWeakPtr()));
  }
  return CANCEL_AND_IGNORE;
}

const char* SafariRuleNavigationThrottle::GetNameForLogging() {
  return "AhoiSafariRuleNavigationThrottle";
}

}  // namespace ahoi::media_handoff
