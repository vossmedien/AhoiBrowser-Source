// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "services/network/ahoi_google_request_policy.h"

#include <string_view>

#include "base/strings/string_util.h"
#include "net/http/http_request_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "url/url_constants.h"

// Named limits of this gate. It hangs on the URLLoader path (start and
// redirect), which every HTTP(S) request of a URLLoaderFactory client uses,
// and on WebSocketFactory::CreateWebSocket, which every WebSocket handshake
// passes before it builds its own net::URLRequest. URLRequests the network
// service creates itself without a URLLoader (Domain Reliability beacons, AIA
// certificate fetches, DNS over HTTPS, Reporting/NEL uploads) do not pass it.
// It does not see traffic that never becomes a URLRequest or a WebSocket
// either: raw TCP/UDP sockets and QUIC
// connections reached through the socket factory (GCM push, some component
// flows) carry no URL at this layer. They stay out of scope deliberately:
// gating them needs another seam and a separate review, and they are listed as
// a named limit in the patch ledger and in docs/BUILDING.md instead of being
// claimed as covered.
namespace ahoi {
namespace {

// One reviewed exception: a request purpose (its traffic annotation's unique
// id) and the one host that purpose may reach. A host on its own grants
// nothing; the same URL with another purpose is blocked. `cdn_redirect` lets
// that pair follow a redirect onto a gvt1.com CDN host.
//
// The purpose is the id whose hash arrives at the network service. For a
// completed partial annotation that is the partial's id; for a branched
// completion (BranchedCompleteNetworkTrafficAnnotation) it is the completing
// id, e.g. client_download_request_desktop.
//
// Evidence: update_client and safe_browsing_v4_update are the only purposes
// seen against Google in the fresh-profile NetLogs under
// artifacts/network-audit/; the other purposes and hosts come from the
// upstream source at the pinned milestone (the file that defines the
// annotation also names the host). docs/UPDATES.md compares annotations.xml
// on every milestone roll so a renamed purpose fails closed and is noticed.
struct PurposeHostException {
  constexpr PurposeHostException(std::string_view purpose_id,
                                 std::string_view host_name,
                                 bool follows_cdn_redirect)
      : purpose_hash(PurposeHash(purpose_id)),
        host(host_name),
        cdn_redirect(follows_cdn_redirect) {}

