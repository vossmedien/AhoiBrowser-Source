// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "services/network/ahoi_google_request_policy.h"

#include <string>

#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_util.h"

namespace ahoi {
namespace {

using network::mojom::RequestDestination;
using network::mojom::RequestMode;

// Purposes the tests use. kNoPurpose stands for any annotation outside the
// exception table.
constexpr int32_t kNoPurpose = 0;
constexpr int32_t kUpdateClient =
    net::internal::ComputeAnnotationHash("update_client");
constexpr int32_t kSafeBrowsingUpdate =
    net::internal::ComputeAnnotationHash("safe_browsing_v4_update");
constexpr int32_t kCrxFetcher =
    net::internal::ComputeAnnotationHash("extension_crx_fetcher");
constexpr int32_t kSpellcheck =
    net::internal::ComputeAnnotationHash("spellcheck_hunspell_dictionary");
constexpr int32_t kCableClient =
    net::internal::ComputeAnnotationHash("cablev2_websocket_from_client");

// Each service that must keep working, with the annotation id its upstream
// caller really sends at the pinned milestone (not derived from the policy
// table). Download protection completes its partial annotation with
// BranchedCompleteNetworkTrafficAnnotation, which sends the completing id.
struct UpstreamCaller {
  const char* url;
  int32_t purpose;
};

const UpstreamCaller kUpstreamCallers[] = {
    // components/update_client/net/network_impl.cc
    {"https://update.googleapis.com/service/update2/json", kUpdateClient},
    {"https://edgedl.me.gvt1.com/edgedl/release2/chrome_component/x.crx3",
     kUpdateClient},
    {"http://redirector.gvt1.com/edgedl/release2/chrome_component/x.crx3",
     kUpdateClient},
    {"https://clients2.google.com/service/update2/json", kUpdateClient},
    // extensions/browser/updater/extension_downloader.cc
    {"https://clients2.google.com/service/update2/crx?x=id%3Dabc",
     net::internal::ComputeAnnotationHash("extension_manifest_fetcher")},
    {"https://clients2.googleusercontent.com/crx/blobs/AbC/x.crx",
     kCrxFetcher},
    // components/safe_browsing/core/browser/db/v4_*, v5_*
    {"https://safebrowsing.googleapis.com/v4/threatListUpdates:fetch",
     kSafeBrowsingUpdate},
    {"https://safebrowsing.googleapis.com/v5/hashes:search",
     net::internal::ComputeAnnotationHash("safe_browsing_v5_get_hash")},
    // components/safe_browsing/core/browser/ping_manager.cc
    {"https://safebrowsing.google.com/safebrowsing/clientreport/malware",
     net::internal::ComputeAnnotationHash("safe_browsing_extended_reporting")},
    // chrome/browser/safe_browsing/download_protection/
    // download_protection_delegate_desktop.cc
    {"https://sb-ssl.google.com/safebrowsing/clientreport/download",
     net::internal::ComputeAnnotationHash("client_download_request_desktop")},
    // components/safe_browsing/core/browser/password_protection/
    // password_protection_request.cc
    {"https://sb-ssl.google.com/safebrowsing/clientreport/login",
     net::internal::ComputeAnnotationHash("password_protection_request")},
    // chrome/browser/spellchecker/spellcheck_hunspell_dictionary.cc
    {"https://redirector.gvt1.com/edgedl/chrome/dict/en-us-10-1.bdic",
     kSpellcheck},
};

network::ResourceRequest BrowserRequest(const char* url) {
  network::ResourceRequest request;
  request.url = GURL(url);
  request.mode = RequestMode::kNoCors;
  request.destination = RequestDestination::kEmpty;
  return request;
}

network::ResourceRequest Navigation(const char* url) {
  network::ResourceRequest request = BrowserRequest(url);
  request.mode = RequestMode::kNavigate;
  request.destination = RequestDestination::kDocument;
  request.is_outermost_main_frame = true;
  return request;
}

}  // namespace

// Review rounds five and six: the initiator rule is proven on real origins, not
// only on the scheme helper. This test runs first because it owns the scheme
// registry; devtools:// is browser UI, not user page traffic.
TEST(AhoiGoogleRequestPolicyTest, RealOriginsDecideWhetherTrafficIsUserTraffic) {
  url::ScopedSchemeRegistryForTests registry;
  url::AddStandardScheme("chrome", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("chrome-untrusted", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("chrome-extension", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("devtools", url::SCHEME_WITH_HOST);

  const url::Origin webui = url::Origin::Create(GURL("chrome://new-tab-page/"));
  ASSERT_FALSE(webui.opaque());
  network::ResourceRequest webui_request = BrowserRequest("https://www.google.com/x");
  webui_request.request_initiator = webui;
  EXPECT_TRUE(ShouldBlockBrowserRequest(webui_request, kNoPurpose))
      << "a chrome:// page must be judged against the exception table";

  const url::Origin untrusted =
      url::Origin::Create(GURL("chrome-untrusted://new-tab-page/"));
  ASSERT_FALSE(untrusted.opaque());
  network::ResourceRequest untrusted_request = BrowserRequest("https://www.google.com/x");
  untrusted_request.request_initiator = untrusted;
  EXPECT_TRUE(ShouldBlockBrowserRequest(untrusted_request, kNoPurpose));

  const url::Origin devtools = url::Origin::Create(
      GURL("devtools://devtools/bundled/inspector.html"));
  ASSERT_FALSE(devtools.opaque());
  network::ResourceRequest devtools_request =
      BrowserRequest("https://www.google.com/x");
  devtools_request.request_initiator = devtools;
  EXPECT_TRUE(ShouldBlockBrowserRequest(devtools_request, kNoPurpose))
      << "DevTools is browser UI, not a web page the user opened";

  const url::Origin extension =
      url::Origin::Create(GURL("chrome-extension://abcdefghijklmnop/"));
  ASSERT_FALSE(extension.opaque());
  network::ResourceRequest extension_request =
      BrowserRequest("https://www.google.com/x");
  extension_request.request_initiator = extension;
  EXPECT_FALSE(ShouldBlockBrowserRequest(extension_request, kNoPurpose))
      << "a user-installed extension may reach the sites it was granted";

  network::ResourceRequest page = BrowserRequest("https://www.google.com/x");
  page.request_initiator = url::Origin::Create(GURL("https://example.com"));
  EXPECT_FALSE(ShouldBlockBrowserRequest(page, kNoPurpose));
}

// Review item 1: a user-typed URL, reload and history navigation must work.
TEST(AhoiGoogleRequestPolicyTest, NavigationsAreNeverBlocked) {
  for (const char* url :
       {"https://www.google.com/", "https://www.google.com/search?q=ahoi",
        "https://google.de/", "https://accounts.google.com/",
        "https://www.youtube.com/"}) {
    EXPECT_FALSE(ShouldBlockBrowserRequest(Navigation(url), kNoPurpose)) << url;
  }
}

TEST(AhoiGoogleRequestPolicyTest, DocumentLoadsWithoutInitiatorAreNeverBlocked) {
  // A sandboxed iframe src= is a document load without an initiator.
  network::ResourceRequest request = BrowserRequest("https://www.google.com/");
  request.destination = RequestDestination::kDocument;
  request.mode = RequestMode::kNoCors;
  EXPECT_FALSE(ShouldBlockBrowserRequest(request, kNoPurpose));
}

TEST(AhoiGoogleRequestPolicyTest, PageTrafficWithOpaqueInitiatorIsUntouched) {
  // Sandboxed iframes and data: pages send an opaque initiator.
  network::ResourceRequest request = BrowserRequest("https://www.google.com/x");
  request.request_initiator = url::Origin();
  EXPECT_TRUE(request.request_initiator->opaque());
  EXPECT_FALSE(ShouldBlockBrowserRequest(request, kNoPurpose));
}

TEST(AhoiGoogleRequestPolicyTest, OrdinaryPageTrafficIsUntouched) {
  network::ResourceRequest request = BrowserRequest("https://www.google.com/x");
  request.request_initiator = url::Origin::Create(GURL("https://example.com"));
  EXPECT_FALSE(ShouldBlockBrowserRequest(request, kNoPurpose));
}

// Review item 2: browser-initiated traffic outside the exception table fails
// closed.
TEST(AhoiGoogleRequestPolicyTest, BrowserRequestsToUnreviewedGoogleHostsAreBlocked) {
  for (const char* url :
       {"https://new-telemetry.googleapis.com/v1/collect",
        "https://translate.googleapis.com/translate_a/single",
        "https://accounts.google.com/ListAccounts",
        "https://www.google.com/complete/search?q=ahoi",
        "https://www.youtube.com/watch?v=1",
        "https://ad.doubleclick.net/pixel",
        "https://www.google-analytics.com/collect",
        "https://www.googletagmanager.com/gtm.js",
        "https://gvt3.com/x", "https://lh3.ggpht.com/x",
        "https://google.de/", "https://www.google.co.uk/x"}) {
    EXPECT_TRUE(ShouldBlockBrowserRequest(BrowserRequest(url), kNoPurpose))
        << url;
  }
}

TEST(AhoiGoogleRequestPolicyTest, TrailingDotAndCaseCannotBypassThePolicy) {
  EXPECT_TRUE(IsGoogleHost("x.googleapis.com."));
  EXPECT_TRUE(IsGoogleHost("X.GoogleAPIs.com"));
  EXPECT_TRUE(IsGoogleHost("google.com.."));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      BrowserRequest("https://X.GoogleAPIs.com./x"), kUpdateClient));
  // The exception matches the normalised host too.
  EXPECT_FALSE(ShouldBlockBrowserRequest(
      BrowserRequest("https://update.googleapis.com./service/update2/json"),
      kUpdateClient));
  EXPECT_FALSE(ShouldBlockBrowserRequest(
      BrowserRequest("https://UPDATE.googleapis.com/service/update2/json"),
      kUpdateClient));
}

TEST(AhoiGoogleRequestPolicyTest, LookalikeHostsAreNotGoogle) {
  EXPECT_FALSE(IsGoogleHost("notgoogle.com"));
  EXPECT_FALSE(IsGoogleHost("google.com.example.net"));
  EXPECT_FALSE(IsGoogleHost("google.evil.example"));
  EXPECT_FALSE(IsGoogleHost("mygoogle.de"));
}

// Review item 4: the services that must keep working stay reachable with the
// purpose they carry upstream.
TEST(AhoiGoogleRequestPolicyTest, SecurityAndComfortServicesStayReachable) {
  for (const UpstreamCaller& caller : kUpstreamCallers) {
    EXPECT_FALSE(
        ShouldBlockBrowserRequest(BrowserRequest(caller.url), caller.purpose))
        << caller.url;
  }
  EXPECT_FALSE(ShouldBlockBrowserRequest(BrowserRequest("https://example.com/"),
                                         kNoPurpose));
}

// Review finding: download protection sends the branched completing id. The
// partial id alone, which annotations.xml also lists, is not the purpose that
// arrives and grants nothing.
TEST(AhoiGoogleRequestPolicyTest, BranchedCompletionIsThePurpose) {
  const network::ResourceRequest request = BrowserRequest(
      "https://sb-ssl.google.com/safebrowsing/clientreport/download");
  EXPECT_FALSE(ShouldBlockBrowserRequest(
      request,
      net::internal::ComputeAnnotationHash("client_download_request_desktop")));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      request, net::internal::ComputeAnnotationHash("client_download_request")));
}

