# Network behavior

Chromium's network service is authoritative. AhoiBrowser does not implement a
parallel HTTP stack. TLS verification, proxy support, DNS, HTTP cache,
authentication challenges, downloads, uploads, WebSockets, WebTransport, and
certificate UI follow Chromium unless a documented patch changes presentation.

## Fresh-profile endpoint budget

Every release runs a fresh-profile capture. Unprompted requests must match a
versioned allowlist with owner, purpose, payload class, retention expectation,
and disable/failure behavior. No endpoint may receive a stable Ahoi user ID.

Expected categories, subject to verified implementation, are:

- update metadata for the selected channel
- Standard Safe Browsing transport using the most privacy-preserving supported
  Chromium mode and a no-log/stateless proxy where technically valid
- user-triggered search/navigation suggestions when enabled
- CloudKit only after the user enables sync and the Apple account is available
- extension update checks only for installed extensions

Usage pings, experiment enrollment, promotional fetches, AI endpoints, and
automatic crash uploads are forbidden. Blocked network dependencies degrade
without delaying local startup or exposing browsing data.

## Site icons for sidebar rows

A sidebar row for an http(s) page whose icon is missing from the local favicon
database (a saved page or another device's tab never opened on this Mac) asks
that page's own origin for `/favicon.ico`, then `/apple-touch-icon.png`. The
request carries no cookies, credentials or referrer, is capped at 256 KiB and
10 s, runs at most four at a time and once per origin and window, and never
uses a third-party icon service. If neither path returns an image (for example
when the site redirects to another domain or serves its icons from a CDN), the
page's origin is fetched once under the same rules, the first 256 KiB are
scanned (never rendered) for `<link rel="icon">`, `shortcut icon` and
`apple-touch-icon` declarations, and up to four declared http(s) icons are
tried; a declared icon may therefore come from the host the site names. A
found icon is stored as an on-demand favicon. A fresh profile has no such rows, so the fresh-profile budget above
is unchanged.

The iOS/iPadOS app applies the same rule (`MobileSiteIconLoader`) with an
ephemeral session, keeps found icons as 64 px PNGs under `Caches/SiteIcons/`
within the existing 8 MiB favicon budget for 30 days, and never fetches for
private tabs.

The command bar uses the same fetcher (`ahoi::sidebar::SiteFaviconFetcher`)
for the destination of a web navigation suggestion or a guessed website
(below), and for a tab, saved page or history row, whose icon is not in the
local favicon database. It keeps a found icon in that window's memory only and
does not write it to the favicon database, because the user may never have
visited that site.

The icon of the default search engine on its query rows and on the search for
the typed text comes from the local favicon database (any page of the
engine's host, then the engine's declared icon URL). Only when neither has it
and the engine is not Google does the fetcher ask the engine's own origin.
Google's origin is never asked: browser requests to it stay blocked (patch
0110), so without a local icon these rows keep the magnifier.

## Command bar web suggestions

Off by default (`search.suggest_enabled`, set to `false` in
`ahoi/browser/privacy/privacy_defaults.cc`). The user turns it on in
Settings → AhoiBrowser → Befehlsleiste → "Web-Vorschläge in der
Befehlsleiste" ("Web suggestions in the command bar"); the setting explains
that the typed text goes to the search engine. While it is on, the command bar
(Cmd+T, Cmd+L) asks the profile's default search engine for suggestions to the
typed text, using the engine's own suggestions URL from `TemplateURLService`
(for Google `https://www.google.com/complete/search?client=chrome&…&q=…`).

- Sent: the typed text, 120 ms after the last keystroke; a newer keystroke
  cancels the older request. Never sent: typed URLs, local-only scopes (`>`,
  `@tabs`, `@history`, `@tree`), search shortcuts (`g …`), website-search mode,
  input longer than 256 characters, and anything from a private (off-the-record)
  or guest window, which gets no fetcher at all.
- Request: GET over https only, no cookies or credentials (`kOmit`), no
  referrer, no HTTP-cache entry (`LOAD_DISABLE_CACHE`), no redirect followed,
  3 s timeout, 64 KiB response cap, traffic annotation
  `ahoi_command_bar_web_suggest`. The response is parsed with Chromium's
  `SearchSuggestionParser` and dropped unless it answers exactly the current
  text.
