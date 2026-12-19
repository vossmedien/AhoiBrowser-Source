// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_page_identity.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {
namespace {

using Security = NavigationPageIdentity::Security;

TEST(NavigationPageIdentityTest, ShowsTheRegistrableDomainWithItsLock) {
  const NavigationPageIdentity identity = ResolveNavigationPageIdentity(
      GURL("https://kunden.hafen.ahoi.dev/a?b"), security_state::SECURE);
  EXPECT_TRUE(identity.web_page);
  EXPECT_FALSE(ResolveNavigationPageIdentity(GURL("chrome://settings/"),
                                             security_state::NONE).web_page);
  EXPECT_EQ(identity.domain, u"ahoi.dev");
  EXPECT_EQ(identity.security, Security::kSecure);
}

TEST(NavigationPageIdentityTest, KeepsMultiPartPublicSuffixes) {
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("https://www.bbc.co.uk/"),
                                          security_state::SECURE)
                .domain,
            u"bbc.co.uk");
}

TEST(NavigationPageIdentityTest, WarnsForInsecureAndDangerousPages) {
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://example.com/"),
                                          security_state::WARNING)
                .security,
            Security::kWarning);
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("https://example.com/"),
                                          security_state::DANGEROUS)
                .security,
            Security::kWarning);
}

// Every http:// page but localhost warns, even where Chromium rates it
// neutral (user decision of 22 Nov).
TEST(NavigationPageIdentityTest, PlainHttpAlwaysWarnsButLocalhost) {
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://192.0.2.1:8080/"),
                                          security_state::NONE)
                .security,
            Security::kWarning);
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://example.com/"),
                                          security_state::NONE)
                .security,
            Security::kWarning);
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://localhost:8080/"),
                                          security_state::NONE)
                .security,
            Security::kNone);
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://127.0.0.1/"),
                                          security_state::NONE)
                .security,
            Security::kNone);
}

TEST(NavigationPageIdentityTest, FallsBackToTheHost) {
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://192.0.2.1/"),
                                          security_state::WARNING)
                .domain,
            u"192.0.2.1");
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("http://localhost:8080/"),
                                          security_state::NONE)
                .domain,
            u"localhost");
  const NavigationPageIdentity internal = ResolveNavigationPageIdentity(
      GURL("chrome://settings/"), security_state::NONE);
  EXPECT_EQ(internal.domain, u"settings");
  EXPECT_EQ(internal.security, Security::kNone);
}

TEST(NavigationPageIdentityTest, ShowsNothingWithoutAHost) {
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("about:blank"),
                                          security_state::NONE),
            NavigationPageIdentity());
  EXPECT_EQ(
      ResolveNavigationPageIdentity(GURL(), security_state::NONE).domain,
      u"");
}

TEST(NavigationPageIdentityTest, ShowsUnicodeOnlyWhereItCannotSpoof) {
  // A plain German IDN is shown as the omnibox shows it.
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("https://www.bücher.de/"),
                                          security_state::SECURE)
                .domain,
            u"bücher.de");
  // A Cyrillic look-alike of a Latin domain stays punycode.
  EXPECT_EQ(ResolveNavigationPageIdentity(GURL("https://xn--80ak6aa92e.com/"),
                                          security_state::SECURE)
                .domain,
            u"xn--80ak6aa92e.com");
}

}  // namespace
}  // namespace ahoi