  int32_t purpose_hash;
  std::string_view host;
  bool cdn_redirect;
};

constexpr PurposeHostException kExceptions[] = {
    // Component updater (components/update_client/net/network_impl.cc):
    // Chromium components, CRLSet, CT log list. It also serves the Web Store
    // extension updates (update check and CRX download).
    {"update_client", "update.googleapis.com", false},
    {"update_client", "edgedl.me.gvt1.com", true},
    {"update_client", "redirector.gvt1.com", true},
    {"update_client", "clients2.google.com", false},
    {"update_client", "clients2.googleusercontent.com", false},
    // Extension downloader
    // (extensions/browser/updater/extension_downloader.cc):
    // update manifest and CRX of an extension the user installed. The CRX
    // comes from clients2.googleusercontent.com; only that download host of
    // the googleusercontent family is listed.
    {"extension_manifest_fetcher", "clients2.google.com", false},
    {"extension_crx_fetcher", "clients2.google.com", false},
    {"extension_crx_fetcher", "clients2.googleusercontent.com", false},
    // AhoiBrowser silent Web Store extension installer
    // (ahoi/browser/extensions/webstore_silent_installer.cc): downloads synced
    // or control-authorized CWS CRX3 packages from the same two reviewed
    // extension download hosts, without cookies.
    {"ahoi_control_webstore_install", "clients2.google.com", false},
    {"ahoi_control_webstore_install", "clients2.googleusercontent.com", false},
    // A Web Store installation needs no entry: WebstoreInstaller downloads the
    // CRX with the Store page as initiator, which is page traffic.
    //
    // Safe Browsing list updates and hash checks
    // (components/safe_browsing/core/browser/db/v4_*, v5_*). The hash-prefix
    // real-time key comes from www.gstatic.com and stays blocked, as before.
    {"safe_browsing_v4_update", "safebrowsing.googleapis.com", false},
    {"safe_browsing_v4_get_hash", "safebrowsing.googleapis.com", false},
    {"safe_browsing_v5_update", "safebrowsing.googleapis.com", false},
    {"safe_browsing_v5_get_hash", "safebrowsing.googleapis.com", false},
    // Safe Browsing reports (ping_manager.cc), the enhanced-protection
    // real-time lookup (realtime/url_lookup_service.cc), download feedback
    // (download_protection/download_feedback.cc) and extension telemetry
    // (extension_telemetry/extension_telemetry_uploader.cc).
    {"safe_browsing_extended_reporting", "safebrowsing.google.com", false},
    {"safe_browsing_realtime_url_lookup", "safebrowsing.google.com", false},
    {"safe_browsing_feedback", "safebrowsing.google.com", false},
    {"safe_browsing_extension_telemetry", "safebrowsing.google.com", false},
    // Safe Browsing client reports: download protection (branched completion
    // in download_protection_delegate_desktop.cc), phishing classifier,
    // password protection and incident reports.
    {"client_download_request_desktop", "sb-ssl.google.com", false},
    {"safe_browsing_client_side_phishing_detector", "sb-ssl.google.com",
     false},
    {"password_protection_request", "sb-ssl.google.com", false},
    {"safe_browsing_incident", "sb-ssl.google.com", false},
    // Spellcheck dictionaries
    // (chrome/browser/spellchecker/spellcheck_hunspell_dictionary.cc). macOS
    // uses the system spellchecker and normally sends none; listed so a
    // Hunspell language keeps working instead of failing silently.
    {"spellcheck_hunspell_dictionary", "redirector.gvt1.com", true},
};

// Google families a browser-initiated request could reach. The exception table
// above is the complete exception set inside these families. Fail-closed means:
// every other purpose or host in these families and every google.<ccTLD> host
// is refused, including an endpoint a future upstream introduces.
constexpr std::string_view kGoogleDomains[] = {
    "doubleclick.net",
    "goog",
    "google",
    "ggpht.com",
    "google-analytics.com",
    "google.com",
    "googleadservices.com",
    "googleapis.com",
    "googlesyndication.com",
    "googletagmanager.com",
    "googletagservices.com",
    "googleusercontent.com",
    "googlezip.net",
    "googlevideo.com",
    "gstatic.com",
    "gvt1.com",
    "gvt2.com",
    "gvt3.com",
    "withgoogle.com",
    "youtube.com",
    "ytimg.com",
};

bool MatchesDomain(std::string_view host, std::string_view domain) {
  if (host == domain) {
    return true;
  }
  return host.size() > domain.size() &&
         host[host.size() - domain.size() - 1] == '.' &&
         host.substr(host.size() - domain.size()) == domain;
}

bool IsAsciiLetters(std::string_view value, size_t length) {
  if (value.size() != length) {
    return false;
  }
  for (char character : value) {
    if (character < 'a' || character > 'z') {
      return false;
    }
  }
  return true;
}

// google.<ccTLD> and google.<ccTLD>.<second-level> (google.de, google.co.uk).
// The last label is a two-letter country code and an optional second-level
// label is a known registry label, so google.evil.example stays non-Google.
bool IsGoogleCountryDomain(std::string_view host) {
  constexpr std::string_view kPrefix = "google.";
  std::string_view rest;
  if (host.substr(0, kPrefix.size()) == kPrefix) {
    rest = host.substr(kPrefix.size());
  } else {
    constexpr std::string_view kDotted = ".google.";
    const size_t position = host.rfind(kDotted);
    if (position == std::string_view::npos) {
      return false;
    }
    rest = host.substr(position + kDotted.size());
  }
  const size_t dot = rest.find('.');
  if (dot == std::string_view::npos) {
    return IsAsciiLetters(rest, 2);
  }
  const std::string_view second_level = rest.substr(0, dot);
  const std::string_view country = rest.substr(dot + 1);
  if (!IsAsciiLetters(country, 2)) {
    return false;
  }
  for (std::string_view known : {"ac", "co", "com", "edu", "gob", "gov", "net",
                                 "or", "org"}) {
    if (second_level == known) {
      return true;
    }
  }
  return false;
}

const PurposeHostException* FindException(int32_t traffic_annotation_hash,
                                          std::string_view host) {
  for (const PurposeHostException& entry : kExceptions) {
    if (entry.purpose_hash == traffic_annotation_hash && host == entry.host) {
      return &entry;
    }
  }
  return nullptr;
}

}  // namespace

std::string NormalizeHost(const std::string& host) {
  std::string normalized = base::ToLowerASCII(host);
  while (!normalized.empty() && normalized.back() == '.') {
    normalized.pop_back();
  }
  return normalized;
}

bool IsGoogleHost(const std::string& host) {
  const std::string normalized = NormalizeHost(host);
  if (normalized.empty()) {
    return false;
  }
  const std::string_view view(normalized);
  if (IsGoogleCountryDomain(view)) {
    return true;
  }
  for (std::string_view domain : kGoogleDomains) {
    if (MatchesDomain(view, domain)) {
      return true;
    }
  }
  return false;
}

bool IsPurposeHostException(int32_t traffic_annotation_hash,
                            const std::string& host) {
  return FindException(traffic_annotation_hash, NormalizeHost(host)) !=
         nullptr;
}

bool ShouldBlockRequest(network::mojom::RequestMode mode,
                        network::mojom::RequestDestination destination,
                        const std::optional<url::Origin>& initiator,
                        const GURL& url,
                        int32_t traffic_annotation_hash) {
  // Typed URLs, reload, history navigation and every document load have no
  // initiator; they must never be touched.
  if (mode == network::mojom::RequestMode::kNavigate ||
      destination == network::mojom::RequestDestination::kDocument) {
    return false;
  }
  // Page traffic is an opaque initiator (sandboxed frame, data: page), a web
  // origin, or a chrome-extension:// context of a user-installed extension.
  // chrome:// and chrome-untrusted:// (including the New Tab Page) and
  // devtools:// stay browser-side and are judged against the exception table. A
  // component extension (built into the browser, not installed by the user)
  // shares the chrome-extension:// scheme and is therefore treated the same
  // way; that is the named limit documented in docs/BUILDING.md.
  if (initiator.has_value() &&
      (initiator->opaque() || IsWebPageInitiator(*initiator))) {
    return false;
  }
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  const std::string host(url.host());
  return IsGoogleHost(host) &&
         !IsPurposeHostException(traffic_annotation_hash, host);
}

bool ShouldBlockBrowserRequest(const network::ResourceRequest& request,
                               int32_t traffic_annotation_hash) {
  return ShouldBlockRequest(request.mode, request.destination,
                            request.request_initiator, request.url,
                            traffic_annotation_hash) &&
         !IsCommandBarWebSuggestRequest(request, traffic_annotation_hash);
}

bool IsCommandBarWebSuggestRequest(const network::ResourceRequest& request,
                                   int32_t traffic_annotation_hash) {
  // Must match the annotation id in command_bar_web_suggest_fetcher.cc.
  constexpr int32_t kCommandBarWebSuggestHash =
      net::internal::ComputeAnnotationHash("ahoi_command_bar_web_suggest");
  const GURL& url = request.url;
  return traffic_annotation_hash == kCommandBarWebSuggestHash &&
         !request.request_initiator.has_value() &&
         request.method == net::HttpRequestHeaders::kGetMethod &&
         request.credentials_mode == network::mojom::CredentialsMode::kOmit &&
         request.redirect_mode == network::mojom::RedirectMode::kError &&
         request.mode != network::mojom::RequestMode::kNavigate &&
         url.SchemeIs(url::kHttpsScheme) && !url.has_username() &&
         !url.has_password() && url.EffectiveIntPort() == 443 &&
         NormalizeHost(std::string(url.host())) == "www.google.com" &&
         url.path() == "/complete/search";
}

bool ShouldBlockRedirect(const GURL& original_url,
                         network::mojom::RequestMode mode,
                         network::mojom::RequestDestination destination,
                         const std::optional<url::Origin>& initiator,
                         const GURL& new_url,
                         int32_t traffic_annotation_hash) {
  if (!ShouldBlockRequest(mode, destination, initiator, new_url,
                          traffic_annotation_hash)) {
    return false;
  }
  // The new URL alone would be blocked. A pair marked for it may still follow
  // the CDN hop onto a gvt1.com host.
  if (!original_url.SchemeIsHTTPOrHTTPS()) {
    return true;
  }
  const PurposeHostException* exception = FindException(
      traffic_annotation_hash, NormalizeHost(std::string(original_url.host())));
  return !(exception && exception->cdn_redirect &&
           MatchesDomain(NormalizeHost(std::string(new_url.host())),
                         "gvt1.com"));
}

bool ShouldBlockWebSocket(bool from_browser_process,
                          const url::Origin& origin,
                          const GURL& url,
                          int32_t traffic_annotation_hash) {
  // A renderer's handshake with a web, extension or opaque origin is the
  // page's own traffic. Every other origin in a renderer (browser UI such as
  // chrome://, chrome-untrusted://, devtools://) and every handshake the
  // browser process opens are judged.
  if (!from_browser_process && IsWebPageInitiator(origin)) {
    return false;
  }
  if (!url.SchemeIsWSOrWSS()) {
    return false;
  }
  const std::string host(url.host());
  return IsGoogleHost(host) &&
         !IsPurposeHostException(traffic_annotation_hash, host);
}

bool IsWebPageScheme(const std::string& scheme) {
  // chrome-extension covers the service worker, popup and options page of an
  // extension the user installed; those are the user's own traffic.
  return scheme == url::kHttpScheme || scheme == url::kHttpsScheme ||
         scheme == url::kFileScheme || scheme == "blob" ||
         scheme == "filesystem" || scheme == "chrome-extension";
}

bool IsWebPageInitiator(const url::Origin& initiator) {
  if (initiator.opaque()) {
    // Sandboxed frames and data: pages send an opaque initiator.
    return true;
  }
  return IsWebPageScheme(initiator.scheme());
}

}  // namespace ahoi