// #60 criterion 2: every exception is a pair of purpose and host. The same
// address with another purpose, or with no known purpose, is blocked.
TEST(AhoiGoogleRequestPolicyTest, ExceptionsArePairsOfPurposeAndHost) {
  for (const char* spec :
       {"https://update.googleapis.com/service/update2/json",
        "https://edgedl.me.gvt1.com/edgedl/x.crx3",
        "https://clients2.google.com/service/update2/crx",
        "https://clients2.googleusercontent.com/crx/blobs/AbC/x.crx",
        "https://safebrowsing.googleapis.com/v4/threatListUpdates:fetch",
        "https://safebrowsing.google.com/safebrowsing/clientreport/malware",
        "https://sb-ssl.google.com/safebrowsing/clientreport/download",
        "https://redirector.gvt1.com/edgedl/chrome/dict/"}) {
    EXPECT_TRUE(ShouldBlockBrowserRequest(BrowserRequest(spec), kNoPurpose))
        << spec;
    EXPECT_TRUE(ShouldBlockBrowserRequest(
        BrowserRequest(spec),
        net::internal::ComputeAnnotationHash("omnibox_suggest")))
        << spec;
  }
  // A reviewed purpose reaches only its own hosts.
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      BrowserRequest("https://safebrowsing.googleapis.com/v4/x"),
      kUpdateClient));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      BrowserRequest("https://update.googleapis.com/service/update2/json"),
      kSafeBrowsingUpdate));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      BrowserRequest("https://redirector.gvt1.com/edgedl/chrome/dict/"),
      kCrxFetcher));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      BrowserRequest("https://www.google.com/x"), kUpdateClient));
  EXPECT_TRUE(IsPurposeHostException(kUpdateClient, "update.googleapis.com"));
  EXPECT_TRUE(IsPurposeHostException(kUpdateClient, "Update.GoogleAPIs.com."));
  EXPECT_FALSE(IsPurposeHostException(kNoPurpose, "update.googleapis.com"));
  EXPECT_FALSE(IsPurposeHostException(kSpellcheck, "update.googleapis.com"));
}

