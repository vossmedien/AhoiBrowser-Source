// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

#include "ahoi/browser/media_handoff/media_handoff.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/url_constants.h"

namespace ahoi::media_handoff {
namespace {

// Services that play only with Widevine or H.264/AAC (ADR 0014, plan V1.1).
// An entry covers its own host and every subdomain.
constexpr std::string_view kKnownDrmServices[] = {
    "netflix.com",     "disneyplus.com",    "primevideo.com", "open.spotify.com",
    "tv.apple.com",    "max.com",           "paramountplus.com", "dazn.com",
};

bool HostIsOrIsBelow(std::string_view host, std::string_view domain) {
  return host == domain ||
         (host.size() > domain.size() && host.ends_with(domain) &&
          host[host.size() - domain.size() - 1] == '.');
}

std::optional<std::string_view> KnownService(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  const std::string_view host = url.host();
  for (std::string_view service : kKnownDrmServices) {
    if (HostIsOrIsBelow(host, service)) {
      return service;
    }
  }
  return std::nullopt;
}

// The Apple Store checkout (#90): secure.store.apple.com, secure1, ... secure7.
constexpr std::string_view kAppleCheckoutHostPrefix = "secure";
constexpr std::string_view kAppleStoreDomain = ".store.apple.com";
// Store regions are one or two short segments (de, uk, ca/fr); none for the US.
constexpr size_t kMaxAppleRegionSegments = 2;

bool IsAppleCheckoutHost(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme)) {
    return false;
  }
  std::string_view host = url.host();
  if (!host.ends_with(kAppleStoreDomain)) {
    return false;
  }
  host.remove_suffix(kAppleStoreDomain.size());
  if (!host.starts_with(kAppleCheckoutHostPrefix)) {
    return false;
  }
  host.remove_prefix(kAppleCheckoutHostPrefix.size());
  return std::ranges::all_of(
      host, [](char character) { return base::IsAsciiDigit(character); });
}

bool IsAppleRegionSegment(std::string_view segment) {
  return segment.size() >= 2 && segment.size() <= 5 &&
         std::ranges::all_of(segment, [](char character) {
           return base::IsAsciiAlpha(character) || character == '-';
         });
}

struct AppleStorePath {
  std::vector<std::string_view> region;
  // The segments after "shop".
  std::vector<std::string_view> page;
};

// Splits /[region/]shop/<page>... ; nullopt for any other path. The views
// point into `url`.
std::optional<AppleStorePath> ParseAppleStorePath(const GURL& url) {
  const std::vector<std::string_view> segments = base::SplitStringPiece(
      url.path(), "/", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  for (size_t i = 0; i < segments.size() && i <= kMaxAppleRegionSegments;
       ++i) {
    if (base::EqualsCaseInsensitiveASCII(segments[i], "shop")) {
      return AppleStorePath{
          std::vector<std::string_view>(segments.begin(),
                                        segments.begin() + i),
          std::vector<std::string_view>(segments.begin() + i + 1,
                                        segments.end())};
    }
    if (!IsAppleRegionSegment(segments[i])) {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

bool IsAppleCheckoutErrorPath(const std::vector<std::string_view>& page) {
  return (page.size() == 1 && page[0] == "541") ||
         (page.size() == 2 && base::EqualsCaseInsensitiveASCII(page[0], "go") &&
          page[1] == "404");
}

// Guest and Apple Pay checkout, including signIn and its form endpoint
// signInx, but not signIn/orders or other account pages.
bool IsAppleCheckoutPage(const std::vector<std::string_view>& page) {
  const auto is = [&page](size_t index, std::string_view name) {
    return index < page.size() &&
           base::EqualsCaseInsensitiveASCII(page[index], name);
  };
  if (is(0, "checkout") || (is(0, "apw") && is(1, "checkout"))) {
    return true;
  }
  return (page.size() == 1 && (is(0, "signin") || is(0, "signinx"))) ||
         IsAppleCheckoutErrorPath(page);
}

}  // namespace

std::optional<GURL> SanitizePageURL(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  GURL safe_url = url.ReplaceComponents(replacements);
  if (!safe_url.is_valid() || !safe_url.SchemeIsHTTPOrHTTPS() ||
      safe_url.has_username() || safe_url.has_password()) {
    return std::nullopt;
  }
  return safe_url;
}

bool IsKnownDrmService(const GURL& url) {
  return KnownService(url).has_value();
}

std::string SiteForURL(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::string();
  }
  if (const std::optional<std::string_view> service = KnownService(url)) {
    return std::string(*service);
  }
  std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return base::ToLowerASCII(domain.empty() ? url.host() : domain);
}

bool IsAppleStoreCheckout(const GURL& url, int http_status) {
  if (!IsAppleCheckoutHost(url)) {
    return false;
  }
  if (http_status == kAppleStoreRejectedStatus) {
    return true;
  }
  const std::optional<AppleStorePath> path = ParseAppleStorePath(url);
  return path && IsAppleCheckoutPage(path->page);
}

bool ShouldOfferAppleStoreHandoff(const GURL& url,
                                 int http_status,
                                 const std::vector<GURL>& redirects) {
  if (IsAppleCheckoutHost(url)) {
    if (http_status == kAppleStoreRejectedStatus) {
      return true;
    }
    const auto path = ParseAppleStorePath(url);
    return path && (IsAppleCheckoutErrorPath(path->page) ||
                    (http_status == 404 && IsAppleCheckoutPage(path->page)));
  }
  // Guest sign-in can fail in a fetch. Only the resulting store error page
  // plus a checkout redirect identifies that failure, not the redirect alone.
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme) ||
      url.host() != "www.apple.com") {
    return false;
  }
  const auto path = ParseAppleStorePath(url);
  return path && path->page.size() == 1 && path->page.front() == "404" &&
         std::ranges::any_of(redirects, [](const GURL& hop) {
           return IsAppleStoreCheckout(hop, 0);
         });
}

GURL AppleStoreBagURL(const GURL& checkout_url) {
  std::string bag = "https://www.apple.com/";
  if (const std::optional<AppleStorePath> path =
          ParseAppleStorePath(checkout_url)) {
    for (std::string_view segment : path->region) {
      bag += base::ToLowerASCII(segment);
      bag += '/';
    }
  }
  bag += "shop/bag";
  return GURL(bag);
}

}  // namespace ahoi::media_handoff