- Google request policy (patch 0110): browser-initiated requests to Google
  stay blocked. The single exception is this request: it must carry the
  annotation above, be a GET without credentials and initiator that refuses
  redirects, and go to exactly `https://www.google.com/complete/search`. The
  network service cannot read the pref, so the browser enforces the opt-in
  before every request. Another default engine is outside the Google families
  and needs no exception.
- Shown: a "Web" group above the local results: up to two website rows (the
  guessed website below and the engine's website suggestions, with the site's
  own icon, see above), the search for exactly the typed text ("Mit Google
  suchen"), then up to three search suggestions. Return opens the top website
  suggestion only when the engine scores it above the verbatim query
  (`google:suggestrelevance` against `google:verbatimrelevance`, the rule
  Chromium's omnibox uses); otherwise the default stays the local result or
  the search for the typed text. A search suggestion or the guessed website
  is never the default, and a typed URL always stays the default.
- Retention: results live in the window's memory until the bar closes;
  nothing is written to history or disk by the suggestion request itself.

### Guessed website (DNS only)

Search engines often return no website suggestion for a site name such as
"Schnäppchen Fuchs". With the same opt-in and for exactly the input that may
be sent as a suggestion (not in private or guest windows, not for typed URLs,
local scopes, search shortcuts or website-search mode), the command bar turns
the typed words into a host name and checks whether it exists:

- Name: lower case, ä/ö/ü/ß spelled out as ae/oe/ue/ss, other diacritics
  removed, spaces and punctuation dropped; the result must be one valid label
  of 2–63 letters, digits and inner hyphens. URL-shaped or non-Latin input
  gives no guess. A last word that is a known ending (`de`, `com`, `net`,
  `org`, `io`, `eu`, `at`, `ch`, `info`, `shop`, `app`, `dev`) is used as the
  ending; otherwise `<label>.de`, then `<label>.com` (the list is
  `kDefaultGuessTlds` in `command_bar_domain_guess.h`). At most two hosts.
- Lookup: a DNS resolution of those hosts through the profile's network
  context (`network::SimpleHostResolver` on the default storage partition, so
  the user's system or secure DNS settings apply), with a transient network
  anonymization key, 120 ms after the last keystroke, cancelled by the next
  keystroke, given up after 800 ms. No connection is opened and no HTTP
  request is made; the resolver sees the guessed host names.
- Shown: the first host in that order that resolved, as the row
  "schnaeppchenfuchs.de · Website" at the top of the web group; it opens
  `https://<host>/` only when chosen and is never the Enter default. Its icon
  follows the site-icon rule above. The row disappears when the engine names
  the same site or a local row has that host.

### Preview card

Hovering or keyboard-selecting a tab, saved page, history or website row shows
a card next to the bar after 320 ms. It uses only what the browser already
has: an open tab's thumbnail from Chromium's thumbnail pipeline (the
sidebar's `CachedTabThumbnail`; at most a copy of the already rendered
surface), the row's icon and the last visit from the local history. It never
loads a page and makes no request of its own.

A fresh profile has the pref off and sends nothing, so the fresh-profile
budget above is unchanged.

## Developer overrides

Header modifications and CSP/CORS relaxation are explicit developer features.
Rules have stable IDs, scope, active duration, match previews, activity chips,
and a one-action emergency disable. Sensitive headers store only Keychain
references. Logs redact authorization, cookies, tokens, and configured secrets.

## Command bar live preview

When the command bar's preview card opens (after its 320 ms dwell) for a page
the browser has no thumbnail for, such as a website suggestion, the guessed
website or a history entry, Ahoi loads that page in one hidden page per
command bar and shows it at 25 % in the card. The page runs in its own unique
off-the-record profile, so it sends no cookies, credentials or storage of the
user's profile and writes no history; popups, JavaScript dialogs, downloads and
audio are suppressed, and the page never receives input. Moving to another row
replaces the page; closing the command bar destroys it and its profile. The
site therefore sees one anonymous visit for each previewed row.
