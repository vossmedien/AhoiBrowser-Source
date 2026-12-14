# Privacy contract

The default normal profile aims for strong tracking reduction while preserving
ordinary first-party logins, payments, media, extensions, and developer work.
The product ships no usage analytics, engagement pings, remote experiments,
advertising identifier, automatic crash upload, or AI service traffic.

## Default controls

- keep Ahoi's website-compatibility mode enabled by default; stronger
  third-party-cookie enforcement is an explicit global or per-site opt-in
- enable Global Privacy Control in the explicit `Mehr Schutz` mode; the
  compatibility default does not rewrite website requests
- use Chromium's HTTPS-Only mode (`kHttpsOnlyModeEnabled`, balanced mode off)
  without suppressing meaningful certificate errors
- remove an auditable conservative set of known tracking query parameters
- reduce cross-site referrer detail
- disable hyperlink-auditing POST requests from `<a ping>` by default; a user
  or enterprise policy can enable the Chromium preference again
- disable browser advertising APIs not needed for core compatibility
- in `Mehr Schutz`, remove high-entropy architecture, bitness, model, full
  version and platform-version User-Agent client hints from third-party
  subresource requests while retaining low-entropy and first-party hints;
  do not spoof Web APIs or claim anonymity or broad anti-fingerprinting
- retain Chromium Standard Safe Browsing; Enhanced protection is off by default

The two user-facing modes are `Maximale Website-Kompatibilität` and `Mehr
Schutz`. `Mehr Schutz` blocks unpartitioned third-party cookies while preserving
Chromium's CHIPS, Storage Access, explicit exception and enterprise-policy
ordering. A per-origin compatibility override can repair a site without
disabling the sandbox, TLS validation or site isolation. Overrides are visible
and easy to reset.

Neither mode blocks advertising or third-party resource hosts by itself.
Broad request and cosmetic filtering belongs to uBlock Origin as a normal,
visible Chromium extension, so a broken site can be diagnosed and repaired
there and the browser core holds no opaque second blocker. User decision of
9 November 2026 ([ADR 0013](decisions/0013-integrated-ublock-origin.md)): the
pinned uBlock Origin Classic package ships preinstalled and enabled, from the
app bundle and without a network download. Until that is implemented, Ahoi
offers it as a verified one-click install (`EXTENSION_COMPATIBILITY.md`). The
user can disable or remove it; Ahoi does not reinstall it silently.

## Local network devices under HTTPS-Only

Routers, NAS boxes and other devices in the local network stay reachable
without weakening the HTTPS-Only default. Verified on 6 December 2026 on the
installed candidate `dcc5ed18` with a fresh profile:

- A typed `http://` address on a private IP (`http://192.0.2.1/`) or a
  `.local` name with a port (`http://<name>.local:8718/`) first shows
  Chromium's HTTPS-Only warning "Diese Website unterstützt keine
  verschlüsselte Verbindung" with `Weiter zur Website` and `Zurück`. After
  `Weiter zur Website` the page loads over HTTP. Ahoi adds no exception of its own for
  local addresses and never exempts a publicly resolvable name. Verified are
  a private IP and a `.local` name; loopback and `localhost` follow
  Chromium's upstream handling, and link-local, single-label and `.test`
  names were not checked separately.
- An address typed with `https://` never falls back to HTTP. A local device
  without TLS shows a connection error (`ERR_SSL_PROTOCOL_ERROR`); the device
  receives only TLS attempts, never a plaintext request.
- A public HTTP name (`http://neverssl.com/`) shows the same warning, and
  `kHttpsOnlyModeEnabled` stays the profile default.
- A plaintext download from a local address is held as "Unsicherer Download
  blockiert" until the user chooses to keep the file; the kept file is intact.

macOS asks once per app for the "Lokales Netzwerk" permission (System
Settings > Privacy & Security > Local Network) when Ahoi first connects to a
non-loopback local address; loopback and `localhost` need no permission.
macOS binds the decision to the bundle identifier, so a reinstalled or copied
Ahoi keeps an earlier answer. By Apple's design a denial blocks only local
devices, not public sites. The desktop bundle currently carries no
`NSLocalNetworkUsageDescription`, so the system prompt names AhoiBrowser with
Apple's default text. Ahoi Mobile declares its own
`NSLocalNetworkUsageDescription`. By its source, its WebKit tabs upgrade only
known HTTPS hosts (`upgradeKnownHostsToHTTPS`) and load a plain `http://` local
address directly, subject to the iOS "Lokales Netzwerk" permission; this
mobile journey still needs a device run.