// The table stores purposes as annotation ids; its hash must be Chromium's.
// 54845618 and 82509217 are the hashes the fresh-profile NetLogs under
// artifacts/network-audit/ record for the component updater and the Safe
// Browsing list update.
TEST(AhoiGoogleRequestPolicyTest, PurposeHashIsTheAnnotationHash) {
  static_assert(PurposeHash("update_client") ==
                net::internal::ComputeAnnotationHash("update_client"));
  static_assert(
      PurposeHash("safe_browsing_v4_update") ==
      net::internal::ComputeAnnotationHash("safe_browsing_v4_update"));
  static_assert(PurposeHash("spellcheck_hunspell_dictionary") ==
                net::internal::ComputeAnnotationHash(
                    "spellcheck_hunspell_dictionary"));
  EXPECT_EQ(54845618, kUpdateClient);
  EXPECT_EQ(82509217, kSafeBrowsingUpdate);
}

TEST(AhoiGoogleRequestPolicyTest, NonHttpSchemesAreUntouched) {
  EXPECT_FALSE(ShouldBlockBrowserRequest(BrowserRequest("data:text/html,hi"),
                                         kNoPurpose));
  EXPECT_FALSE(ShouldBlockBrowserRequest(BrowserRequest("file:///etc/hosts"),
                                         kNoPurpose));
}

