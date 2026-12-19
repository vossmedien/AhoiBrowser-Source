// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_page_identity.h"

#include <string>

#include "components/url_formatter/url_formatter.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace ahoi {

NavigationPageIdentity ResolveNavigationPageIdentity(
    const GURL& url,
    security_state::SecurityLevel security_level) {
  NavigationPageIdentity identity;
  switch (security_level) {
    case security_state::SECURE:
      identity.security = NavigationPageIdentity::Security::kSecure;
      break;
    case security_state::DANGEROUS:
    case security_state::WARNING:
      identity.security = NavigationPageIdentity::Security::kWarning;
      break;
    default:
      identity.security = NavigationPageIdentity::Security::kNone;
      break;
  }
  if (!url.is_valid() || !url.has_host()) {
    return identity;
  }
  // Plain HTTP is never neutral in the pill (user, 22 Nov): it warns "Nicht
  // sicher" on every http:// page whatever level Chromium assigns (a page
  // reached through the HTTPS-First warning, a private-network address).
  // Only localhost stays neutral, a secure context as in the address field.
  if (url.SchemeIs(url::kHttpScheme) && !net::IsLocalhost(url)) {
    identity.security = NavigationPageIdentity::Security::kWarning;
  }
  std::string domain;
  if (url.SchemeIsHTTPOrHTTPS()) {
    identity.web_page = true;
    domain = net::registry_controlled_domains::GetDomainAndRegistry(
        url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  }
  if (domain.empty()) {
    domain = std::string(url.host());
  }
  // IDNToUnicode keeps the punycode form where a Unicode label could spoof
  // another domain, as the omnibox does.
  identity.domain = url_formatter::IDNToUnicode(domain);
  return identity;
}

}  // namespace ahoi