## Local and synced data

The exact sync allow/deny lists are machine-readable in
`config/sync-policy.json`. Incognito data is never persisted or synced. HTTP-auth
secrets, passwords, cookies, autofill, site storage, extension storage,
permissions, cache, Keychain values, and secret headers never sync.

On macOS, Ahoi Desktop encrypts cookies, passwords and other OSCrypt data with
a key derived from its own Keychain item, `Ahoi Safe Storage` (account `Ahoi`),
instead of the `Chromium Safe Storage` item that every Chromium build on the
Mac shares (patch 0079). An installation that used the shared item copies its
secret once into the Ahoi item, so existing profiles stay readable; the shared
item is only read, never changed or deleted, and a fresh Mac without it gets
only the Ahoi item. On a Mac where another Chromium build created the shared
item before Ahoi's first start, Ahoi adopts that same secret, so the separate
name alone does not isolate the key there.

History sync defaults to 90 days with 30, 90, 365, and unlimited choices.
Deleting local or synced permitted records creates tombstones so deleted items
do not silently reappear from an offline device.

## Mobile WebKit and private browsing

The Mobile source uses system WebKit rather than a second engine. Normal tabs
use the persistent default website data store. All private tabs in the running
private session share one nonpersistent WebKit store so they can interact like
one private session while remaining separate from normal cookies and site data.
Private tab records are excluded from session restore, history, search,
device-tab publication and sync, and clearing the last private session releases
that store.

Private browsing is not anonymity and does not erase explicit user output. A
download started from a private tab uses that private WebKit session for the
request but writes the chosen result into the app's persistent Downloads
directory. Files selected for upload and items explicitly shared leave the
private browser boundary by user action.

Camera, microphone, combined capture and motion requests are origin-labelled,
default-denied and not copied into an Ahoi permission database. JavaScript
dialogs, file selection and external-app handoff show the initiating origin;
file access additionally requires the system importer. Whether the final signed
app receives, remembers or revokes OS/WebKit permissions as intended must be
verified on physical devices.

## Mobile Privacy Manifest

The app and package source include matching `PrivacyInfo.xcprivacy` manifests.
They currently declare:

- no tracking and no tracking domains;
- browsing history, search history, other user content and device ID as
  unlinked, non-tracking data used for app functionality; and
- UserDefaults accessed-API reason `CA92.1`.

This is a conservative source declaration intended to cover the browser's
local-first records and optional private-CloudKit functionality. It is not a
conclusion that every device-resident value necessarily counts as
"collected" under Apple's current App Store definition, nor is it proof that
the final archive or App Store Connect answers use the right classification.
Release review must reconcile the exact candidate's merged manifest, embedded
SDK manifests, runtime endpoints, retention and account behavior with Apple's
definitions and the submitted privacy answers.

The 2026-08-30 simulator builds and tests do not close that review. A signed
development build was installed and visibly smoke-tested on a physical iPhone
16 Pro Max running iOS 26.6. After an initial lock-related CLI launch rejection,
the host's iPhone device-management/synchronization flow launched the app; this
was unrelated to Ahoi CloudKit sync. The bounded smoke covered cold start,
HTTPS `example.com`, Browser Actions, a new private tab and restoration of the
normal Example tab with the private tab excluded after targeted process
termination. This is useful private-session surface evidence, but it does not
establish complete WebKit storage isolation, endpoint inventory, permission
behavior, archive-manifest correctness or App Store privacy classification.

## Diagnostics

Crash reports remain local unless a future explicitly opt-in, documented,
redacted path passes privacy review. Evidence collection uses synthetic accounts
and must redact URLs, page content, headers, credentials, and profile paths when
they can reveal private information.

The floating navigation surface writes a local-only line to
`~/Library/Logs/AhoiBrowser/navigation-surface.log` when it stays revealed
for more than eight seconds without being pinned (and every 30 seconds while
it remains so). A line holds a timestamp, the active lease names, the focused
view class, counters and the names of visible child widgets; never URLs,
titles or page content. The file is reset above 256 KiB and is never uploaded.