// Review item 2: the redirect path uses the same decision for the new URL.
TEST(AhoiGoogleRequestPolicyTest, RedirectTargetIsEvaluatedWithTheSameRule) {
  EXPECT_TRUE(ShouldBlockRequest(
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://evil.googleapis.com/x"), kUpdateClient));
  EXPECT_FALSE(ShouldBlockRequest(
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://update.googleapis.com/x"), kUpdateClient));
  EXPECT_TRUE(ShouldBlockRequest(
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://update.googleapis.com/x"), kNoPurpose));
  EXPECT_FALSE(ShouldBlockRequest(
      RequestMode::kNoCors, RequestDestination::kEmpty,
      url::Origin::Create(GURL("https://example.com")),
      GURL("https://www.google.com/x"), kNoPurpose));
}

// A redirect may land on a host that is an exception for the same purpose, or,
// for a pair marked for it, on a gvt1.com CDN host. A jump into a different
// Google family stays blocked.
TEST(AhoiGoogleRequestPolicyTest, KeepListedRedirectTargetsAreAllowed) {
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/en-us-3-0.bdic"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/edgedl/chrome/dict/"
           "en-us-3-0.bdic?cms_redirect=yes"),
      kSpellcheck));
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://update.googleapis.com/service/update2"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://edgedl.me.gvt1.com/edgedl/component.crx3"),
      kUpdateClient));
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://edgedl.me.gvt1.com/edgedl/component.crx3"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr3---sn-4g5e6nzz.gvt1.com/edgedl/component.crx3"),
      kUpdateClient));
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://clients2.google.com/service/update2/crx?response=redirect"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://clients2.googleusercontent.com/crx/blobs/AbC/x.crx"),
      kCrxFetcher));
}

TEST(AhoiGoogleRequestPolicyTest, RedirectKeepsThePurpose) {
  // The same hops with another purpose are blocked.
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/en-us-3-0.bdic"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/edgedl/chrome/dict/x"),
      kNoPurpose));
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://update.googleapis.com/service/update2"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://edgedl.me.gvt1.com/edgedl/component.crx3"),
      kSafeBrowsingUpdate));
  // A pair without the CDN mark does not jump onto an arbitrary gvt1.com host.
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://update.googleapis.com/service/update2"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/edgedl/x"), kUpdateClient));
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://clients2.google.com/service/update2/crx"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/crx/x"), kCrxFetcher));
}

