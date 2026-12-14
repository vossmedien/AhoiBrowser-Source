// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/media_handoff/media_handoff.h"

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"

namespace ahoi::media_handoff {
namespace {

std::optional<GURL> ActivePageURL(BrowserWindowInterface* browser) {
  content::WebContents* contents =
      browser && browser->GetTabStripModel()
          ? browser->GetTabStripModel()->GetActiveWebContents()
          : nullptr;
  return contents ? SanitizePageURL(contents->GetVisibleURL()) : std::nullopt;
}

}  // namespace

bool CanOpenActivePageInBrowser(BrowserWindowInterface* browser) {
  return browser && browser->GetProfile() && browser->GetWindow() &&
         ActivePageURL(browser).has_value();
}

bool OpenActivePageInBrowser(BrowserWindowInterface* browser) {
  if (!CanOpenActivePageInBrowser(browser)) {
    return false;
  }
  const std::optional<GURL> url = ActivePageURL(browser);
  return url && ShowBrowserChooser(browser->GetWindow()->GetNativeWindow(), *url,
                                   browser->GetProfile()->IsOffTheRecord());
}

}  // namespace ahoi::media_handoff
