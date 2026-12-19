// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_NAVIGATION_PAGE_IDENTITY_H_
#define AHOI_BROWSER_UI_SHELL_NAVIGATION_PAGE_IDENTITY_H_

#include <string>

#include "components/security_state/core/security_state.h"

class GURL;

namespace ahoi {

// What the domain pill shows while the navigation row is hidden (#106): the
// page's registrable domain and whether its connection is secure.
struct NavigationPageIdentity {
  enum class Security {
    // Neutral pages (internal pages, about:blank, files): no symbol.
    kNone,
    // A valid HTTPS connection: a lock.
    kSecure,
    // Plain HTTP (every http:// page but localhost, whatever its security
    // level), a failed or mixed HTTPS page, or a flagged site: a warning and
    // "Nicht sicher".
    kWarning,
  };

  // eTLD+1 of a web page (IDN shown as Unicode only where the omnibox would),
  // the host where there is none (an IP address, localhost, an internal
  // page), empty where the page has no host.
  std::u16string domain;
  Security security = Security::kNone;
  bool web_page = false;

  bool operator==(const NavigationPageIdentity&) const = default;
};

// Resolves the identity from the location bar's URL and security level, so
// the pill never disagrees with the address field it stands in for.
NavigationPageIdentity ResolveNavigationPageIdentity(
    const GURL& url,
    security_state::SecurityLevel security_level);

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_SHELL_NAVIGATION_PAGE_IDENTITY_H_