TEST(AhoiGoogleRequestPolicyTest, RedirectIntoAnotherFamilyStaysBlocked) {
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/en-us-3-0.bdic"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://www.google.com/search?q=ahoi"), kSpellcheck));
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://update.googleapis.com/service/update2"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://lh3.googleusercontent.com/photo.png"), kUpdateClient));
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/en-us-3-0.bdic"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://www.youtube.com/watch?v=1"), kSpellcheck));
}

TEST(AhoiGoogleRequestPolicyTest, LookalikeGvt1HostsAreNotGvt1) {
  // Neither host matches the gvt1.com suffix rule (the label boundary must be a
  // dot), so the CDN redirect rule does not apply. They are not Google hosts
  // either, so the general rule lets them through like any other third party.
  EXPECT_FALSE(IsGoogleHost("evilgvt1.com"));
  EXPECT_FALSE(IsGoogleHost("gvt1.com.evil.com"));
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/x"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://evilgvt1.com/edgedl/x"), kSpellcheck));
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/x"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://gvt1.com.evil.com/edgedl/x"), kSpellcheck));
  // A real subdomain of gvt1.com still takes the CDN redirect rule.
  EXPECT_FALSE(ShouldBlockRedirect(
      GURL("https://redirector.gvt1.com/edgedl/chrome/dict/x"),
      RequestMode::kNoCors, RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/edgedl/x"), kSpellcheck));
}

TEST(AhoiGoogleRequestPolicyTest, RedirectFromUnreviewedHostStaysBlocked) {
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL("https://www.google.com/complete/search"), RequestMode::kNoCors,
      RequestDestination::kEmpty, std::nullopt,
      GURL("https://rr5---sn-ajh0j5-55.gvt1.com/edgedl/x"), kUpdateClient));
}

// Review round four: the extension updater and silent Web Store installer fetch
// CRX files from clients2.{google,googleusercontent}.com without an initiator;
// only those hosts are listed, the rest of the family stays blocked.
TEST(AhoiGoogleRequestPolicyTest, WebStoreExtensionDownloadHostIsAllowed) {
  for (const char* purpose : {"extension_crx_fetcher", "update_client",
                              "ahoi_control_webstore_install"}) {
    const int32_t hash = PurposeHash(purpose);
    EXPECT_FALSE(ShouldBlockBrowserRequest(
        BrowserRequest("https://clients2.google.com/service/update2/crx"),
        hash))
        << purpose;
    EXPECT_FALSE(ShouldBlockBrowserRequest(
        BrowserRequest("https://clients2.googleusercontent.com/crx/blobs/"
                       "AbC/bitwarden.crx"),
        hash))
        << purpose;
    EXPECT_TRUE(ShouldBlockBrowserRequest(
        BrowserRequest("https://lh3.googleusercontent.com/photo.png"), hash))
        << purpose;
  }
  // A Store installation (WebstoreInstaller) downloads with the Store page as
  // initiator (RenderFrameHostImpl::CreateDownloadUrlParameters), so it is
  // page traffic and needs no entry; without that initiator it is blocked.
  network::ResourceRequest store_download = BrowserRequest(
      "https://clients2.google.com/service/update2/crx?response=redirect");
  const int32_t installer =
      net::internal::ComputeAnnotationHash("webstore_installer");
  EXPECT_TRUE(ShouldBlockBrowserRequest(store_download, installer));
  store_download.request_initiator =
      url::Origin::Create(GURL("https://chromewebstore.google.com"));
  EXPECT_FALSE(ShouldBlockBrowserRequest(store_download, installer));
}

// Review round four: the fail-closed families also cover .google, .goog and
// googlezip.net.
TEST(AhoiGoogleRequestPolicyTest, AdditionalGoogleTopLevelDomainsAreBlocked) {
  for (const char* host : {"about.google", "domains.goog", "googlezip.net",
                           "cdn.googlezip.net"}) {
    EXPECT_TRUE(IsGoogleHost(host)) << host;
  }
  EXPECT_FALSE(IsGoogleHost("notgoogle.example"));
}

