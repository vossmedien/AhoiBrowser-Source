// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SERVICES_NETWORK_AHOI_GOOGLE_REQUEST_POLICY_H_
#define SERVICES_NETWORK_AHOI_GOOGLE_REQUEST_POLICY_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/url_request.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ahoi {

// The purpose of a request is its traffic annotation. Chromium hashes the
// annotation's unique id with this function
// (net::internal::ComputeAnnotationHash); the policy computes the same value
// from the id strings in its exception table, and the unit test binds both.
constexpr int32_t PurposeHash(std::string_view unique_id) {
  uint32_t hash = 0;
  for (char character : unique_id) {
    hash = (hash * 31u + static_cast<uint32_t>(character)) % 138003713u;
  }
  return static_cast<int32_t>(hash);
}

// True only for a request the browser itself started: not a navigation, not a
// document load and carrying no page initiator (an opaque initiator is page
// traffic from a sandboxed frame or a data: page and stays untouched). Such a
// request to a Google host is refused unless the pair of its purpose
// (`traffic_annotation_hash`) and its host is a reviewed exception.
bool ShouldBlockRequest(network::mojom::RequestMode mode,
                        network::mojom::RequestDestination destination,
                        const std::optional<url::Origin>& initiator,
                        const GURL& url,
                        int32_t traffic_annotation_hash);

// Convenience wrapper for the URLLoaderFactory gate. It also grants the one
// feature exception, IsCommandBarWebSuggestRequest.
bool ShouldBlockBrowserRequest(const network::ResourceRequest& request,
                               int32_t traffic_annotation_hash);

// The one feature exception: the command bar's opt-in web suggestions
// (overlay ahoi/browser/command_bar/command_bar_web_suggest_fetcher.cc) ask
// the default engine's suggest endpoint. When that engine is Google, the
// request is let through only if it carries that feature's own traffic
// annotation ("ahoi_command_bar_web_suggest") and has exactly its shape: a
// browser-initiated GET without credentials to
// https://www.google.com/complete/search. The browser sends it only while
// the profile pref search.suggest_enabled is on and never from an
// off-the-record profile; the network service cannot read that pref, so it
// checks the request's identity and shape. A redirect is never followed
// (the request uses RedirectMode::kError and ShouldBlockRedirect knows no
// exception for it).
bool IsCommandBarWebSuggestRequest(const network::ResourceRequest& request,
                                   int32_t traffic_annotation_hash);

// Redirect decision. The new URL is judged like a fresh request with the same
// purpose, so it may land on a host that is an exception for that purpose.
// In addition, an exception that is marked for it may follow a redirect onto
// a gvt1.com host (the component and dictionary CDNs answer with
// rrN---sn-*.gvt1.com). Every other hop, including a jump into another Google
// family, is blocked.
bool ShouldBlockRedirect(const GURL& original_url,
                         network::mojom::RequestMode mode,
                         network::mojom::RequestDestination destination,
                         const std::optional<url::Origin>& initiator,
                         const GURL& new_url,
                         int32_t traffic_annotation_hash);

// WebSocket handshake decision (WebSocketFactory::CreateWebSocket). A
// handshake is the browser's own when the browser process opened it, or when
// its origin is not a page context (IsWebPageInitiator), i.e. browser UI such
// as chrome://, chrome-untrusted:// or devtools://. A page's or a
// user-installed extension's WebSocket comes from a renderer with a web,
// extension or opaque origin and is never touched. A browser handshake
// to a Google host is refused unless its purpose and host form an exception.
bool ShouldBlockWebSocket(bool from_browser_process,
                          const url::Origin& origin,
                          const GURL& url,
                          int32_t traffic_annotation_hash);

// True when the pair of purpose and (normalised) host is a reviewed exception.
bool IsPurposeHostException(int32_t traffic_annotation_hash,
                            const std::string& host);

// An initiator is user traffic when it is opaque (sandboxed frame, data: page),
// a web origin, or a chrome-extension:// context: an extension the user
// installed may talk to the sites it was granted. chrome://,
// chrome-untrusted:// and devtools:// stay browser-side and are judged against
// the exception table.
bool IsWebPageInitiator(const url::Origin& initiator);

// The scheme-level half of the rule: http, https, file, blob and filesystem
// are page contexts; chrome, chrome-untrusted, chrome-extension and devtools
// are browser-side.
bool IsWebPageScheme(const std::string& scheme);

// Host predicate after normalisation (lower case, trailing dots removed): the
// host belongs to one of the Google families. A host alone never grants an
// exception.
bool IsGoogleHost(const std::string& host);

std::string NormalizeHost(const std::string& host);

}  // namespace ahoi

#endif  // SERVICES_NETWORK_AHOI_GOOGLE_REQUEST_POLICY_H_
