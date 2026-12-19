// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_H_
#define AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_H_

#include <optional>
#include <string>
#include <vector>

#include "ui/gfx/native_ui_types.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace ahoi::media_handoff {

// Preserve the page address, including query/fragment, but never userinfo.
std::optional<GURL> SanitizePageURL(const GURL& url);

// True for http(s) pages of the shipped list of DRM services (ADR 0014), for
// example www.netflix.com or open.spotify.com.
bool IsKnownDrmService(const GURL& url);

// The site a rule or exception is stored for: the matching list entry for a
// known service (so tv.apple.com never covers all of apple.com), otherwise
// the registrable domain, otherwise the host. Empty for non-http(s) URLs.
std::string SiteForURL(const GURL& url);

// Observed checkout rejection (#71). This is not an Apple Pay capability test.
inline constexpr int kAppleStoreRejectedStatus = 541;

// True for the Apple Store checkout on https://secure[N].store.apple.com: its
// sign-in and checkout paths (/[region/]shop/signIn, signInx, [apw/]checkout/...,
// 541, go/404), or any page there answered with `http_status` 541. Never
// other apple.com pages, so the store itself and tv.apple.com stay as they are
// (#90).
bool IsAppleStoreCheckout(const GURL& url, int http_status);

// A successful sign-in, guest or Apple Pay navigation needs no Safari notice,
// even if a checkout URL occurs in the redirect chain.
bool ShouldOfferAppleStoreHandoff(const GURL& url,
                                 int http_status,
                                 const std::vector<GURL>& redirects);

// The bag of the store region of `checkout_url`, a checkout or apple.com store
// address (www.apple.com/<region>/shop/bag), where Safari continues. The
// checkout address itself carries Ahoi's store session, which is useless
// without Ahoi's cookies.
GURL AppleStoreBagURL(const GURL& checkout_url);

bool CanOpenActivePageInBrowser(BrowserWindowInterface* browser);
bool OpenActivePageInBrowser(BrowserWindowInterface* browser);

// macOS only. Captures an address, never a Profile or WebContents. Each call
// requires a visible parent and a fresh explicit choice; nothing is remembered.
bool ShowBrowserChooser(gfx::NativeWindow parent,
                        const GURL& url,
                        bool off_the_record);

// macOS only. Opens the sanitized address in Safari without asking. False when
// the address is not http(s) or Safari is not installed; nothing is opened.
bool OpenInSafari(const GURL& url);

// macOS only. The notice's "Open in Safari" action: a private window first
// warns that the private session is left; without Safari it falls back to the
// browser chooser. Captures an address, never a Profile or WebContents.
void HandOffToSafari(gfx::NativeWindow parent,
                     const GURL& url,
                     bool off_the_record);

}  // namespace ahoi::media_handoff

#endif  // AHOI_BROWSER_MEDIA_HANDOFF_MEDIA_HANDOFF_H_