namespace {

constexpr int32_t kWebSuggestHash =
    net::internal::ComputeAnnotationHash("ahoi_command_bar_web_suggest");

network::ResourceRequest WebSuggestRequest(const char* url) {
  network::ResourceRequest request = BrowserRequest(url);
  request.method = "GET";
  request.credentials_mode = network::mojom::CredentialsMode::kOmit;
  request.redirect_mode = network::mojom::RedirectMode::kError;
  return request;
}

constexpr char kSuggestUrl[] =
    "https://www.google.com/complete/search?client=chrome&q=fuchs";

}  // namespace

// The command bar's opt-in web suggestions are the one feature exception: its
// own annotation, its exact shape, the exact Google suggest endpoint.
TEST(AhoiGoogleRequestPolicyTest, CommandBarWebSuggestRequestIsAllowed) {
  const network::ResourceRequest request = WebSuggestRequest(kSuggestUrl);
  EXPECT_TRUE(IsCommandBarWebSuggestRequest(request, kWebSuggestHash));
  EXPECT_FALSE(ShouldBlockBrowserRequest(request, kWebSuggestHash));
  // Without its annotation the same request stays blocked.
  EXPECT_TRUE(ShouldBlockBrowserRequest(request, kNoPurpose));
  EXPECT_TRUE(ShouldBlockBrowserRequest(
      request, net::internal::ComputeAnnotationHash("omnibox_suggest")));
  EXPECT_TRUE(ShouldBlockBrowserRequest(request, 0));
  // Host case and a trailing dot are normalised like everywhere else.
  EXPECT_FALSE(ShouldBlockBrowserRequest(
      WebSuggestRequest("https://WWW.Google.com./complete/search?q=x"),
      kWebSuggestHash));
}

TEST(AhoiGoogleRequestPolicyTest, CommandBarWebSuggestExceptionIsNarrow) {
  for (const char* url : {
           "http://www.google.com/complete/search?q=x",
           "https://www.google.com:8443/complete/search?q=x",
           "https://user:pw@www.google.com/complete/search?q=x",
           "https://www.google.com/search?q=x",
           "https://www.google.com/complete/searchx?q=x",
           "https://www.google.com/complete/search/more?q=x",
           "https://google.com/complete/search?q=x",
           "https://www.google.de/complete/search?q=x",
           "https://suggestqueries.google.com/complete/search?q=x",
           "https://clients1.google.com/complete/search?q=x",
           "https://www.googleapis.com/complete/search?q=x",
       }) {
    EXPECT_TRUE(ShouldBlockBrowserRequest(WebSuggestRequest(url),
                                          kWebSuggestHash))
        << url;
  }

  network::ResourceRequest with_credentials = WebSuggestRequest(kSuggestUrl);
  with_credentials.credentials_mode = network::mojom::CredentialsMode::kInclude;
  EXPECT_TRUE(ShouldBlockBrowserRequest(with_credentials, kWebSuggestHash));

  network::ResourceRequest post = WebSuggestRequest(kSuggestUrl);
  post.method = "POST";
  EXPECT_TRUE(ShouldBlockBrowserRequest(post, kWebSuggestHash));

  network::ResourceRequest follows_redirects = WebSuggestRequest(kSuggestUrl);
  follows_redirects.redirect_mode = network::mojom::RedirectMode::kFollow;
  EXPECT_TRUE(ShouldBlockBrowserRequest(follows_redirects, kWebSuggestHash));

  // A redirect out of the endpoint is judged like any fresh request.
  EXPECT_TRUE(ShouldBlockRedirect(
      GURL(kSuggestUrl), RequestMode::kNoCors, RequestDestination::kEmpty,
      std::nullopt, GURL("https://consent.google.com/ml"), kWebSuggestHash));
}

TEST(AhoiGoogleRequestPolicyTest, NonGoogleSuggestEnginesAreUntouched) {
  // Another default engine is outside the Google families anyway.
  EXPECT_FALSE(ShouldBlockBrowserRequest(
      WebSuggestRequest("https://duckduckgo.com/ac/?q=fuchs&type=list"),
      kWebSuggestHash));
}

// #60 criterion 1: a WebSocket handshake the browser opens to a Google host
// without an exception ends with ERR_BLOCKED_BY_CLIENT (the factory seam in
// patch 0130 turns `true` into that error); a website's handshake works.
TEST(AhoiGoogleRequestPolicyTest, BrowserWebSocketsToGoogleAreBlocked) {
  const url::Origin none;
  for (const char* spec :
       {"wss://www.google.com/ws", "wss://x.googleapis.com/v1/stream",
        "ws://www.youtube.com/live", "wss://WWW.Google.com./ws",
        "wss://www.google.de/ws", "wss://update.googleapis.com/ws"}) {
    EXPECT_TRUE(ShouldBlockWebSocket(/*from_browser_process=*/true, none,
                                     GURL(spec), kNoPurpose))
        << spec;
    // The browser process may claim the target's origin; that changes
    // nothing.
    EXPECT_TRUE(ShouldBlockWebSocket(
        /*from_browser_process=*/true, url::Origin::Create(GURL(spec)),
        GURL(spec), kNoPurpose))
        << spec;
  }
  // A WebSocket is held to the same pairs: a purpose reaches only its hosts.
  EXPECT_TRUE(ShouldBlockWebSocket(true, none,
                                   GURL("wss://www.google.com/ws"),
                                   kUpdateClient));
}

TEST(AhoiGoogleRequestPolicyTest, PageWebSocketsAreUntouched) {
  for (const char* origin :
       {"https://example.com", "http://localhost:8080", "https://google.com"}) {
    EXPECT_FALSE(ShouldBlockWebSocket(
        /*from_browser_process=*/false, url::Origin::Create(GURL(origin)),
        GURL("wss://www.google.com/ws"), kNoPurpose))
        << origin;
  }
  // Sandboxed frames and data: pages open WebSockets with an opaque origin.
  EXPECT_FALSE(ShouldBlockWebSocket(false, url::Origin(),
                                    GURL("wss://www.google.com/ws"),
                                    kNoPurpose));
  // A browser WebSocket to a host outside the Google families is untouched.
  EXPECT_FALSE(ShouldBlockWebSocket(true, url::Origin(),
                                    GURL("wss://echo.example.net/ws"),
                                    kNoPurpose));
  EXPECT_FALSE(ShouldBlockWebSocket(true, url::Origin(),
                                    GURL("https://www.google.com/"),
                                    kNoPurpose))
      << "only ws: and wss: are handshakes";
}

TEST(AhoiGoogleRequestPolicyTest, BrowserUiWebSocketsAreJudged) {
  url::ScopedSchemeRegistryForTests registry;
  url::AddStandardScheme("chrome", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("chrome-untrusted", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("chrome-extension", url::SCHEME_WITH_HOST);
  url::AddStandardScheme("devtools", url::SCHEME_WITH_HOST);

  for (const char* origin :
       {"chrome://new-tab-page/", "chrome-untrusted://new-tab-page/",
        "devtools://devtools/bundled/inspector.html"}) {
    const url::Origin ui = url::Origin::Create(GURL(origin));
    ASSERT_FALSE(ui.opaque()) << origin;
    EXPECT_TRUE(ShouldBlockWebSocket(/*from_browser_process=*/false, ui,
                                     GURL("wss://www.google.com/ws"),
                                     kNoPurpose))
        << origin;
  }
  // A user-installed extension may reach the sites it was granted.
  EXPECT_FALSE(ShouldBlockWebSocket(
      false, url::Origin::Create(GURL("chrome-extension://abcdefghijklmnop/")),
      GURL("wss://www.google.com/ws"), kNoPurpose));
}

// #60 criterion 4: phone passkeys (caBLE v2 / hybrid) open a WebSocket from
// the browser process to the tunnel servers in device/fido/cable/
// v2_handshake.cc. Neither host is in a Google family, so the handshake goes
// through without an exception.
TEST(AhoiGoogleRequestPolicyTest, PhonePasskeyTunnelStaysReachable) {
  for (const char* spec :
       {"wss://cable.ua5v.com/cable/new/0123456789abcdef",
        "wss://cable.auth.com/cable/connect/0123456789abcdef/fedcba"}) {
    const GURL url(spec);
    EXPECT_FALSE(IsGoogleHost(std::string(url.host()))) << spec;
    EXPECT_FALSE(ShouldBlockWebSocket(/*from_browser_process=*/true,
                                      url::Origin::Create(url), url,
                                      kCableClient))
        << spec;
  }
}

}  // namespace ahoi
