# Chromium M160 patch ledger

## Byte contract for upstream inputs (1 November 2026, C-1)

`config/patch-upstream-anchors.json` now holds a reviewed `before`/`after`
SHA-256 for all 521 upstream inputs of this stack: the 499 files the series
touches and the 22 upstream files the overlay replaces. `before` is the
pristine blob at the pinned commit, `after` is the composed blob after overlay
and series. Generator:

```sh
python3 tools/patch_anchors.py generate --checkout .work/chromium/src \
  --output config/patch-upstream-anchors.json
```

`python3 tools/patch_anchors.py verify --checkout .work/chromium/src --composed`
fails with the file name when the checkout drifted from the anchors, when a
touched input is unanchored, or when the composed bytes differ from `after`.
`tools/chromium_roll.py preflight` reports the same comparison for its target
and its composed tree under `anchors` and keeps `ready` false on any drift.
Patch application is fuzz-free by construction: `git apply` has no `--fuzz`
option because every context line must match, and
`chromium_roll_git.strict_apply_args()` rejects `-C`, `--unidiff-zero`,
`--ignore-whitespace` and the other relaxation flags.

A roll regenerates the anchors against the new target in the same commit that
flips the pin, and a new patch regenerates them with it: the six privacy and
network patches of 2 November first appeared as nine unanchored inputs, which
`verify` named before the anchors were extended to 469. Evidence for this pin:
`verify --composed` ready with 469 files, `preflight` 108 apply / 0 conflict /
0 drift, `tests/repository/test_patch_anchors.py` 7/7.

## Roll window watch (2 November 2026, C-2)

`tools/upstream_watch.py --once` records exactly one receipt per run under
`artifacts/upstream-watch/`, keeps at most one open candidate and refuses a
milestone switch without `--allow-major`. Scheduling stays an owner step
(launchd); GitHub Actions carry no schedule trigger. Details in
`docs/UPDATES.md`.

## Fail-closed Google request policy (2 November 2026, C-7)

## `0110-ahoi-browser-request-policy.patch`

`0110-ahoi-browser-request-policy.patch` puts the check in the network service,
where the request is refused before a socket opens:
`services/network/url_loader_factory.cc` calls
`ahoi::ShouldBlockBrowserRequest()` and completes with
`net::ERR_BLOCKED_BY_CLIENT`; `services/network/url_loader.cc` evaluates the
same rule again in `URLLoader::OnReceivedRedirect`, so a redirect cannot
smuggle a browser-initiated request onto an unreviewed host. The policy itself
is `overlay/chromium/src/services/network/ahoi_google_request_policy.{h,cc}`.

Redirects: a keep-listed endpoint may follow a redirect inside a Google family
that already holds a keep-listed endpoint. The spellcheck dictionary request to
`redirector.gvt1.com/edgedl/chrome/dict/…` answers `302` with a `Location` on
`rrN---sn-*.gvt1.com` (checked against the live endpoint on 2 November 2026),
so an exact keep-list match would have failed that hop with
`ERR_BLOCKED_BY_CLIENT`. Every other hop is judged like a fresh request, and a
redirect from an unreviewed host into a keep family stays blocked.

Browser-side pages: an initiator counts as page traffic only when it is opaque
(sandboxed frame, `data:` page) or a web scheme (`http`, `https`, `file`,
`blob`, `filesystem`). `chrome://`, `chrome-untrusted://` (the New Tab Page
among them), `chrome-extension://` and `devtools://` are browser-side, so their
requests are judged against the keep-list like any other browser request.

What is never touched: navigations (`RequestMode::kNavigate`), document loads
(`RequestDestination::kDocument` — a typed URL, reload, history navigation and
a sandboxed iframe `src=`), and every request that carries an initiator,
opaque or not (sandboxed iframes and `data:` pages send an opaque one). Only a
request with no initiator at all is a browser-initiated request.

- Keep-list (complete exception set): `clients2.google.com`,
  `edgedl.me.gvt1.com`, `update.googleapis.com` (component updater, CRLSet/CT),
  `safebrowsing.googleapis.com`, `safebrowsing.google.com`, `sb-ssl.google.com`
  (Safe Browsing lists, reports and the client-side download/password reports)
  and `redirector.gvt1.com` (spellcheck dictionaries). Each entry names the
  service it keeps alive; the .80 source was checked for the hosts those
  services use.
- Blocked: every other host in the Google families (`google.com`,
  `googleapis.com`, `gstatic.com`, `googleusercontent.com`, `googlevideo`,
  `gvt1/2/3.com`, `ggpht.com`, `youtube.com`, `ytimg.com`, `doubleclick.net`,
  `google-analytics.com`, `googleadservices.com`, `googlesyndication.com`,
  `googletagmanager.com`, `googletagservices.com`, `withgoogle.com`) and the
  `google.<ccTLD>` / `google.<ccTLD>.<co|com|net|org|…>` country domains, on a
  browser-initiated request. Hosts are lower-cased and trailing dots removed
  before matching, so `x.googleapis.com.` cannot bypass the list.
- Feature exception (7 November 2026): the gate passes the request's
  traffic annotation hash to `ahoi::ShouldBlockBrowserRequest`. Only the
  command bar's opt-in web suggest request
  (`IsCommandBarWebSuggestRequest`: annotation
  `ahoi_command_bar_web_suggest`, no initiator, GET, `CredentialsMode::kOmit`,
  `RedirectMode::kError`, exactly `https://www.google.com:443/complete/search`)
  passes; the keep-list does not grow and every other Google request, the same
  URL without that annotation included, stays blocked. The browser sends it
  only while `search.suggest_enabled` is on and never from an off-the-record
  profile (see `docs/NETWORK.md`).
- Named limit (not claimed as covered): raw TCP/UDP/QUIC sockets (GCM push,
  some component flows) never become a gated URLRequest; covering them needs
  another seam and its own review. WebSocket handshakes are gated since
  `0130`.

`ahoi_google_request_policy_unittest.cc` is a self-contained gtest binary
(`ahoi_google_request_policy_unittest`, its own `test()` target because the
development configuration builds no test targets). It is built and run, not
grepped: it covers navigations, document loads, opaque and ordinary initiators,
the blocked families, trailing dot and case, lookalike hosts, the keep-listed
services and the redirect rule.
`tests/repository/test_browser_request_policy.py` binds the source contract, and
`tools/desktop_e2e/browser_request_policy_journey.mjs` runs the real navigation
path (typed URL, reload, history back, a Google search and a sandboxed iframe)
against the built candidate with a throwaway profile.

## `0105-ahoi-certificate-transparency-enforced.patch`

Ahoi: Certificate Transparency is enforced, as in Chrome. Chromium enforces it only in Google Chrome builds. Adapted from ungoogled-chromium's enable-certificate-transparency-and-add-flag.patch (BSD-3-Clause).

## `0106-ahoi-network-time-off.patch`

Ahoi: the browser doesn't ask Google for the time. Adapted from ungoogled-chromium's disable-network-time-tracker.patch (BSD-3-Clause).

## `0107-ahoi-intranet-redirect-detector-off.patch`

Ahoi: no probes of random hostnames at startup and on network changes. The detector only serves the omnibox's handling of single-word input, which Ahoi's address field does itself. Adapted from ungoogled-chromium's disable-intranet-redirect-detector.patch (BSD-3-Clause).

## `0108-ahoi-autofill-crowdsourcing-off.patch`

Ahoi: Autofill sends no form signatures or field votes to Google's crowdsourcing server. Its predictions come from local heuristics only.

## `0109-ahoi-update-pings-off.patch`

Ahoi: component and extension update checks carry no active-day or roll-call counters, and installs and updates send no event pings.

## Privacy hardening patches (2 November 2026, C-8a to C-8e)

Five independently applicable and revertible patches close unwanted Google
communication in code instead of only auditing it. Each one keeps the series
order and is covered by `tests/repository/test_privacy_patch_contract.py`,
which fails when the patch is missing from the series or does not change the
default it claims to change.

| Patch | Effect |
| --- | --- |
| `0105-ahoi-certificate-transparency-enforced.patch` | Certificate Transparency is on for every branding, not only Google Chrome |
| `0106-ahoi-network-time-off.patch` | The browser asks no Google time service; a wrong clock shows the ordinary certificate error |
| `0107-ahoi-intranet-redirect-detector-off.patch` | No probes of random hostnames at startup or on network changes; the address field handles single-word input itself |
| `0108-ahoi-autofill-crowdsourcing-off.patch` | Autofill sends no form signatures or field votes; predictions come from local heuristics |
| `0109-ahoi-update-pings-off.patch` | Update checks carry no active-day or roll-call counters, and installs and updates send no event pings |

## M160 source roll (13 December 2026, #111)

Chromium Mac Stable `160.0.8195.44` at
`5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6` is the staged arm64 release
(branch 8195, position 1755, fraction 0.005 at discovery). It replaced
`160.0.8195.19` on 19 December. The 158 entries of the initial roll
include Handoff, the automatic PiP opt-out and the bundled extension.

- M160 dispatches browser commands through actions. The uBO action opens
  the dialog directly. Split and window commands keep their action handlers.
- LoginHandler keeps M160's destruction guard. The view can obtain a weak
  reference while the handler owns invalidation. Safe Storage retains M160's
  key-loss and downgrade checks.
- Mac drag registration uses the source view and the new gesture lifecycle.
  Settings and history keep the upstream Lit inputs and device visibility flag.
- GRIT message ids for the product bundles were recomputed with M160 GRIT.
  The media handoff infobar now uses 142 because M160 assigned 141 to iOS.
- The standalone Aperitif helpers are retired. The shared library remains.
  V8 provides relative depfiles upstream. Rust still needs its pinned patch.

This entry describes the source stack. No build or runtime acceptance is implied.

## M159 point roll 159.0.8154.58 (4 December 2026, #111)

Chromium Mac Stable `159.0.8154.58` at `dddaafb376caed960222ec039fe068737c3bb2db`
(branch 8154 position 2442, same branch point, Mac staged rollout at fraction
0.005). `discover --online --allow-staged-rollout` at 2026-12-04T17:15Z chose
`.58`: VersionHistory listed `.59` with fraction 0, so the staged-stable rule
(highest version with a fraction above 0) keeps `.58`. `promote-candidate`
bound it, `hydrate` filled the roll's isolated checkout, and the anchors were
regenerated against the new commit.

Rebase: the `.13` chain (`chain.py build`) was rebased onto `.58 + overlay`
with diff3 and nine patches were re-exported. Only `0009` changes its own
lines: `.58` guards `!web_contents || !extension` upstream in the four
site-access handlers, so the Ahoi `!web_contents` guards are dropped. The other
eight change context only, with hand merges where upstream moved code:

- `0001h`: the auth finalisation runs before the new upstream
  `HasCommitted()` early return, because it handles the uncommitted case and
  clears the pending state.
- `0001k`: upstream removed `contextual_tasks_button()`; the Ahoi
  `extensions_container()` accessor stays.
- `0012`, `0071`: German strings keep both the Ahoi replacements and the new
  upstream messages in ID order.
- `0160`: the re-entry guard is notified before the new deferred exit of auto
  picture-in-picture.

`0001m`, `0073` and `0097` merged without conflict. Preflight against
`dddaafb3`: ready, 155 apply, 0 conflict, 0 already upstream, 0 anchor drift
(`artifacts/e2e/roll-159/preflight-8154-58.json`). The `v8` dependency moved
to `f2f87d77`, which carries the same depfile workaround target bytes. The lean
matrix and bundle measurement now name this pin, but their measured values
still come from the `.13` build until the next measurement.

## M159 roll 159.0.8154.13 (22 November 2026, #111)

Chromium Mac Stable `159.0.8154.13` at `4d790f9eb4c8abe65b8aaa3feba664e7c734ba56`
(branch 8154 position 863, branch point `5abc82b7` position 1739869, Mac staged
rollout at fraction 0.005; user decision of 22 November: 159 even while staged,
fallback `158.0.8127.37` if the rollout drops to 0 before the pin).

Rebase: the 157 chain (overlay plus one commit per series entry) was replayed
onto `159 + overlay` with three-way conflict markers in the roll's own second
tree. A patch is regenerated only where the original no longer reproduces the
result (`artifacts/e2e/roll-159/scripts/chain.py` at `7cda5326`). Structural upstream changes:

- `IDC_OPEN_OTHER_DEVICE_TAB` took `40307`; `IDC_AHOI_UBO_CLASSIC` moved to
  `40380`.
- `TabHelpers` is gone. Its work moved into `TabFeatures`, so `0001i` drops the
  `friend class Browser` from the deleted header.
- `VerticalTabStripRegionView::GetDefaultFocusableChild` was removed upstream.
  `0001k` keeps the override for the Ahoi sidebar and falls back to the base
  class.
- `unpinned_tab_container_view_layout.cc` split into horizontal and vertical
  layouts; `0001l` moves the private-window padding to the vertical file. Split
  removal now compares the removed tab's position with the first remaining tab,
  because upstream detaches the node first and Ahoi splits can hold more than
  two tabs.
- Settings main and menu became Lit (`*.html.ts`); `0001n` ports the Ahoi page
  and menu entry there.
- `0001o` keeps the graceful abort for a missing drag image instead of M159's
  `CHECK`.
- `0071` and later rebrand patches are regenerated with
  `tools/branding/make_rebrand_patch.sh` on the rebased tree.

Rebase onto the 21 November collective (`main` `3c17659c`, 23 November): its
changes to `0001k`, `0001n` and `0047` and the new `0272` and `0273` merged
into the 159 series as text; only `0001n` needed a hand merge (the #109 icon
tiles in `settings_menu.css` next to the Lit menu entry). The whole series of
152 steps then applied strictly onto `159 + overlay` (`chain.py build`), the
export reproduced every patch byte for byte, and the anchors were regenerated.

## M157 roll 157.0.8103.79 (12 November 2026, F0 #56)

Chromium Mac Stable `157.0.8103.79` at `6dc9bc3bdaea5c35ed6d41fceab2f7a3a2227c4f`
(branch 8103 position 1574, branch point `e7baefea` position 1717349, Mac
full rollout). `discover` resolved the record online, `promote-candidate` bound
it in `config/upstream-roll-candidate.json`, and `config/chromium.json` was
flipped in the same change set as the regenerated anchors.

Rebase: the stack was replayed milestone to milestone as a cherry-pick chain
(`156 + overlay` onto `157 + overlay`) with three-way conflict markers, and a
patch was regenerated only where the original no longer produced the same
result. 27 of 114 patches were regenerated: `0001`, `0004`, `0005`, `0009`,
`0012`, `0014`, `0021`, `0030`, `0039`, `0044`, `0047`, `0053`, `0055`, `0061`,
`0067`, `0068`, `0071`, `0073`, `0080`, `0095`, `0096`, `0097`, `0099`, `0101`,
`0102`, `0104`, `0115`. The structural upstream changes behind them:

- M157 removed `static_library("ui")` from `chrome/browser/ui/BUILD.gn`; the UI
  is now fine-grained source sets aggregated by `//chrome/browser:browser`,
  which ends with `sources = []` and has no `allow_circular_includes_from`.
  The Ahoi seams that `0001`, `0014` and `0096` added to the `ui` target moved
  to the `browser` target, and the uBO install dialog moved from `sources +=`
  into its own overlay target `//ahoi/browser/ui/extensions:ubo_install_dialog`.
  Overlay test targets that depended on `//chrome/browser/ui` now depend on
  `//chrome/browser`; `//ahoi/browser/session:session` depends on the new
  `browser_manager_service`, `tab_ui_helper` and `navigator` targets instead.
- `extension_context_menu_model.cc` (`0021`, `0097`) moved to a tab-list lookup
  and a `PageNavigator` for `OpenUrl`; the active-workspace guard keeps its
  place after the delegate fallback, and the upstream `CHECK` on the options
  item is kept.
- `0030` keeps only `SetContextMenuPresentationCallback`; upstream removed
  `BuildFullMenu`.
- `0080` drops `GetGlassFrameTintOpacity` with upstream and keeps the M157
  cache with `are_multiple_profiles_open`.
- `0071` was regenerated as documented below: `make_rebrand_patch.sh`
  (product mode) on the composed 157 tree found seven further macOS-active
  messages that M157 added or reworded (the scheduled-update toast, title
  and body, and four send-tab-to-self sign-in texts); they now say
  "AhoiBrowser" and their German translations moved to the new GRIT ids.
  The `ui` and `extras` modes find no unbranded message in the bundles of
  `0073` and `0074`. Upstream deletions are not resurrected.
- `0001` wraps the Ahoi settings menu entry in `<span class="menu-label">`:
  M157's collapsible settings menu (`settings-refresh-2026`) fades only
  `.menu-label`, so bare text would stay visible in the collapsed menu.
- `0115` appends the Ahoi use counters 9000–9002 after the new M157 values
  6033–6042.
- Found by the first M157 compile, not by `git apply`:
  - `0001` binds the Ahoi startup probe to M157's `LastSessionCallback`
    (read status and replay result instead of `bool read_error`); a restorable
    session still requires no read error per
    `sessions::IsCommandStorageReadError` and a window with tabs.
  - `0001` adds `ToolbarView::extensions_container()` next to the new
    `extensions_container_for_testing()`, so the empty-workspace refresh in
    `BrowserView` keeps calling `UpdateAllIcons`, which the
    `ExtensionsContainer` interface does not expose.
  - `0004` includes `content_autofill_client.h` in `tab_features.cc`
    unconditionally: M157 guards that include with `ENABLE_COMPOSE` while the
    file uses `ContentAutofillClient` regardless, which breaks the lean
    profile with compose disabled.

Composition: **114 apply, 0 conflict, 0 already upstream**, anchors ready;
`tools/patch_anchors.py verify --composed` passes against the regenerated
`config/patch-upstream-anchors.json`.

Repins required by the roll: `config/dependency-build-workarounds.json`
(Chromium commit and the new `rustc_wrapper.py` SHA-256 `233aafbe…`; upstream
only dropped a duplicate import and touched lint comments, the unchanged patch
applies with a one-line offset and no fuzz; V8 `307108153d1e35e6e74528ee55f97b0cd59bf182`, whose
`third_party/inspector_protocol/code_generator.py` is byte-identical to the
workaround target `2d6b7a3f…`) and
`config/macos-entitlements.json` (commit, version and the framework path
patterns; the only entitlement-source change between `156.0.8078.80` and
`157.0.8103.79` is a lint-only `not in` rewrite in `parts.py`, the
entitlement plists are unchanged), and `config/toolchain.json` (GN
`0035961837fb` / `2595`, Siso `b521b230`, Clang
`llvmorg-24-init-7747-g62397f8b-67` with the DEPS archive SHA-256 `7ac4fb2a…`,
verified against the downloaded GCS archive; the clang and lld binary hashes
match the archive contents and the hook-installed checkout; Ninja unchanged).

CVE register: `tests/repository/test_chromium_security_baseline.py` carries the
three Mac Stable notes since 156 (`.38/.39` 212, `.50/.51` 8 listed of 9
announced, `.78/.79` 83) and `docs/control/SECURITY-REVIEW.md` documents each
CVE, including the in-the-wild CVE-2026-125350 fixed in `.51`.

## M156 security roll 156.0.8078.80 (2 November 2026)

Chromium Mac Stable `156.0.8078.80` at `fb096c0011f9d50f0a264a9376420cdea9c421e3`
(branch 8078 position 1705, branch point `c50edc42` position 1706539, Mac ARM64
fraction 1, pinnable). The stable notes of 29 October list 21 security fixes for
this build, including the critical CVE-2026-76024 (memory corruption in
MediaStream) and 20 High/Medium fixes; the previous pin `.74` (27 October)
predates all of them.

Discovery: the online `discover` resolves M157 at fraction 0.005 as the newest
active Stable record. Because M157 is early stable and the owner decision keeps
M156 as the target, the official inputs for `.80` (VersionHistory record,
Chromium Dash, tag, branch head, commit, branch point and `chrome/VERSION`) were
captured for that exact release and passed through the same `discover`
validation and `promote-candidate` binding — `verify-pin-online.sh` PASS.
`config/upstream-roll-candidate.json` keeps the reviewed binding.

Composition: **108 apply, 0 conflict, 0 already upstream** against `.80`
(`artifacts/build/roll-preflight-156.0.8078.80.json`). The byte contract from
C-1 named exactly one drifted input,
`chrome/browser/renderer_context_menu/render_view_context_menu.cc` (upstream
refactored the translate and read-anything menu items, 23 insertions and 16
deletions); no hunk of `0004`, `0059`, `0077` or `0102` overlaps that region, so
the anchors were regenerated for `.80` in the same commit that flips the pin.

Repins required by the roll: `config/dependency-build-workarounds.json`
(Chromium commit; V8 `c9b3cfcab30ace06c21f9b48a0f0a34805e81e9d`, whose
`third_party/inspector_protocol/code_generator.py` is byte-identical to the
workaround target `2d6b7a3f…`, so both patches stay applicable) and
`config/macos-entitlements.json` (commit and version; none of the entitlement
sources changed between `.74` and `.80`).

CVE register: `tests/repository/test_chromium_security_baseline.py` carries the
complete 21-entry list for `156.0.8078.80` in `RELEASE_SECURITY_FIXES` and fails
when a published fix is missing; `docs/control/SECURITY-REVIEW.md` documents each
one.

## M156 security roll 156.0.8078.74 (29 October 2026)

Chromium Mac Stable `156.0.8078.74` at `d331de35ca8ab1358c7a17e4bd41627d55eaef51`
(branch 8078 position 1613, Mac ARM64 fraction 1, pinnable). The stable notes of
27 October list 52 security fixes for this build, including the critical
CVE-2026-118306 (FileSystem memory corruption) and CVE-2026-118331 (FileAPI
input validation); the previous pin `.48` predates all of them.

Discovery: `tools/chromium_roll.py discover` resolves the newest active Stable
record, which was already the M157 early-stable at fraction 0.005. Because the
security deadline applied to the fully rolled M156 patch level, the official
inputs (VersionHistory record for `.74`, Chromium Dash, tag, branch head,
commit and `chrome/VERSION`) were captured for that exact release and passed
through the same `discover` validation and `promote-candidate` binding —
`verify-pin-online.sh` PASS. `config/upstream-roll-candidate.json` keeps the
reviewed binding.

Composition: **100 apply, 0 conflict, 0 manual resolutions.** Only six entries
touch files that changed between `.48` and `.74` (`chrome/browser/BUILD.gn`,
`chrome/browser/chrome_content_browser_client.cc`,
`chrome/browser/extensions/BUILD.gn`) and none of their hunks overlapped. The
series order is unchanged.

Repins required by the roll: `config/dependency-build-workarounds.json`
(Chromium commit, V8 `235050a0df6db2c9d92a419af2b72fbf3b2dd73b`; both workaround
targets and both patch files are byte-identical, `git apply --check` PASS) and
`config/macos-entitlements.json` (commit and version; none of the entitlement
sources `chrome/installer/mac/signing/parts.py`, `chrome/app/*-entitlements.plist`,
`chrome/version.gni`, `chrome/BUILD.gn` changed in `.74`).

Evidence: `build-ahoi.sh dev` produced the ARM64 development bundle, signed and
verified (`verify-built-app.sh` PASS, binary SHA-256 `4dd70f6e…`), stamped
`2170503a`; installed through `install-dev-app.py` with the receipt
`artifacts/install/installed-ahoi-dev-2170503a37be-20261029T111458Z.json`; the
running app reports `AhoiBrowser 156.0.8078.74 (Entwickler-Build) (arm64)`.

## M156 roll 156.0.8078.48 (24 October 2026)

Chromium Mac Stable `156.0.8078.48` at `d0c02bfad08ec92a6ffcf989e53cd995e6381a4c`
(branch 8078 position 1314, Mac ARM64 fraction 1, pinnable) from
`chromium_roll.py discover --online --allow-staged-rollout` (policy
`staged-stable`). Preflight of the M155 stack on the target: 29 apply,
70 conflict, 0 already upstream. The stack was rebased in an isolated sparse
repository (one commit per patch, zdiff3 three-way picks, M156 blobs hydrated
through the guarded `hydrate` path). The 99-entry series order is unchanged.

Real resolutions:

- `0001`: M156 moved the vertical tab controller into
  `vertical_tab_strip_state_controller_impl.cc` (the Ahoi no-op early return
  moved with it); the region view now uses a delegating layout with a
  `content_area_view_`, so the Ahoi sidebar is placed by an Ahoi branch of
  `CalculateProposedLayout()` and the native TabStripView returns to its stock
  content-area slot (`RestoreAhoiTabStripToContentArea`); the separator reorder
  that M156 no longer supports was removed. `IDC_AHOI_UBO_CLASSIC` moved to
  40307 because M156 took 40306 for `IDC_SHOW_TTC_MENU`. The glass frame's
  deferred opaque teardown keeps Ahoi's resolved fallback colour
  (`ahoi_fallback_color_`); M156's `last_is_glass_eligible_` is a plain bool,
  so the appearance refresh re-runs `UpdateBackgroundColor()` instead of
  resetting it. Unload uses M156's `State` machine, split tab restore keeps the
  N-pane path with M156's `WeakPtr<LiveTab>` results, history sync keeps its
  availability guard in the new `TurnOnHistorySync(access_point)`.
- `0065`: the status classification is fixed upstream in M156 with the same
  condition; only the file-open warning log remains.
- `0067`, `0023`, `0039`, `0097`, `0016`, `0030`, `0014`: context and new
  upstream neighbours only.
- `0071`, `0073`, `0074` regenerated with `tools/branding/make_rebrand_patch.sh`
  on the rebased M156 bundles (M156 GRIT; `ui` GRIT defines from the existing
  `out/AhoiDev`): 548 + 13, 54 and 7 messages.

Dependency workaround targets (`rustc_wrapper.py`, V8
`392e4442` `inspector_protocol/code_generator.py`) and the entitlement policy
sources (`parts.py`, `chrome/app/*-entitlements.plist`, `version.gni`) are
byte-identical at the new pins; only commits and versions move.

## M155 patch roll 155.0.8059.80 (14 October 2026)

The fully rolled Mac Stable tag is `43a195105613ac83c21d3f14de279f4a045c7da0`.
The ordered series is unchanged. `0071` needs updated German translation
context: retain the new upstream local-network description and omit its removed
predecessor. All original added/removed patch lines are preserved. The complete
97-patch source preflight passes against the main `8709c45e` overlay; it does not
accept the later combined C14 candidate or its build/runtime/delivery. Exact
sources, tree, original failures and remaining owner gates are in
`artifacts/tests/desktop-c14-chromium-roll-20261014/`.

The subsequent real C14 build found that M155.80's protected
`LoginHandler::GetWeakPtr()` duplicated `0011`'s public Ahoi getter. `0011`
removes only that identical protected block and retains the public weak route,
its lifetime comment, the native factory and all auth gates. The corrected
header exactly matches the original intended patch postimage
`090d75b7935c45c6b8b7f3c4223cff0fe95ef9c2`. Corrected source preflight passes
97/97; compile, visible/runtime and delivery acceptance stay with S1.

## M155 roll (5 October 2026)

Owner decision 5 October 2026: follow Stable during Google's staged rollout
(`rolloutPolicy: staged-stable`, see `docs/UPSTREAM.md`). The stack was
rebased from `154.0.8037.98` (`b859317b`) onto M155 `155.0.8059.26`
(`16c3e55476d3564bea713314b2fff638749ce3e6`, 0.5 % Mac Stable rollout at
discovery) in the isolated sparse repository `.work/chromium-m155-rebase`
(branch `m155b`, one commit per patch, zdiff3 three-way picks). Preflight of
the M154 stack on M155 (target, `chromium_roll.py preflight`): 27 apply,
64 conflict, 0 already upstream; overlay collisions 22 (the same icon files).
Most conflicts were cascades of `0001`; 13 patches needed real resolutions.
First M155 build (candidate ef982afe) compiles, links and stages; all 28
Ahoi unit binaries pass; signed and installed on the build host. Visible
journeys are pending. Both dependency workaround targets (`rustc_wrapper.py`, V8
`82b65fdd` `inspector_protocol/code_generator.py`) and all entitlement policy
sources (`parts.py`, `chrome/app/*-entitlements.plist`, `version.gni`) are
byte-identical at the new pins, so only the recorded commits and versions
move.

### Resolutions

- `0001` M155 passes `IsPrimaryOTRProfileWithRegularParent()` to
  `CookieSettings`, keeps `browser_process` in the extensions deps, adds a
  page-info "See extensions" row (Ahoi's HTTP-auth rows follow it), widens
  split child lists to `TabCollectionNode::ChildViews` and turns tab-restore
  `live_tabs` back into raw `LiveTab*` (Ahoi's n-pane split restore follows).
  `MultiContentsView` keeps M155's `SafeInvoke` sad-tab chain; Ahoi still
  owns the second pane's visibility.
- `0009`/`0021` M155 hoists `web_contents` in the extensions menu model and
  builds browser-initiated `OpenURLParams`; Ahoi's null guards for the
  zero-tab surface stay, the active-tab filter skips a null tab.
- `0012` One German product string M155 dropped is not revived.
- `0022` Zero-tab split seeding stays; the split NTP choice uses M155's
  `IsPrimaryOTRProfileWithRegularParent()`.
- `0050` M155 renamed `SessionStorageNamespace(Map)` to
  `SessionStorageNamespaceHandle(Map)`; the website-session restore map
  follows.
- `0079` M155 dropped `GetPasswordImpl`/`base::expected` from
  `KeychainPassword`; the legacy-item adoption moved into `GetPassword()`
  unchanged in behaviour (a failed legacy lookup returns an empty password,
  never a new random key).
- `0013`, `0016`, `0061` include/list unions only.
- `0001` (after the first build) also restores `friend class Browser;` in
  `TabHelpers`, which M155 dropped; Ahoi's popup overlay adoption needs it.
- `0071`, `0073`, `0074` regenerated with `tools/branding/make_rebrand_patch.sh`
  on the rebased M155 string bundles (GRIT from M155; the `ui` GRIT defines
  from the current `out/AhoiDev` `toolchain.ninja`): 539 + 13, 54 and 7
  messages.


## M154 patch release 154.0.8037.98 (5 October 2026)

Security patch roll on branch 8037 from `154.0.8037.93` (`f89f3a43`) to
`154.0.8037.98` (`b859317b`), fully rolled Mac Stable since 2 October: 84
upstream commits including `[M154] [HiC] Disallow external SVG content
referenced by href`, `[M154] [FedCM] Guard against reentrancy UAF in modal
dialog and desktop view` and the paint cache ID widening; V8
`b3d6849e`, ANGLE and WebRTC revisions moved. Preflight on the target
checkout (`chromium_roll.py preflight`): 91/91 patches apply, 0 conflicts,
0 already upstream, ready. Both dependency workaround targets
(`rustc_wrapper.py`, V8 `inspector_protocol/code_generator.py`) and all
entitlement policy sources are byte-identical at the new pins, so only the
recorded upstream commits move. Build and runtime acceptance follow on the
first `.98` candidate.

## M154 roll (30 September 2026)

The stack was rebased from M153 `153.0.8010.53` onto M154 `154.0.8037.93`
(`f89f3a4363808e117c592adedcf9947882ac3b79`) in the isolated sparse repository
`.work/chromium-m154-rebase` (branch `m154`, one commit per patch) and staged
in `patches/chromium-m154/` before this roll commit replaced the active
series. Preflight of the M153 stack on M154
(`artifacts/build/chromium-roll-preflight-m154.json`, local): 22 apply,
62 conflict, 0 already upstream; overlay path collisions 22 (the same icon
files as on M153). In series order every rebased patch applies with
`git apply --cached --whitespace=error-all` on the M154 base and, with the
overlay, through `tools/compose_overlay.py`. At the roll commit the two new
files that 0079 and 0082 created
(`components/os_crypt/common/ahoi_keychain_password_mac_unittest.mm`,
`chrome/browser/ui/color/DEPS`) moved unchanged into the overlay, so every
active patch is modification-only again. Source acceptance only until the
first M154 build and its unit tests are green.

### Dispositions

- **Dropped: `0018-ahoi-arc-import-web-component-build.patch`.** M154 builds
  the people-page dialogs as Lit `ts_files`; 0013 now puts
  `ahoi_arc_import_section.ts` there directly, which was 0018's only change.
  The series has 83 entries.
- **Rebased with content changes (19):**
  - `0001` M154 finished part of the `Browser` → `BrowserWindowInterface`
    migration and removed `GetBrowserForMigrationOnly()`: live-tab restore,
    popup close, uBO action, Quick Window lookup
    (`FindLastRegularAhoiBrowser`/`ShowAhoiQuickWindow` now take
    `BrowserWindowInterface*`), omnibox click, startup browser tests.
    `kCreateBrowserOnStartupForTests` moved to `ash::switches`;
    `GetLinuxStartupId` also takes the XDG activation token like M154.
    Saved-tab-group bar: M154 passes `visible`; Ahoi masks it on Ahoi
    surfaces. `kGlassFrame` params shrank to `kGlassExpandOnHoverEnabled`.
    The glass widget's `background_view_` is now `glass_background_view_`;
    `last_preferred_color_scheme_` is gone (tint darkness from the theme
    colour). `kVerticalTabsEnabled` default `true` kept on the new
    registration; M154's removed `FeatureDisabled` test is not revived.
    Login handler keeps M154's `PasswordString` conversion.
  - `0004` compose guard next to M154's new `//chrome/browser/indigo` dep.
  - `0013`, `0015`, `0025` import dialog template moved from
    `import_data_dialog.html` to Lit `import_data_dialog.html.ts`
    (same content change).
  - `0014` uBO action calls `chrome::ExecuteCommand(bwi, …)`.
  - `0045` full-window glass uses `glass_background_view_` and hides M154's
    new opaque background view, which would otherwise sit below the milky
    glass and block the desktop.
  - `0050` M154 no longer preselects a `SiteInstance` for restored
    default-partition tabs; only a fixed website-session partition creates
    one.
  - `0067` M154 added its own per-renderer GPC setting
    (`is_global_privacy_control_setting_enabled`,
    `IsGlobalPrivacyControlFeatureAndSettingEnabled`, gated by
    `kGlobalPrivacyControlTest`). Ahoi's `enable_global_privacy_control`
    stays as an OR, so behaviour is unchanged. Convergence candidate: set
    the upstream field and drop most of 0067 after the roll.
  - `0071`, `0073` regenerated with `tools/branding/make_rebrand_patch.sh`
    on the rebased tree (GRIT from the checkout; its Python is identical in
    M153 and M154); M154 has one more password-manager message. `0074`
    regenerated identically.
  - `0080` M154 paints the window area outside the glass with an opaque
    background view and `BrowserFrameViewMac` no longer paints there in glass
    mode. The frame view now returns early only when Ahoi glass is active
    and paints the semantic chrome surface otherwise; the widget colours the
    opaque view with that surface instead of the saturated frame colour.
    `GetGlassFrameTintOpacity` stays removed.
  - `0044`, `0047`, `0052`, `0053`, `0054`, `0058`, `0063` only hunk order
    changed.
- **Context-only (the other 64):** same added/removed lines, new context
  and blob ids.

### Overlay compatibility with M154

- `ahoi/browser/command_bar/quick_window_chromium.cc` called the removed
  `GetBrowserForMigrationOnly()` three times; fixed in the overlay after the
  roll commit.
- `features::IsGlassFrameEnabled()` and `kGlassFrame` still exist.
- Of 659 Chromium headers the overlay includes, none was removed; these 105
  changed between M153 and M154 and are the first places to look when the
  M154 build fails:

```text
base/base_switches.h
base/containers/flat_map.h
base/feature_list.h
base/i18n/rtl.h
base/i18n/time_formatting.h
base/rand_util.h
base/strings/string_util.h
base/supports_user_data.h
base/synchronization/lock.h
base/system/sys_info.h
base/threading/thread_restrictions.h
chrome/app/chrome_command_ids.h
chrome/browser/browser_process.h
chrome/browser/glic/test_support/glic_test_environment.h
chrome/browser/performance_manager/public/user_tuning/user_performance_tuning_manager.h
chrome/browser/profiles/profile_attributes_storage.h
chrome/browser/profiles/profile_manager.h
chrome/browser/profiles/profile_metrics.h
chrome/browser/profiles/profile_selections.h
chrome/browser/profiles/profile.h
chrome/browser/themes/theme_service.h
chrome/browser/ui/browser_commands.h
chrome/browser/ui/browser_element_identifiers.h
chrome/browser/ui/browser_live_tab_context.h
chrome/browser/ui/browser_tabstrip.h
chrome/browser/ui/browser_window.h
chrome/browser/ui/browser_window/public/browser_window_features.h
chrome/browser/ui/browser_window/public/browser_window_interface.h
chrome/browser/ui/browser.h
chrome/browser/ui/color/chrome_color_id.h
chrome/browser/ui/login/login_tab_helper.h
chrome/browser/ui/tabs/features.h
chrome/browser/ui/tabs/tab_enums.h
chrome/browser/ui/tabs/tab_strip_model.h
chrome/browser/ui/thumbnails/thumbnail_tab_helper.h
chrome/browser/ui/views/frame/browser_view.h
chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h
chrome/browser/ui/views/location_bar/location_bar_view.h
chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.h
chrome/browser/ui/views/test/vertical_tabs_browser_test_mixin.h
chrome/browser/ui/views/toolbar/toolbar_view.h
chrome/common/chrome_features.h
chrome/common/pref_names.h
chrome/common/webui_url_constants.h
chrome/test/base/browser_with_test_window_test.h
chrome/test/base/in_process_browser_test.h
chrome/test/base/test_browser_window.h
chrome/test/base/testing_browser_process.h
chrome/test/base/ui_test_utils.h
chrome/test/interaction/interactive_browser_test.h
components/embedder_support/user_agent_utils.h
components/history/core/browser/history_types.h
components/javascript_dialogs/app_modal_dialog_controller.h
components/password_manager/core/browser/password_form.h
components/performance_manager/public/user_tuning/prefs.h
components/permissions/permission_request_manager.h
components/search_engines/default_search_manager.h
components/search_engines/template_url_prepopulate_data.h
components/search_engines/template_url_service.h
components/search_engines/template_url.h
components/signin/public/base/signin_pref_names.h
components/tabs/public/tab_alert.h
content/public/browser/browsing_data_remover.h
content/public/browser/devtools_agent_host_client.h
content/public/browser/navigation_handle.h
content/public/browser/render_frame_host.h
content/public/browser/storage_partition.h
content/public/browser/web_contents_delegate.h
content/public/browser/web_contents.h
content/public/test/mock_navigation_handle.h
content/public/test/navigation_simulator.h
content/test/test_web_contents.h
crypto/aead.h
crypto/hash.h
crypto/keypair.h
crypto/sign.h
extensions/common/extension.h
extensions/common/permissions/permissions_data.h
mojo/core/embedder/embedder.h
net/base/registry_controlled_domains/registry_controlled_domain.h
net/dns/mock_host_resolver.h
net/http/http_request_headers.h
services/network/public/cpp/simple_url_loader.h
sql/database.h
third_party/blink/public/common/renderer_preferences/renderer_preferences.h
ui/base/l10n/l10n_util.h
ui/base/ui_base_features.h
ui/color/color_id.h
ui/color/color_provider_key.h
ui/compositor/layer.h
ui/events/event_constants.h
ui/events/gesture_event_details.h
ui/native_theme/native_theme.h
ui/views/accessibility/view_accessibility.h
ui/views/background.h
ui/views/bubble/bubble_dialog_delegate_view.h
ui/views/controls/textfield/textfield.h
ui/views/controls/webview/webview.h
ui/views/focus/focus_manager.h
ui/views/layout/fill_layout.h
ui/views/view_decoration.h
ui/views/view.h
ui/views/widget/widget_delegate.h
ui/views/widget/widget.h
ui/views/window/dialog_delegate.h
```

### `AddToNewSplit` pivot (after build 59)

M153's `TabStripModel::AddToNewSplit(indices, …)` always added the active
tab as the pivot. M154 adds it only for a single index; with two or more,
`indices[0]` is the pivot and only the given indices form the split. Ahoi
lifted the index limit to four panes in `0001`, so every multi-pane caller
now passes the intended pivot first: the Arc split runtime (overlay), the
`0001` `TabStripModelTest`/`MultiContentsViewBrowserTest` cases, the
overlay `SplitLayoutMenuBrowserTest` cases and upstream `DuplicateSplit`
in `browser_commands.cc` (new `0001` section; `0022`, `0076`, `0087`
carry only the new blob ids). Single-index callers are unaffected.

## `0088-ahoi-retain-split-pane-hosts-on-close.patch`

- **Owner:** Desktop, SPLIT-04/07/18 and the M154 lifecycle journey.
- **Change:** shrink a split by moving the surviving native pane hosts,
  retaining their WebContents bindings. Only obsolete hosts are cleared.
  Unsplit likewise retains the active host before hiding the others. This
  avoids detaching and reattaching live pages inside a synchronous model
  removal notification, where native focus can re-enter the binding path.
- **Safety:** the overlap checks remain for genuine new bindings. No new
  WebContents, tab, session owner or split representation is introduced.
- **Test:** `SplitLayoutMenuBrowserTest.
  FocusedPaneCloseRetainsLiveHostsUntilOnePane` closes middle, last and first
  focused panes from four to one and checks membership, unique visible
  bindings, retained hosts and empty hidden hosts. Pinned-Clang source
  checks pass; browser execution and installed acceptance remain pending.
- **Rebase/removal:** follows 0008; drop when upstream retains pane hosts
  during multi-pane shrink/unsplit. The patch modifies only BrowserView and
  MultiContentsView.

## `0087-ahoi-split-reload-active-pane.patch`

- **Owner:** Desktop (SPLIT-18 / SPLIT-37, split-matrix journey
  `reloadTargetsActivePane`, build 58).
- **Change:** `ReloadInternal` in `chrome/browser/ui/browser_commands.cc`
  treats the whole active split as one UI tab. Upstream compares the
  selection size with 2 for a split tab, because its splits have two panes
  and both are selected. Ahoi splits have up to four panes, all selected,
  so a three- or four-pane split looked like a multi-tab selection and
  ⌘R reloaded every pane. The comparison now uses the active split's pane
  count from `GetSplitData(...)->ListTabs()`.
- **Safety:** two-pane splits and unsplit tabs keep upstream behaviour; a
  real multi-selection beyond the active split still reloads every selected
  tab.
- **Tests:** `ahoi_split_layout_browsertests`
  (`SplitLayoutMenuBrowserTest.ReloadInThreePaneSplitReloadsOnlyActivePane`).
- **Rebase/removal:** drop once upstream counts the split's panes; 0022
  and 0076 touch the same file in other functions.

## `0086-ahoi-pip-pages-cannot-freeze.patch`

- **Owner:** Desktop (Crest review 2026-09-29, b76bdf46..6038460e,
  Crest 6038460e).
- **Change:** new `CannotFreezeReason::kPictureInPicture` (last entry, now
  `kMax`) with the string "has Picture-in-Picture" in
  `public/freezing/cannot_freeze_reason.h` and
  `freezing/cannot_freeze_reason.cc`.
  `FreezingPolicy` sets it in `OnPageNodeAdded` from
  `PageNode::HasPictureInPicture()` (a page can be created with
  `PagePropertyFlag::kHasPictureInPicture`) and in a new
  `OnHasPictureInPictureChanged` override via `OnCannotFreezeReasonChange`.
  Stock M153 never looked at PiP, so a muted or paused PiP video in a
  background tab froze under Battery Saver CPU freezing or a collapsed tab
  group's freeze vote, and the PiP controls stopped responding.
- **Safety:** the reason is in `CannotFreezeReasonSet::All()`, so it blocks
  voting, Battery Saver and infinite-tabs freezing alike; while set, a
  frozen page is unfrozen like for WebRTC. The freezer itself is not
  touched (unlike Crest's `Freezer::MaybeFreezePageNode` hook), so the
  policy's frozen state stays truthful. UKM `FreezingEligibility` gets no
  new field. A controllable MediaSession is not covered: performance
  manager has no MediaSession signal in M153.
- **Tests:** `components_unittests`
  (`FreezingPolicyTest.FreezeVoteWhenPictureInPicture`,
  `FreezingPolicyTest.EntersPictureInPictureWhenFrozen`,
  `FreezingPolicyTest.InitiallyPictureInPicture`).
- **Rebase/removal:** trivial; no other patch touches
  `components/performance_manager`. Upstream adding its own enum entries
  after `kWebUI` only moves the hunk.

## `0085-ahoi-rebindable-fixed-shortcuts.patch`

- **Owner:** Desktop (DoD "Tastenkürzel/MRU": Quick Window, Undo, command
  bar and Save rebindable).
- **Change:** in `browser_view.cc/.h` only. The four commands 0058 left
  fixed now run through `HandleAhoiShortcutCommand` and the catalog's
  `ShortcutRegistration`: the hard-coded ⌘Z and ⌥Space registrations and
  their `AcceleratorPressed` blocks are gone. `AhoiQuickWindowGlobalShortcut`
  holds the bound key (`SetAccelerator`) instead of a fixed ⌥Space. New
  `ApplyAhoiAppWideShortcuts()` (on binding changes and window activation)
  moves the key equivalents of the main-menu items Open Location
  (`browser.command-bar`, ⌘L), New Tab (`browser.command-bar-new-tab`, ⌘T)
  and Bookmark This Tab (`tab.save`, ⌘D) through overlay
  `ahoi/browser/navigation/keyboard_shortcut_platform_mac`, and re-registers
  the system-wide Quick Window hotkey.
- **Safety:** defaults unchanged. Chromium resolves main-menu keys from the
  live NSMenu, so the key, its dispatch and its menu display move together
  and the old key is free; mouse clicks on those items keep Chromium's
  commands, and `BrowserNativeWidgetMac::ExecuteCommand` (0001) still maps
  keyboard Open Location / New Tab / Bookmark to the command bar and Save.
  App-wide state follows the most recently activated window's Profile.
  Sidebar Undo returns false with nothing to undo, so native Undo keeps ⌘Z.
- **Tests:** `ahoi_navigation_unittests` (`KeyboardShortcutsTest.*`,
  `ShortcutRegistrationTest.*`, `KeyboardShortcutPlatformMacTest.*`),
  `ahoi_settings_private_unittests` (`ShortcutSettingsModelTest.*`);
  guarded build, then `tools/desktop_e2e/keyboard-shortcuts-journey.sh`
  on the exact candidate.
- **Rebase/removal:** medium; context follows 0058's `LoadAccelerators`,
  `AcceleratorPressed` and `HandleAhoiShortcutCommand` hunks and 0001's
  Quick Window class. Removing it needs the overlay catalog's
  `rebindable=false` for the four commands back.

## `0084-ahoi-arc-imported-visit-source.patch`

- **Owner:** Desktop, Arc-history worker `e5fbc1f3`.
- **Change:** minimal M155 port of the original five upstream paths. Adds
  `SOURCE_ARC_IMPORTED=8`, its VisitSourceFromInt case and the
  `AhoiArcHistoryImport` SQL tag after 0001's existing `AhoiTabTree` context.
  `CommitForAhoiImport()` reports the actual singleton transaction commit
  and successful successor transaction; no overlay/nested SQL transaction.
  Arc-specific AddPagesWithDetails failures omit URLs from diagnostics.
- **Safety:** only one serialized HistoryDBTask calls the commit seam. Exact
  visit/URL rollback and Prepared/Committed journals live in the Arc overlay;
  normal HistoryBackend callers and existing import-source values retain
  their behavior. No URLs or titles enter UI, journals or sync.
- **Source checks:** applies to the five pinned M155 files with 0001's known
  SQL-tag addition. This is not a complete stack apply/build or runtime pass.
- **Acceptance:** Root builds the combined candidate, exercises history-only,
  combined, replay, isolated targets, exact rollback and prepared recovery,
  then runs focused native checks and a separate native review. See the
  [source handoff](../../docs/reviews/2026-10-07-arc-history-m155-handoff.md).
- **Rebase/removal:** medium; tied to M155 HistoryBackend's owned singleton
  transaction, AddPagesWithDetails and VisitDatabase. Remove only together
  with the Arc history overlay and its argument-11 callers.

## `0083-ahoi-command-bar-key-hints.patch`

- **Owner:** Desktop (design spec 2026-09-29, command bar footer).
- **Change:** three strings for the command bar footer's key hints,
  `IDS_AHOI_COMMAND_BAR_HINT_SELECT` / `_OPEN` / `_CLOSE` ("Select" /
  "Open" / "Close"; German "Auswählen" / "Öffnen" / "Schließen"), next to
  `IDS_AHOI_COMMAND_BAR_CURRENT_TAB` in `generated_resources.grd` with the
  same meaning, plus their `de` and `en-GB` translations. The keycaps
  (↑ ↓ ↵ esc) are symbols in overlay
  `ahoi/browser/command_bar/command_bar_decorations.cc`, not strings.
- **Safety:** strings only.
- **Tests:** `tools/check_ahoi_translations.py` on a patched checkout;
  `ahoi_command_bar_unittests` builds the footer.
- **Rebase/removal:** trivial; numbered 0083 so 0081/0082 keep their
  planned numbers. It touches only resource files, so its position in
  `series` after 0080 is free.

## `0082-ahoi-color-mixer.patch`

- **Owner:** Desktop (design spec 2026-09-29, "Typografie, Palette und
  Zustände").
- **Change:** `AddChromeColorMixers` calls overlay
  `ahoi::appearance::AddAhoiColorMixer` after the Material mixers and
  before the native and custom-theme mixers. `chrome_color_id.h` gains
  `kColorAhoiFrame`, `kColorAhoiWebSurface`, `kColorAhoiSelection` and
  `kColorAhoiDisabled`. `//chrome/browser/ui/color:mixers` depends on the
  small overlay target `//ahoi/browser/ui/appearance:ahoi_color_mixer`
  (only `:opaque_palette`, `//ui/color`, `//skia` and this directory's
  `:color_headers`, so no cycle); `chrome/browser/ui/color/DEPS`
  allows its header (a new file, overlay-owned since the M154 roll).
- **Mapping:** with no user main colour (incl. grayscale), no custom or
  policy theme, normal contrast and no forced colours, the opaque palette
  sets the sys ids `kColorSysPrimary`/`OnPrimary`, `StateFocusRing` (=
  primary), `TonalContainer`/`PrimaryContainer` (selection) with their
  `On*` ids (primary text), `OnSurface`, `OnSurfaceSubtle`, `Divider`,
  `Error`, `StateDisabled` and `StateRipplePrimary` (accent at 12 %). No
  `kColorRef*` id is touched. Ids that earlier mixers derive from
  `kColorSysPrimary` follow, because recipes resolve against the final
  mixer. Otherwise only the Ahoi ids are defined, from the active sys
  colours; Chromium's values stay untouched.
- **Safety:** colours only. On macOS this replaces the system keyboard
  focus colour with the spec accent unless a user colour is set; the
  native Mac mixer still owns text-highlight colours.
- **Tests:** `ahoi_appearance_unittests` (`AhoiColorMixerTest`: light,
  dark, user colour, grayscale, high contrast, custom theme).
- **Rebase/removal:** easy; the hook is one call, one include, one GN dep
  and four ids at the end of `COMMON_CHROME_COLOR_IDS`. Removing it
  requires dropping the `kColorAhoi*` users first.

## `0081-ahoi-http-auth-dialog-spec-style.patch`

- **Owner:** Desktop (design spec 2026-09-29, reference
  `06-http-auth-*.png`).
- **Change:** `LoginHandlerViewsDialog` gets the shared Ahoi dialog frame
  through two static `LoginView` hooks: `ApplyAhoiDialogFrame` (480 wide,
  radius 18, 24 padding; overlay `ahoi::dialog_style::ApplyDialogFrame`)
  before the widget exists and `ApplyAhoiDialogChrome` (20/25 semibold
  title, 32-high buttons) after. `LoginView` drops its own dialog insets,
  spaces sections 16 apart with hairlines, gives the username and password
  fields 36-high spec focus rings, and shows the saved accounts as radio
  rows under "Saved accounts" (`IDS_LOGIN_DIALOG_SAVED_ACCOUNTS`), all
  accounts in `ahoi::SelectSavedAccountMenuEntries` order, the chosen one on
  the opaque selection surface. Choosing a row fills both fields exactly
  like choosing it from the username menu; typing a saved name checks its
  row. The save choice moves below the fields. The saved accounts load
  after the web-modal widget was sized and it does not autosize, so
  `LoginView::FitDialogToContents` re-applies the dialog host's desired
  bounds whenever the rows or account actions change; otherwise BoxLayout
  truncated the last section, the save choice, to zero height (build 51:
  a second account and a password update were never saved).
  `ApplyAhoiDialogChrome` refits the same way once it has grown the title
  and button row of the already sized widget; before, the frame cut the
  last section, the password field, at its lower border. `login_view` gains
  `//ahoi/browser/ui:dialog_style`, `:visual_style` and `//ui/accessibility`;
  `chrome/browser/ui/views/DEPS` allows the two headers for `login_view.cc`.
- **Safety:** presentation only. Rows are rebuilt only when the saved
  accounts change (load, make preferred, delete), never inside a row's own
  callback. Password filling, preferred/delete and the save decision keep
  their existing paths; incognito still loads accounts only on the explicit
  button; subresource prompts still show no account controls.
- **Tests:** covered by the existing HTTP auth browser tests and the
  installed HTTP auth journey (`save_second`, `store_two_accounts`,
  `update_no_duplicate`, `auth08_update_persisted` need a visible, hittable
  save choice once saved accounts exist); visual acceptance against the
  reference.
- **Rebase/removal:** medium; `login_view.cc` also carries 0001, 0011 and
  0078. Generated against those; `login_handler_views.cc` carries 0001.

## `0080-ahoi-milky-liquid-glass-backdrop.patch`

- **Owner:** Desktop (DoD 6 Liquid Glass, rated RED by the owner: Glass ON
  changed mainly the Sidebar instead of a milky browser backdrop).
- **Change:** `BrowserNativeWidgetMac` tints the full-window
  `NSGlassEffectView` through its own `tintColor` with the milky colour from
  overlay `ahoi::appearance::ResolveNativeBackdrop` (theme surface lifted
  toward white; light 42%, dark 40%) and lowers the NSWindow foundation to
  30% of that milk. The former tint `NSView` was an arbitrary glass subview,
  whose z-order AppKit does not guarantee; it is now the glass `contentView`
  and stays clear. Chromium's `GetGlassFrameTintOpacity` (dark cap 0.90) is
  removed. `BrowserFrameViewMac` paints transparent only when
  `GlassFrameService` eligibility **and** Ahoi's `GlassPolicy` (Glass
  setting, Reduce Transparency, Increase Contrast, power) allow glass; its
  opaque path paints the same semantic chrome surface as the widget's opaque
  NSWindow, fixing the undefined/saturated frame at Glass OFF. DEPS allows
  `browser_frame_view_mac.mm` to include `ahoi/browser/ui/appearance`.
- **Safety:** WebContents stays an opaque sibling above the glass; no
  hit-testing, sandbox, permission or profile ownership changes. The glass
  view keeps `hitTest:` returning nil. Chromium's one-glass-window limit
  (`kMaxGlassWindows`) and fullscreen/extension-theme exclusions stay.
- **Tests:** policy matrix in `ahoi_appearance_unittests`
  (`glass_material_unittest.cc`); installed journey
  `tools/desktop_e2e/glass-appearance-journey.sh`. Visual acceptance is the
  owner's.

## `0079-ahoi-own-safe-storage-keychain-item.patch`

- **Owner:** Desktop (crest-hardening handoff 148). Ahoi used Chromium's
  default OSCrypt Keychain item `Chromium Safe Storage` / `Chromium`, so
  every Chromium build on the Mac shared its cookie and password key,
  guarded only by the Keychain ACL.
- **Change:** `components/os_crypt/common/keychain_password_mac.mm`, the
  single M153 reader of the item (OSCrypt async's `KeychainKeyProvider` goes
  through `KeychainPassword`; there is no sync backend any more), names the
  non-Chrome-branded item `Ahoi Safe Storage` / `Ahoi`. When that item is
  missing, `GetPasswordImpl` first reads the legacy item: if it exists, its
  exact bytes are added as Ahoi's item and returned, so the derived key,
  `Secure Preferences` MACs, cookies, passwords and extensions stay valid;
  otherwise a random secret is created as upstream does.
- **Safety:** the legacy item is only read, never updated or deleted. A
  failed copy still returns the legacy secret and the next start retries;
  a legacy lookup error other than "not found" (for example a denied
  prompt) returns an error instead of minting a new key that would orphan
  existing data. An unreadable Ahoi item never falls through to the legacy
  item. Chrome branding keeps its item and skips the migration.
- **Tests:** `components_unittests`
  `--gtest_filter='AhoiKeychainPasswordTest.*:KeychainPasswordTest.*'`
  (new `ahoi_keychain_password_mac_unittest.mm`, overlay-owned since the
  M154 roll, an in-memory keychain
  subclassing `crypto::apple::FakeKeychainV2`; no real Keychain access).
  Visible: an existing dev profile keeps cookies, saved passwords and
  extensions across the upgrade; a fresh profile leaves `Chromium Safe
  Storage` untouched.
- **Rebase/removal:** low; two hunks in `keychain_password_mac.mm`, one
  comment in the header, one test source and one dep in
  `components/os_crypt/common/BUILD.gn`. No other patch touches these files.

## `0078-ahoi-http-auth-full-saved-account-list.patch`

- **Owner:** Desktop (HTTP auth, AUTH-03/AUTH-06; defect found on installed
  build 50). The login dialog's username field is a Views
  `EditableCombobox` created with `filter_on_edit=true`, which lists only
  items starting with the field's text. Because `OnSavedCredentials`
  prefills the preferred account, and a failed attempt keeps the typed
  name, the arrow menu showed that one account and hid the others until the
  field was cleared.
- **Change:** `LoginView` creates the combobox with `filter_on_edit=false`
  and filters its own `SimpleComboboxModel`: `RefreshSavedAccountModel`
  asks `ahoi::SelectSavedAccountMenuEntries` (overlay
  `ahoi/browser/http_auth/http_auth_saved_account_menu.{h,cc}`, new
  `:saved_account_menu` source set, only `//base` and `//base:i18n`) and
  `OnUsernameChanged` refreshes it; the combobox updates its menu after that
  callback, as upstream intends. An empty field or one naming a saved
  account (case folded, surrounding whitespace ignored) lists every account
  in preferred order; other text narrows by case-folded prefix; a new name
  lists nothing. `//chrome/browser/ui/views:login_view` gains that one dep.
- **Safety:** only the menu contents change. Filling the password, the
  preferred/delete actions and the update label still require the exact
  saved username (`FindSavedCredential`); nothing is chosen or submitted
  automatically, and incognito still loads accounts only on the explicit
  "use saved account" gesture.
- **Tests:** `ahoi_http_auth_unittests`
  (`http_auth_saved_account_menu_unittest.cc`) and
  `tools/desktop_e2e/http-auth-journey.sh`, whose account menu now opens
  with the arrow button without clearing the prefilled name, on the exact
  candidate.
- **Rebase/removal:** low; four hunks in `login_view.cc` (0001, 0011) and
  one dep line in `chrome/browser/ui/views/BUILD.gn`. Regenerate against a
  checkout with patches 0001–0077 applied.

## `0077-ahoi-peek-original-request-and-blank-links.patch`

- **Owner:** Desktop (Crest adoption A1 and A4, Crest 02b7f9d6 and
  351237e3). Three hunks in files that 0059 and 0061 already touch, no new
  GN dependency:
  - `RenderViewContextMenu::ExecuteCommand` previews the link with the
    request "Open link in new tab" would send: `CreateReferrer` (frame URL
    under the menu's referrer policy, so `rel=noreferrer` stays silent),
    `frame_origin` as initiator (the iframe, not the main frame) and
    `started_from_context_menu`.
  - The Shift-click block of `BrowserWebContentsDelegate::OpenURLFromTab`
    passes `PeekRequest::FromOpenURLParams(params)`, the page's own referrer
    and initiator, instead of the bare URL.
  - `BrowserWebContentsDelegate::AddNewContents` offers a
    `NEW_FOREGROUND_TAB` from a source to
    `PopupOverlayController::TryAutoPeekNewWindow`, after the `NEW_POPUP`
    overlay branch. On success the overlay owns that same WebContents and
    content loads the link into it once, with its referrer and initiator.
- **Safety:** `PopupOverlayController::ShowPeek` no longer substitutes the
  opener's URL and origin with a fixed policy; it re-sanitizes the request's
  referrer under its own policy. The command bar's Shift+Return previews
  like the omnibox (no referrer, no initiator, typed/generated transition),
  and auto-Peek copies the cancelled navigation's referrer and initiator
  and skips the preview if the page changed document meanwhile. The new
  window branch needs the opt-in `ahoi.peek.auto_from_saved_pages`, a user
  gesture, a window without opener (`window.open()` and `rel=opener` keep
  their tab), a plain last input on the source page (Cmd+Shift-click also
  arrives as a foreground tab; `LinkPeekInputTracker` tells them apart), a
  saved, not temporary, source page, another site and an overlay that can
  host it; everything else falls through to `chrome::AddWebContents`.
  The hunk also passes `window_features`: on macOS in browser fullscreen
  Chromium has already turned a `NEW_POPUP` into a `NEW_FOREGROUND_TAB`,
  and popup or size features keep such a window a tab. Sign-in, payment
  and passkey targets (`ClassifyPopupForOverlay`) keep the tab too, and a
  later fallback of an adopted link reinserts it as the foreground tab,
  never as a popup window.
  Script `window.open(url, "_blank", "noopener")` from a click is still
  indistinguishable from a link and previews too, as in Crest.
- **Tests:** `ahoi_popup_unittests` (`link_peek_unittest.cc`,
  `link_peek_input_unittest.cc`), `ahoi_popup_overlay_browsertests`
  (`popup_overlay_peek_browsertest.cc`: Referer and Sec-Fetch-Site per entry
  point, new-window adoption and the tab cases, including a `/login`
  target and popup features) and the extended
  `tools/desktop_e2e/link-peek-journey.sh` on the exact candidate.
- **Rebase/removal:** low; regenerate after 0059 and 0061 against a
  checkout with patches 0001–0074 applied.

## `0076-ahoi-tab-stepping-follows-sidebar.patch`

One tab strip backs every Workspace of a window, so Chromium's next/previous
tab (`⌃⇥`, `⇧⌘]`/`⇧⌘[`, `⌃PageDown`/`⌃PageUp`) and `⌘1`…`⌘9` stepped
through other Workspaces' tabs and switched the Workspace, against the
master contract ("andere Workspaces dürfen nicht versehentlich aktiviert
werden"). `SelectNextTab`, `SelectPreviousTab`, `SelectNumberedTab` and
`SelectLastTab` in `browser_commands.cc` now first ask the window's Ahoi
sidebar host (new `BrowserView::GetAhoiSidebarHost`) for the target. It walks
the sidebar's tab stops of the active Workspace (Crest dad3abad, overlay
`ahoi/browser/ui/sidebar/sidebar_tab_stops.{h,cc}`): saved rows, then
temporary rows; a split is one stop entered at its first pane; rows inside a
collapsed folder are skipped, and a tab shown from there steps from the
folder's position; stepping wraps. When the host owns the command but has no
other stop, nothing happens instead of falling back to the strip. Windows
without an Ahoi sidebar (private, app, popup) keep Chromium's strip order.
The MRU commands (`CycleToMruTab`, Ahoi's `⌃⌥⇥`) are unchanged. Cmd+scroll
(0011) uses the same order through `ResolveRelativeBrowserRuntimeTab`.

## `0075-ahoi-browsing-data-website-session-partitions.patch`

Adoption review A2 (crest 87d89354): "Delete browsing data" left the logins
and site storage of Workspaces with their own website sessions untouched,
because `BrowsingDataRemover` clears only the default partition when the
filter names none. `ChromeBrowsingDataRemoverDelegate::RemoveEmbedderData`
now forwards such a removal, next to the Isolated Web App fan-out, to Ahoi's
`RemoveWebsiteSessionPartitionData`: a copy of the filter scoped to each
existing own website-session partition and only StoragePartition data types.
A partition that is neither loaded nor on disk is skipped, so clearing never
creates one, and retired contexts are left to the Workspace deletion. The
directory check runs off the UI thread under a new tracing task
`kAhoiWebsiteSessions` (48, with its `enums.xml` label and histogram
variant), which ends once the removals are queued. Site settings'
`RemoveNonModelData` (per-site and site-group "Delete data") also removes
the same hosts' unpartitioned data from the own partitions on macOS, through
a `BrowsingDataModel` of each partition, so sibling subdomains are kept.
`RemoveAndReply` callers hear "done" before the queued partition removals
finish, and clearing on exit is best effort there (known gap, see
`docs/WORKSPACE_SESSIONS.md`). BUILD
deps: `//ahoi/browser/session:website_session_browsing_data`. Tests:
`website_session_browsing_data_unittest.cc` in `ahoi_session_unittests`.

## `0074-ahoi-extension-and-privacy-product-name-strings.patch`

Generated by `tools/branding/make_rebrand_patch.sh ... extras`: the same
rebranding for `extensions_strings.grd` (with
`extensions_chromium_strings.grdp`) and `privacy_sandbox_strings.grd`. 7
macOS-active messages: the external extension/app/theme install warnings
("may change the way Chromium works"), their "Remove from Chromium" button
and the incognito third-party cookie
note ("When you're in Incognito mode, Chromium blocks …"), in English and
German. Build 47's `de.lproj/locale.pak` still showed these after 0073; what
remains named Chromium there is attribution ("Die Chromium-Autoren", the
open source project). Regenerate like 0073 with patches 0001–0073 applied.

## `0073-ahoi-ui-product-name-strings.patch`

Generated by `tools/branding/make_rebrand_patch.sh ... ui`. The 0071
rebranding for the two general UI bundles, `generated_resources.grd` and
`components_strings.grd` with all their (nested) parts: 53 macOS-active
messages that name the product "Chromium", such as "Chromium neu starten" on
the password manager's Keychain card, the sad-tab restart hint, the SSL and
clock interstitials, the management notices and the search engine choice
dialog, and Ahoi's own uBO installer, HTTP authentication and cookie
messages, now say "AhoiBrowser", in English and German. Build 46 still showed
61 such "Chromium" strings in `de.lproj/locale.pak`. Messages are selected
with the exact GRIT defines of the `out/AhoiDev` GRIT action, read from its
`toolchain.ninja`, so the set matches what macOS ships. Attribution, license
and "Chromium OS" texts stay unchanged; other locales show English for these
messages, as with 0071. Regenerate after a Chromium roll on the rolled
checkout with patches 0001–0072 applied and a configured `out/AhoiDev`.

## `0072-ahoi-quick-window-focus-location.patch`

The Quick Window is a trusted popup without a location bar, so Chromium keeps
`IDC_FOCUS_LOCATION` disabled there and macOS never dispatches `⌘L`: only
`⌘T` opened Ahoi's command bar in it (quick-window journey, build 45).
`BrowserNativeWidgetMac::ValidateUserInterfaceItem` now enables the item for
popups with a toolbar; the existing keyboard route in `ExecuteCommand` opens
the command bar. Normal web popups already have the command enabled; a
mouse click on the menu item still reaches Chromium's disabled command and
does nothing.

## `0071-ahoi-product-name-strings.patch`

Generated by `tools/branding/make_rebrand_patch.sh` (engine
`tools/branding/rebrand_messages.py`). Every message of `chromium_strings.grd`
(with `settings_chromium_strings.grdp`) and `components_chromium_strings.grd`
that GRIT keeps for macOS and names the product "Chromium" now says
"AhoiBrowser", in English and in the German translation: the app menu
(`IDS_PRODUCT_NAME` feeds "About/Hide/Quit $1", so "AhoiBrowser beenden" as
the master contract requires), window and task manager titles, the crash
restore prompt and settings texts. Changing an English source changes its
GRIT fingerprint, so the tool recomputes old and new ids with the checkout's
GRIT and moves each German translation to the new id. Attribution and
license texts ("The Chromium Authors", the open source project link,
chromium.org) and the other product "Chromium OS" stay unchanged. Other
locales keep Chromium's ids and show the English text for these messages;
Ahoi's own strings are English/German only as well. Regenerate after a
Chromium roll by running the script on the rolled checkout with patches
0001–0070 applied.

## `0070-ahoi-developer-hard-reload-string.patch`

Adds `IDS_AHOI_DEVELOPER_HARD_RELOAD` ("Reload without cache" / "Ohne Cache
neu laden") for the developer toolkit's hard-reload action (DEV-08), next to
the other toolkit strings, with its German translation.

## `0069-ahoi-german-http-auth-and-navigation-strings.patch`

Adds the German translations that were missing for 15 Ahoi strings: the HTTP
authentication account manager (editor, show/copy/hide password, security
notice, system authentication prompt and status messages) and the accessible
name of the floating navigation's reveal target ("Adressleiste einblenden").
Found by computing the GRIT message ID of every `IDS_AHOI_*` message and
checking it against `generated_resources_de.xtb`; the other 403 were present.
Only the German translation bundle changes.

## `0068-ahoi-gpc-tab-helper-seam.patch`

From crest handoff 070. Registers Ahoi's `GpcRendererPreferenceTabHelper` in
`TabFeatures` next to `DeveloperProfileTabHelper`. The helper sets
`RendererPreferences.enable_global_privacy_control` from the privacy mode of
the primary main frame's navigation and syncs the renderer preferences.

## `0067-ahoi-renderer-preferences-global-privacy-control.patch`

From crest handoff 070 (design 066). Upstream Global Privacy Control is a
process-global Blink feature. This adds a per-WebContents
`RendererPreferences.enable_global_privacy_control`, plumbed like
`enable_do_not_track`: `Sec-GPC` in `RenderFrameImpl::FinalizeRequestInternal`,
both worker fetch contexts and browser-initiated resource requests, and
`navigator.globalPrivacyControl` through `ContextEnabled` (bindings expose a
member when either `RuntimeEnabled` or `ContextEnabled` holds). In the default
mode the attribute stays undefined, as in Chromium. The mojom change rebuilds a
large part of the tree.

## `0066-ahoi-privacy-subresource-factory-proxy.patch`

From crest handoffs 066/068. `PrivacyModeURLLoaderThrottle` only reached
navigations and browser-side loaders, so renderer and worker subresources of a
"Mehr Schutz" page got neither `Sec-GPC` nor a reduced cross-site referrer
(privacy journey, build 35). This seam appends Ahoi's
`PrivacyModeURLLoaderFactoryProxy` first in `WillCreateURLLoaderFactory` for
document, worker and service-worker subresource factories of strict pages, so
extension webRequest (uBO Classic) still sees and can block every request.
The default mode appends nothing. The rules themselves live in the overlay
(`ApplyStrictRequestRules`, shared with the throttle).

## `0065-ahoi-session-writer-unknown-status.patch`

From crest handoff 062. `CommandStorageBackend::AppendCommands` classifies a
failed `TruncateOrOpenFile()` with `if (!open_file_ && !IsError(status))`, but
`IsError()` is true for `kUnknown`, so the classification never ran and the
`DCHECK_NE(status, kUnknown)` fired whenever the new session file could not
be created (build 35, privacy journey, SIGTERM shutdown). The condition now
tests for `kUnknown`; `OpenAndWriteHeader` logs the file error so the trigger
becomes visible. Release behavior only changes the histogram bucket.

## `0064-ahoi-restore-workspace-into-existing-window.patch`

Session restore adds the first normal window's tabs to the already open
browser (`ShouldRestoreToExistingBrowser`) instead of creating a window, and
only `CreateRestoredBrowser` passed the window extra data to Ahoi. The saved
Workspace of that window was therefore never applied: every restart came back
in the first Workspace, while the tabs (their own extra data) kept theirs.
Build 35's save-side logging showed the correct Workspace in the quit-time
rebuild and no window restore call on the next start. This patch applies the
same `RestoreWindowSessionExtraData` to the reused window. No other window
properties change.

## `0063-ahoi-option-tab-key-trace.patch`

Diagnostic only, for WORKFLOW-03. On the installed build 33, ⌥⇥ never
reaches Ahoi's `tab.last-used` accelerator, and the focused page receives the
Option keydown but no Tab keydown; ⌃⇥ and ⌥⌘K arrive normally (option-tab
probe, 26 September). This patch adds VLOG(1) lines for keyCode 48 in
`NativeWidgetMacNSWindow sendEvent:`, `RenderWidgetHostViewCocoa`
`performKeyEquivalent:` and `keyEvent:wasKeyEquivalent:`, and for VKEY_TAB in
`BrowserView::PreHandleKeyboardEvent`, so a run with
`--vmodule=native_widget_mac_nswindow=1,render_widget_host_view_cocoa=1,browser_view=1`
shows the last stage the key reaches. No behavior changes. Remove it together
with the fix.

## `0048-ahoi-fullscreen-sidebar-flush.patch`

The user's 24 September fullscreen screenshot shows a 40-DIP dark band between
the top toolbar and the docked Sidebar card. Ahoi's normal-window caption
reservation was applied unconditionally in fullscreen, even though the tab
region already begins below the visible toolbar. This patch passes zero
caption height in fullscreen, removes the fallback top margin only for that
zero-height Ahoi case, and aligns caption hit-testing with the actual reserved
height. Normal-window 40-DIP titlebar and floating-sidebar margins are
unchanged; no page viewport or BrowserContext ownership changes. The guarded
`13a992c` 48-patch M153 build and isolated normal/fullscreen, Glass ON/OFF
zero-tab journey passed; see the current desktop checkpoint for receipt and
remaining installed/accessibility limits.

## `0047-ahoi-empty-state-card-clip.patch`

The Ahoi zero-tab EmptyStateView is a direct MultiContentsView child and paints
its own opaque rectangle. Unlike a normal ContentsContainerView, it did not
receive the content card's live rounded-corner geometry, so its square paint
covered the card's top-left radius in the user's 24 September screenshot.
This patch gives only that view a non-opaque composited layer and applies the
same radii provided by `MultiContentsView::SetBackgroundRadii`; square/fullscreen
layouts explicitly clear the mask again, even when Glass is off. No page
viewport, WebContents, sidebar width or profile authority changes. The first
`c76e98b` 47-patch signed build visibly corrected the normal zero-tab corner;
the missing fullscreen reset was found in source before acceptance. The
updated `13a992c` 48-patch stack built and visibly passed normal/fullscreen
Glass ON/OFF on the isolated candidate. Installed-app acceptance is separate.

## `0046-ahoi-settings-follow-selected-workspace.patch`

The normal Chromium Settings entry point still owns singleton-tab navigation.
After it returns, a regular-profile Ahoi window follows the selected Settings
tab's existing Workspace. This closes the case where native macOS
`Einstellungen…` reuses an already active tab while Ahoi shows an empty
Workspace overlay; no TabStripModel activation occurs in an observer. OTR,
non-Mac and profiles without a SessionBridge are unchanged. The Sidebar
footer's deferred reconciliation remains a narrow fallback for a newly
created Settings tab. The exact guarded build and visible menu/footer
journeys passed on the Apple-Development-signed isolated `26c39be` M153
candidate (binary SHA-256
`8145af9e531faa26059ac13f8a8fb00912032792d5a3bd992d5c7852f8f81fd0`).
The menu, footer and `⌘,` each exposed Settings from an empty Workspace;
see `docs/ACTIVE_DESKTOP_CHECKPOINT.md` for profile, receipt and limits.

## `0045-ahoi-milky-browser-glass-foundation.patch`

The native macOS glass view covers the full window beneath Chromium's opaque
WebContents. Its neutral translucent NSWindow foundation avoids sharp desktop
see-through in transparent WebUI/chrome gaps. The `5ee283a` correction uses a
55% foundation with the matching Ahoi browser-chrome tint: the prior 82% plus
72% layers hid almost all material, even though the native glass view was
present. The owned visual-style overlay exposes a real 20-DIP top/side gutter
without changing the page compositor. Disabled-Glass and accessibility paths
remain opaque. A signed isolated M153 clone visibly passed normal-page
Glass ON/OFF, two-pane split/divider/fullscreen and light-Appearance checks;
see `docs/ACTIVE_DESKTOP_CHECKPOINT.md`. Installed `820cf4e` and the user's
`c7381c1` RED baseline remain separate. High-contrast, Reduce Transparency,
performance and installed-app acceptance are still open. No permission path
changes.

`series` is the authoritative application order. The active stack targets
Chromium Mac Stable `155.0.8059.80` at
`43a195105613ac83c21d3f14de279f4a045c7da0`. A roll is accepted only when the
overlay and every patch compose offline to one exact tree, the real checkout
matches that tree, and the build/test evidence names the same commit.

The20September rebase preserves43 ordered patches. Exact offline composition
passes43/43 with no conflicts or already-upstream patches; result tree is
`a83de08b4ed29927e7cd9e5093876a42be03c459`. Evidence:
`artifacts/build/chromium-m153-preflight-20260920/final-patch-preflight.json`.
This is SOURCE acceptance only, not compile/runtime/release acceptance. Original
M152 descriptions below record patch intent, not today's API placement: popup
callbacks now live in BrowserWebContentsDelegate, native window creation uses
BrowserWindowInterface/CreateBrowserWindow, and the removed PrivacySandbox
delegate is replaced by M153's native denial behavior rather than a shim.

## `0043-ahoi-reader-and-link-copy-strings.patch`

- **Owner:** Desktop. Adds four strings to `generated_resources.grd` with
  German and British English translations: copy the active page's link, copy
  it as Markdown, open the active page in reading mode, and the disabled
  label "Reading mode is unavailable for this page". They label the sidebar
  and command-bar entries of `ahoi/browser/ui/sidebar/sidebar_link_copy`.
- **Safety:** strings only; no behaviour.
- **Tests:** the WORKFLOW-07 visible journey on the exact candidate.
- **Rebase/removal:** low; conflicts only with neighbouring grd/xtb edits.

## `0044-ahoi-quiet-startup-and-flush-content.patch`

- **Owner/pin:** Desktop UI on M153. It follows the 43 already applied patches;
  normal overlay composition and installed-candidate verification still apply.
- **Scope:** only redundant macOS startup/default-browser informational
  infobars are suppressed after the existing security and obsolete-OS checks.
  Ahoi's startup choice and Chromium's Default Browser settings remain
  available. All other infobars keep their native owner.
- **Geometry:** normal tabbed content keeps its top/side insets and top corners,
  but its bottom meets the window edge. The existing shadow remains behind
  the clipped content; no broad BrowserView header change is needed.
  Split/WebContents bounds remain real layout, not a visual overlay.
- **Acceptance:** visible startup with no full-width informational banner,
  representative content and sidebar bottoms aligned, then focused layout and
  startup checks. The concept image is design direction, not runtime proof.

The superseded 21-patch M151 stack remains recoverable from
`refs/ahoi/recovery/product-source-freeze-20260826-a3865fc6e9f8` and
`artifacts/build/recovery/ahoi-m151-final.bundle`; it is intentionally not kept
as a second active patch stack.

## `0034-ahoi-navigation-pin-home-and-hover.patch`

- **Owner:** Desktop; exact M152 pin above, after the full33-patch stack.
- **Affected paths:** ToolbarView/its GN dependency, native browser UI defaults,
  Reload's WebUI control CSS, and generated resources with German/en-GB strings.
- **Rationale:** optional address-bar pinning uses the existing persisted Ahoi
  floating-navigation auto-hide preference and the native ToolbarButton family.
  The user's September8 placement correction makes it the leftmost navigation
  control, in the same visual and accessibility order before Back/Forward.
  Chromium's existing Home control is visible by default; explicit user/managed
  values and the native homepage/command paths remain authoritative. Reload's
  outer clipping host gains the inner circular control's own radius.
- **Rejected alternatives:** a second pin-state store, a replacement homepage
  mechanism, auto-granting permissions, disabling WebUI feature flags, or
  painting a coordinate-specific rectangle over the reported hover defect.
- **Verification:** source integration only so far. The Reload host-radius
  change is a bounded fix candidate, NOT a proven rendering root cause/pass;
  require exact installed Hover/Pin/Home E2E before focused regression checks.
- **Security/privacy:** no permission, URL policy, profile or Sync authority
  change. Pin respects managed preferences; no stored user choice is overwritten.
- **Rebase/removal:** small ToolbarView/pref seams; resource IDs are generated
  by pinned GRIT. Drop Reload's extra clip if upstream supplies equivalent
  complete control clipping; keep product controls in the owned overlay.

## `0037-ahoi-sidebar-exclusive-bookmark-surface.patch`

- **Owner:** Desktop. One native `BrowserView::MaybeShowBookmarkBar` condition.
- **Purpose:** a browser with the existing Ahoi sidebar bookmark shelf must not
  also attach Chromium's horizontal bookmark bar behind floating navigation.
  The user's14:50 screenshot and native accessibility tree show both surfaces.
- **Scope/security:** native model, data, preferences and commands are unchanged.
  Non-Ahoi surfaces retain Chromium's normal behavior; no CSS cover-up or global
  preference overwrite. The existing detach path handles an already-created bar.
- **Verification:** exact pinned-source patch preflight, then visible new-tab/
  normal-page/sidebar/toolbar journey on the next corrected candidate. No runtime
  pass is claimed from the source fix.
- **Rebase/removal:** narrow visibility seam; remove when upstream selects the
  sidebar shelf as the exclusive native bookmark surface itself.

## `0038-ahoi-concise-arc-recovery-copy.patch`

- **Owner:** Desktop. Three existing Arc message texts and their German/en-GB
  translations; IDs generated with the pinned GRIT meaning.
- **Purpose:** shorter recovery notice and explicit "Undo failed import" action.
  Matching owned WebUI gives notice/button16px separation and keeps the native
  Cancel area distinct. This fixes the user's September8 cramped-dialog report.
- **Safety:** no backend, confirmation, hash, persistence or tab guard is removed.
  The notice still explains that changed import data/open tabs prevent recovery
  and that unrelated pages/the backup remain. No automatic import or retry.
- **Verification:** exact-resource patch/XML/GRIT checks, then the real corrected
  recovery dialog in the combined sidebar/store candidate; not an extra build.

## `0035-ahoi-browser-settings-sync-consent.patch`

- **Owner:** Desktop; exact M152 pin, after0034.
- **Paths/purpose:** generated resources, German/en-GB translations and the
  existing Settings localized-string map for explicit browser-settings consent.
  The owned WebUI/native handler uses Common's registered supported/permitted
  IDs, preserving none/some/all and never enabling global Sync by implication.
- **Rejected alternative:** raw preference or secret transfer, hardcoded labels,
  a second Sync page/service or implicit startup opt-in.
- **Verification:** XML/GRIT identity and ordered patch checks; exact installed
  category/restart/off flow before focused programmatic follow-up. Source only
  until that candidate exists. No transport/roundtrip claim.
- **Risk/removal:** low string-map rebase risk; retain the compact consent path
  until upstream Settings provides the same explicit category contract.

## `0036-ahoi-native-sync-storage-observer.patch`

- **Owner:** Desktop upstream seam; Common owns its consented consumer/apply.
- **Paths:** `extensions/browser/api/storage/storage_frontend.{h,cc}` only.
  Native callbacks observe nonempty storage.sync deltas even without JavaScript
  listeners, before the existing EventRouter early return. Local/session/managed
  areas are excluded. Existing JS event access restrictions remain unchanged.
- **Source identity:** the dedicated remote-apply callback carries origin with
  the exact asynchronous completion, avoiding a global suppression flag that
  would swallow concurrent local edits. Native apply still uses RunWithStorage
  and must validate the original account/consent/revision before committing and
  notifying. This callback does not grant write or upload authorization.
- **Lifetime:** subscriptions are scoped; a retained callback list plus weak
  frontend check avoids accessing a released profile after native notification.
  Neither observer nor callback retains the BrowserContext.
- **Verification:** exact two-file patch application and source/API checks only.
  It is outside the current toolbar build79280; Common integration and visible
  permitted-extension settings journey precede focused programmatic checks.
- **Privacy/removal:** no data is sent or persisted by this hook. Consumers must
  use positive extension/key/value schemas and current per-category consent;
  storage.sync alone is not evidence that values are safe to transfer. Remove
  when Chromium exposes equivalent native observation and origin-bearing apply.

## `0039-ahoi-extension-activation-authorization.patch`

- **Owner:** Desktop. The retained activation proposal is now connected to the
  Session-owned native setup operation. CrxInstaller and permission/enable flow
  carry the original permanently revocable authorization across their real
  asynchronous native paths. No Google Sync approval or permission bypass.
- **Safety:** recheck before file installation, permission grant and actual
  registration; do not persist guarded delayed installs. Desired disabled state
  is installed disabled, without brief activation. Shared modules inherit the
  lease but not the main extension's disabled state. Native policy remains final.
- **Acceptance:** one combined app-only candidate; actual supported CWS install,
  native permission prompt and state readback, then focused authority regressions.

## `0041-ahoi-extension-user-settings-intent.patch`

- **Owner:** Desktop. Registrar subscriptions receive explicit native user
  requests from Settings/API enable/disable, accepted native enable prompts,
  user-initiated uninstall and completed non-guarded prompted installation.
- **Safety:** desired intent is separate from observed inventory. A remote
  guarded install/enable and SYNC uninstall do not emit these user requests.
  No asynchronous suppression flag or lifecycle-event inference is used.
  Subscriptions retain their list while notifying and stop after profile release.
- **Consumer:** SessionBridge validates trusted installed provenance before
  handing the exact desired state to Common, which cancels an older remote lease
  and journals genuine user intent. Unknown/policy packages remain local.
- **Acceptance:** enabled/disabled/uninstalled changes in the actual linked
  candidate must converge without being reinstalled or echoed by stale peers.

## `0042-ahoi-development-acceptance-profile.patch`

- **Owner:** Desktop. The earliest main-process startup accepts/rejects the
  owned startup policy before Chromium resolves or opens a browser profile.
- **Safety:** a signed isolated Development scope uses its own MacA/MacB
  user-data directory under Application Support/AhoiBrowser Sync Acceptance.
  The real Default, foreign scopes, profile-directory overrides and symlinked
  acceptance directories are rejected. Ordinary candidates retain their native
  profile behavior. No existing store or key is deleted or migrated.
- **Reason:** the real Default already has global Sync opt-in. Signing a fresh
  CloudKit zone alone must not upload that profile into acceptance automatically.
- **Acceptance:** normal scoped-app start plus explicit MacB and refusal of the
  ordinary profile path on the exact signed candidate; no source-only pass.

## `0040-ahoi-native-sync-storage-write-request.patch`

- **Owner:** Desktop; the exact two-file continuation of0036, applied after0038.
- **Purpose:** notify native consumers before a nonempty sync-area Set/Remove
  or any Clear enters the backend queue. This revokes an original remote epoch
  before an intervening local write, including an A-to-X-to-A sequence.
- **Safety:** carries only the extension ID and no committed-data or upload
  authority. Subscribers still author only from committed changes. The callback
  list remains alive during notification; a released frontend stops enqueueing.
  Remove copies caller-owned keys before callbacks. Other storage areas retain
  their existing behavior.
- **Source:** byte-identical to the reviewed f36e4bd proposal, SHA-256
  `9f8ef3ca5fbb23970e41b9feec0afd1697a85d5204568f59d8171c2e30dcfecf`.
- **Verification:** ordered offline composition and exact source checks;
  compilation and the permitted extension-settings journey remain candidate
  gates. No shared checkout or running app is changed by this source handoff.
- **Rebase/removal:** narrow StorageFrontend seam; remove with0036 when upstream
  supplies the equivalent request and origin-bearing commit subscriptions.

## Split of the M153 integration seam patch (16 November 2026, F3 #70)

The former `0001-ahoi-m153-integration-seams.patch` (266 files, 938 hunks) is
carried as the fifteen `0001a`…`0001o` patches below, one per integration
boundary, so a roll conflict stays inside the boundary that moved instead of
blocking one 1.1 MB patch and every later patch that stacks on it. The split
is per file: each of the 266 per-file diffs is kept byte for byte in exactly
one of the new patches, the sorted concatenation of all fifteen has the
SHA-256 of the former patch (`2a9c988d…`), and the composed M157 tree
(overlay plus series) is the same Git tree before and after the split.
Evidence and the measurement method are in `docs/UPDATES.md`. Older ledger
entries that name `0001` refer to the file family now carried by these
patches. The description, rationale and tests of the former patch apply to
the family:


- **Owner:** AhoiBrowser project.
- **Upstream baseline:** Chromium Mac Stable `152.0.7977.65` at the exact commit
  above.
- **Affected paths:** 266 existing Chromium integration paths. They cover the
  native browser frame/sidebar and command bar, two-to-four-pane split tabs,
  sessions/startup, history/device tabs, settings including the theme-resource
  product logo in the Ahoi menu entry and the fail-closed Ahoi
  Settings-handler dependency boundary, HTTP authentication,
  cookie/cache/privacy policy, extensions, autoscroll, macOS native
  WebContents-to-Views drag routing and crash-safe macOS history-overlay
  teardown across nested native drag loops,
  branding/localization, and their focused Chromium tests. Product-owned
  implementations remain under the tracked `overlay/chromium/src/ahoi` tree.
- **Rationale:** keep Ahoi-owned modules isolated while adapting the smallest
  practical set of Chromium-owned seams once for M152. Squashing the former
  dependent M151 chain into one milestone seam patch prevents future rolls from
  replaying obsolete intermediate states.
- **Rejected alternatives:** carrying the M151 patch chain unchanged, forking
  Chromium wholesale, replacing native Views/WebContents with a parallel
  WebView host, or weakening Chromium profile, sandbox, permission, credential,
  and process-isolation ownership.
- **Tests:** offline composition and full-index checks, repository contracts,
  Chromium format/checkdeps/build gates, focused native and browser tests
  including detached-host no-navigation and attached-swipe lifecycle
  regressions, and installed-bundle visible E2E evidence. The patch is
  binary/full-index and is applied with `--whitespace=error-all` against the
  exact baseline.
- **Security/privacy impact:** profile and off-the-record separation, Chromium
  networking/security indicators, sandboxing, permission ownership, and local
  credential boundaries remain authoritative. Ahoi additions are local and
  fail closed at their Chromium adapters.
- **Expected rebase risk:** high for split-tab, browser-frame, startup/session,
  history/settings WebUI, and macOS drag APIs; low-to-medium for Ahoi-owned
  modules because they live in the overlay.
- **Removal/upstream plan:** on each Stable milestone, preserve the Ahoi overlay,
  re-derive this seam patch directly from the new exact pin, and drop seams as
  Chromium gains equivalent native behavior.

## Hook seams for the most conflict-prone patches (16 November 2026, P9 #70)

**Ranking.** A patch counts once per roll in which it needed a real
resolution or regeneration, as recorded in this ledger for M154, M155, M156
and M157 (context-only and hunk-order-only entries do not count); ties are
broken by the number of hunks in upstream files. The generated string patches
`0071`, `0073`, `0074` (rebuilt by `make_rebrand_patch.sh`, no code) and the
`0001` family (step 1 above) are outside the ranking. The ten:

| Rank | Patch | Rolls | Hunks | Result |
| --- | --- | --- | --- | --- |
| 1 | `0067` renderer GPC preference | 3 | 21 | kept: data plumbing |
| 2 | `0014` uBO build gate | 3 | 10 | **hook seam** |
| 3 | `0039` extension activation authorization | 2 | 41 | kept: multi-site |
| 4 | `0012` daily-driver lifecycle and branding | 2 | 37 | kept: multi-site |
| 5 | `0016` current session receipt | 2 | 28 | kept: multi-site |
| 6 | `0013` standard import surface | 2 | 25 | already ≤ 1 site per C++ file |
| 7 | `0009` empty-surface extension menu | 2 | 25 | kept: multi-site |
| 8 | `0097` active-workspace extension UI | 2 | 22 | **hook seam** |
| 9 | `0004` lean-profile compose guards | 2 | 20 | already ≤ 1 site per C++ file |
| 10 | `0080` milky liquid glass backdrop | 2 | 18 | kept: multi-site |

**Seam.** `overlay/chromium/src/ahoi/browser/hooks/` holds one component
(`ahoi_hooks.h`, `ahoi_hooks.cc`, exported function pointers, `//base` only)
and the installer `browser_hooks_install.{h,cc}`, which `0171` calls from the
`ChromeContentBrowserClient` constructor. A patched Chromium file includes
only `ahoi_hooks.h`; an unset pointer returns the value that keeps Chromium's
behaviour. Owner decision for #70 (no build in this step): only 1:1
replacements, one site becomes one hook call, no upstream function is
restructured, at most four patches, lowest risk first. `0014` and `0097`
qualified: every changed site there is a direct call into an overlay
function that becomes a hook call. `0016` (`PopulateTabSessionExtraData`,
`PopulateWindowSessionExtraData`), `0012` (`IsQuickWindowAccelerator`) and
`0080` (`ahoi::appearance`) call the overlay only inside larger Ahoi blocks
of the same hunk: swapping the callee would not shrink the hunk, and `0016`
writes session data, where an unset pointer would drop Workspace metadata.
They stay as they are.

**Sites per C++ file that stay** (a site is a hunk with changed code besides
`#include` and preprocessor lines; "≤ 1 call per file" would need the
upstream function bodies restructured, which this step excludes):

| Patch | File | Sites | Why it stays |
| --- | --- | --- | --- |
| `0067` | `content/renderer/render_frame_impl.cc` | 2 | header in `FinalizeRequestInternal`, JS feature in `DidCreateScriptContext`: two functions |
| `0067` | `blink/.../context_feature_settings.h` | 2 | accessor pair and member: data, no call |
| `0067` | the other 13 files | 1 each | one field, trait or forwarding line each |
| `0014` | `chrome/browser/ui/browser_command_controller.cc` | 2 | command execution and enable state are separate methods; both now call the hook |
| `0039` | `extensions/browser/crx_installer.cc` | 11 | authorization gates in separate install steps, with new member state |
| `0039` | `extensions/browser/crx_installer.h` | 3 | members and accessors |
| `0039` | `chrome/browser/ui/extensions/extension_enable_flow.cc` | 8 | gates in separate flow callbacks |
| `0039` | `chrome/browser/ui/extensions/extension_enable_flow.h` | 3 | members and declarations |
| `0039` | `chrome/browser/extensions/chrome_extension_registrar_delegate.cc` | 3 | separate registrar callbacks |
| `0039` | `chrome/browser/extensions/webstore_standalone_installer.cc` | 2 | two install steps |
| `0012` | `chrome/browser/ui/views/frame/browser_view.cc` | 8 | Ahoi's own Quick Window shortcut class (from `0001k`) plus constructor, destructor and accelerator registration |
| `0016` | `chrome/browser/sessions/session_service.cc` | 5 | receipt API and its call sites in separate methods |
| `0016` | `chrome/browser/sessions/session_service.h` | 2 | declarations and members |
| `0016` | `components/sessions/core/command_storage_backend.cc` | 4 | receipt bookkeeping in separate write paths |
| `0016` | `components/sessions/core/command_storage_manager.cc` | 3 | separate write and callback paths |
| `0016` | `components/sessions/core/command_storage_manager.h` | 2 | declarations and members |
| `0009` | `chrome/browser/ui/extensions/extensions_menu_view_model.cc` | 19 | a null-`WebContents` guard in each of 19 methods, no overlay call |
| `0009` | `chrome/browser/ui/views/extensions/extensions_menu_delegate_desktop.cc` | 2 | two guards in two methods |
| `0097` | `chrome/browser/ui/extensions/extension_action_view_model.cc` | 2 | `IsEnabled` guard and `GetCurrentWebContents`; the latter now calls the hook |
| `0097` | `chrome/browser/ui/views/extensions/extensions_toolbar_desktop.cc` | 3 | two hook calls in two methods, one reset block using private members |
| `0080` | `chrome/browser/ui/views/frame/browser_frame_view_mac.mm` | 4 | paint and theme paths using private members |
| `0080` | `chrome/browser/ui/views/frame/browser_frame_view_mac.h` | 3 | members and declarations |
| `0080` | `chrome/browser/ui/views/frame/browser_native_widget_mac.mm` | 5 | glass setup and refresh paths using private members |
| `0080` | `chrome/browser/ui/views/frame/browser_native_widget_mac.h` | 2 | members and declarations |

Every other C++ file of these ten patches has at most one site. `0004` and
`0013` call no overlay function from upstream C++: one include, one string
table entry and one added settings browser test; the rest is GN,
TypeScript, GRD and XTB. The follow-up proposal (restructure
the multi-site files behind hooks, each with its own build and E2E) is in the
#70 report.

## Hook seam exceptions and roll costs (6 December 2026, #104 K1 and K5)

**Exceptions (K1, user decision E5 of 4 December 2026).** The six patches
that #70 kept stay outside the hook seams; each is exempt for its own reason:

- `0067` renderer GPC preference: data plumbing. It carries one preference
  field through 17 files (renderer preferences, mojom traits, Blink feature
  settings) and calls no overlay function, so there is no call a hook could
  replace.
- `0039` extension activation authorization: multi-site. 41 hunks gate
  separate install and enable steps (`crx_installer.cc` alone has 11) and add
  member state to upstream classes; one hook per site would keep every hunk.
- `0012` daily-driver lifecycle and branding: multi-site. The overlay call
  (`IsQuickWindowAccelerator`) sits inside Ahoi's own Quick Window shortcut
  block in `browser_view.cc`; the rest is strings. Swapping the callee would
  not shrink the hunk.
- `0016` current session receipt: multi-site and data-bearing. The receipt
  runs through separate write paths of the session service and command
  storage, and an unset hook pointer would silently drop Workspace metadata.
- `0009` empty-surface extension menu: one null-`WebContents` guard per
  method (19 at #70; since .58 upstream carries four of them), with no
  overlay call to route through a hook.
- `0080` milky liquid glass backdrop: multi-site. The `ahoi::appearance`
  calls sit inside larger Ahoi paint and glass setup blocks that use private
  members of the frame and native widget.

A targeted rebuild of single patches after this measurement is a separate
follow-up slice, not part of #104.

**Roll costs (K5).** Per patch and roll, measured only from existing data:
the roll commits `4a20a7f7` (156 → 157, comparison), `86394c62` (157 →
159.0.8154.13) and `3e683e8c` (.13 → .58), the ledger sections above,
`artifacts/e2e/roll-159/scripts/` at `7cda5326` and `preflight-8154-58.json`. Every number
and its source command is in
[`artifacts/e2e/roll-159/patch-costs.json`](../../artifacts/e2e/roll-159/patch-costs.json).
Effort is the number of changed lines of the patch file (removed plus added)
and its class: *none* (patch unchanged), *mechanical* (context, hunk header or
index lines only) or *content* (the patch's own `+`/`-` lines changed, count
in brackets).

| Patch | 156 → 157 | 157 → .13 | .13 → .58 |
| --- | --- | --- | --- |
| `0067` | 28, mechanical | 40, mechanical | 0, none |
| `0039` | 12, mechanical | 64, mechanical | 0, none |
| `0012` | 62, mechanical | 89, mechanical (37 → 38 hunks) | 67, mechanical (string hand merge) |
| `0016` | 0, none | 10, mechanical | 0, none |
| `0009` | 73, content (13) | 69, content (15) | 76, content (12; 25 → 21 hunks, guards now upstream) |
| `0080` | 52, content (20) | 40, mechanical | 0, none |

Conflict count: `0` where the patch file stayed byte-identical (the rebase
regenerates a patch only when the original no longer reproduces the result,
`chain.py` `reproduces()`). Every changed cell has no conflict count
(`null` in the JSON): the rebases ran with diff3 markers in the roll's own
Chromium tree and no ledger or commit recorded conflicts per patch. After
resolution, `preflight-8154-58.json` classifies all six as `applies`.
Compared with roll 157, only `0009` needed content changes in every roll;
`0080` dropped to context changes, and the .58 point roll touched only `0009`
and `0012`.

## `0001a-ahoi-app-shell-and-build-wiring.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 24 files, 44 hunks: the app and browser build wiring (`chrome/BUILD.gn`, `chrome/app/*`, `chrome/browser/BUILD.gn` and `DEPS`), the startup probe in `chrome_main_delegate.cc`, `app_controller_mac.mm`, the content browser client and navigation throttles, the feature-list creator, the utility service registration, the browser-test main, the UI base feature defaults, the user agent, the policy template and histogram file lists.
- **Expected rebase risk:** high; `chrome/browser/BUILD.gn` and the `DEPS` files move with every milestone.

## `0001b-ahoi-product-strings.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 6 files, 7 hunks: the Ahoi product strings in `generated_resources.grd`, its German and British English translations, the HTTP-auth dialog strings (`login_dialog_strings.grdp`) and their component translations.
- **Expected rebase risk:** high for context only; about twenty later patches (`0006`, `0013`, `0034`, `0073`, `0083`, `0112` among them) append to the same string files.

## `0001c-ahoi-component-updater.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 4 files, 9 hunks: the component updater configurator and its unit test, and `components/component_updater/configurator_impl.cc`.
- **Expected rebase risk:** low.

## `0001d-ahoi-profiles-prefs-and-signin.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 19 files, 79 hunks: browser prefs registration, profile creation and keyed-service wiring (`profile_manager.cc`, `pref_service_builder_utils.cc`, `chrome_browser_main_extra_parts_profiles.cc`), account consistency, reconcilor and investigator factories, the sign-in view controller, the pref watcher, the contextual-tasks factory and sync session duration metrics.
- **Expected rebase risk:** high for `profile_manager.cc`; medium otherwise.

## `0001e-ahoi-cookie-and-network-policy.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 15 files, 32 hunks: cookie settings and their factory, the profile network context, the network-service cookie manager and settings with their mojom and test double, and the file-select helper.
- **Expected rebase risk:** medium.

## `0001f-ahoi-extensions-integration.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 12 files, 19 hunks: the extensions browser client, CRX installer and file info, sandboxed unpacking, the MV2 handler and the extension `BUILD.gn`/`DEPS` wiring.
- **Expected rebase risk:** medium.

## `0001g-ahoi-sessions-and-startup.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 24 files, 102 hunks: session restore and session service commands, tab restore helpers and services, live tab contexts (desktop, Android, iOS), split collection state storage, the startup browser creator and its browser test, startup infobars and the unload controller.
- **Expected rebase risk:** high for the startup and tab-restore files.

## `0001h-ahoi-http-auth-dialog.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 8 files, 35 hunks: the HTTP authentication handler, tab helper and the Views login dialog.
- **Expected rebase risk:** medium; the files also carry `0011`, `0078` and `0081`.

## `0001i-ahoi-tab-model-and-split-tabs.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 27 files, 69 hunks: the tab strip model, tab features, split tab menu, metrics and utilities, the split tab visual data and its mojom traits, tab collections, the tab UI helper, the vertical tab state controller, thumbnail readiness and the tab enums.
- **Expected rebase risk:** high for `tab_strip_model.cc` and the split tab files.

## `0001j-ahoi-browser-commands-and-delegate.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 8 files, 28 hunks: `Browser`, browser actions, the command controller, browser commands, the web contents delegate, `BrowserWindowInterface` and the app menu model.
- **Expected rebase risk:** high; later patches (`0014`, `0022`, `0076`, `0087`) build on these hunks.

## `0001k-ahoi-browser-frame-and-sidebar-views.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 27 files, 225 hunks: the browser frame: `BrowserView`, the tabbed layout, multi-contents view and resize area, mini toolbar, contents container outline, vertical tab strip region (Ahoi sidebar host), the macOS native widget, the tab-modal dialog host and the toolbar view hooks.
- **Expected rebase risk:** highest; most product patches stack on these files.

## `0001l-ahoi-tab-strip-and-bookmark-views.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 14 files, 50 hunks: the vertical tab views (dragged tabs container, split tab view, unpinned container and layout, vertical tab style), tab accessibility, the tab strip and the bookmark bar view.
- **Expected rebase risk:** medium.

## `0001m-ahoi-location-bar-omnibox-and-page-info.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 10 files, 38 hunks: the location bar, omnibox view and popup, and page info.
- **Expected rebase risk:** medium.

## `0001n-ahoi-history-and-settings-webui.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 36 files, 73 hunks: the history and settings WebUI sources (TypeScript, HTML, CSS, `BUILD.gn`), their handlers and localized strings, `settings_private` prefs and the WebUI tests.
- **Expected rebase risk:** high for the settings menu and history files.

## `0001o-ahoi-macos-input-gestures-and-autoscroll.patch`

- **Owner:** AhoiBrowser project; part of the `0001` integration seam family above.
- **Affected paths:** 32 files, 128 hunks: macOS history swipe and overlay, the WebContents-to-Views drag routing (`web_contents_view_cocoa.mm`, `bridged_content_view.mm`, `drag_drop_client_mac.mm`, `drag_controller.h`), render widget host input, the WebView control and Blink autoscroll, input and web preferences.
- **Expected rebase risk:** high for `event_handler.cc` and the autoscroll controller.

## `0002-ahoi-deterministic-platform-tests.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** Chromium Mac Stable `152.0.7977.65` at the exact commit
  above.
- **Affected paths:** Autofill time-dependent metrics test setup and the macOS
  input-event keyboard-layout tests.
- **Rationale:** remove host clock and keyboard-layout nondeterminism from the
  local verification lane without changing production behavior.
- **Rejected alternatives:** skipping flaky tests, broad retries, changing
  production locale/input behavior, or accepting host-dependent evidence.
- **Tests:** exact two-path structural contract plus the affected Chromium test
  binaries in the focused matrix.
- **Security/privacy impact:** none; test code only.
- **Expected rebase risk:** low and source-sensitive.
- **Removal/upstream plan:** remove each hunk when the equivalent deterministic
  setup exists upstream.

## Retired: `0003-ahoi-upstream-page-load-tracing-test-isolation.patch` (25 September 2026)

Removed from `series`: Chromium M153 already contains the upstream fix
(`ResetWebContentsListTrackRegistrationForTesting` in
`content/public/browser/tracing_support.h`), and after the M153 rebase the
patch only reformatted `tracing_support.cc`. The history below is kept for
reference.

### Former entry

- **Owner:** AhoiBrowser project; narrow backport of Chromium's upstream tracing
  isolation fix.
- **Upstream baseline:** Chromium Mac Stable `152.0.7977.65` at the exact commit
  above.
- **Affected paths:** the UMA page-load observer test and public tracing-support
  implementation/header.
- **Rationale:** isolate test tracing state so the page-load test is repeatable
  in the complete component matrix.
- **Rejected alternatives:** disabling the test, order-dependent execution, or
  importing unrelated post-M152 changes.
- **Tests:** exact three-path structural contract and the affected page-load
  metrics test binary.
- **Security/privacy impact:** none; production tracing behavior is unchanged
  outside the state-reset seam used by tests.
- **Expected rebase risk:** low.
- **Removal/upstream plan:** remove when the upstream fix is present in the next
  pinned Stable baseline.

## `0004-ahoi-lean-profile-compose-guards.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** Chromium Mac Stable `152.0.7977.65` at the exact commit
  above, applied after the Ahoi M152 integration seam.
- **Affected paths:** the Glic interactive-test aggregate, renderer
  context-menu implementation/test aggregates, and PDF WebUI wrapper/test
  preprocessing used by the Lean profile. The Ahoi integration seam owns the
  desktop Settings guard so each ordered patch has one clear owner.
- **Rationale:** keep every remaining `//chrome/browser/compose` edge behind
  Chromium's `enable_compose` argument so the Lean profile can disable the
  dedicated Compose product slice without reaching its fail-closed assertion.
  The same Lean profile keeps Ink2 annotations while disabling Google Drive
  PDF saving; M152's PDF tests otherwise import Drive-gated proxy exports and
  stale generated files can mask the missing GN input.
- **Rejected alternatives:** silently re-enabling Compose or Google Drive PDF
  saving in the Lean profile, disabling Ink2, removing source code, weakening
  child-target assertions, relying on stale generated files, or carrying a
  non-reproducible checkout-only edit.
- **Tests:** strict ordered patch composition, full-index validation, Lean
  component-matrix roll checks, `gn gen` with Compose disabled, PDF WebUI
  TypeScript compilation with Drive saving disabled and Ink2 enabled, and the
  normal full development profile with Compose and Drive saving enabled.
- **Security/privacy impact:** none; the full profiles retain upstream Compose
  and Drive saving, while Lean profiles remove only already build-flagged
  dependency edges and test-only Drive symbols.
- **Expected rebase risk:** medium because Chromium can add new parent edges
  when Compose integrations move or change PDF proxy/test preprocessing.
- **Removal/upstream plan:** remove individual guards as upstream consistently
  guards every parent edge with `enable_compose`.

## `0005-ahoi-content-card-seam-and-resize-affordance.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the complete
  Ahoi integration and Lean guard stack.
- **Affected paths:** the tabbed browser layout and native split resize area.
- **Rationale:** Ahoi's outer content card already supplies the split gutter;
  retaining Chromium's second inset exposed an 8 px background seam. The
  native split resize path remains unchanged, while its restrained handle is
  kept visible so stacked height resizing is discoverable and targetable.
- **Rejected alternatives:** changing Chromium's global split inset, covering
  the seam with an overlay, widening the resize hit target into page content,
  or replacing the upstream mouse, touch, keyboard and persistence path.
- **Tests:** visible installed-browser seam and stacked/side-by-side resize
  journeys first, followed by ordered composition and focused split layout
  tests.
- **Security/privacy impact:** none; layout and affordance only.
- **Expected rebase risk:** low-to-medium because the browser layout owns the
  side-panel and fullscreen inset policy.
- **Removal/upstream plan:** drop the seam exception if Ahoi no longer owns an
  outer content card or Chromium exposes a product-level inset policy.

## `0006-ahoi-command-bar-current-tab-semantics.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the complete
  Ahoi integration, Lean guards and native content-card fixes.
- **Affected paths:** generated browser resources and German/English command
  surface translations.
- **Rationale:** the Cmd+T active-tab state has its own accessibility copy and
  must not depend on an unrelated Developer Toolkit label that happens to have
  the same English text today.
- **Rejected alternatives:** hardcoded accessibility text or reusing the
  developer-asset scope resource.
- **Tests:** visible Cmd+T active-row and VoiceOver semantics first, followed by
  ordered patch composition and generated-resource compilation.
- **Security/privacy impact:** none; accessibility semantics only.
- **Expected rebase risk:** low.
- **Removal/upstream plan:** retain while the native Ahoi command bar exists.

## `0007-ahoi-split-resize-hit-testing-and-accessibility.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the command-bar
  accessibility seam.
- **Affected paths:** the native multi-contents pane host and its resize area.
- **Rationale:** macOS WebContents are independently composited native siblings.
  The later pane hosts could therefore win pointer hit testing over an earlier
  divider even when their layout bounds only met at the seam. Resize areas now
  sit above every pane but below drop/overlay surfaces, and the visible AX
  slider delegates keyboard plus increment/decrement actions to the canonical
  Chromium ratio/persistence path.
- **Rejected alternatives:** an overlay-only fake handle, JavaScript resizing,
  polling pointer coordinates, widening the divider into page content, or
  bypassing Chromium's split model and snap-point logic.
- **Tests:** installed-browser pointer resize in side-by-side and stacked modes
  first, including AX increment/decrement and persistence; then ordered patch
  composition plus focused native split layout/interaction tests.
- **Security/privacy impact:** none; z-order, pointer routing and accessibility
  actions only.
- **Expected rebase risk:** low-to-medium because native WebContents and resize
  area construction order can change in Chromium rolls.
- **Removal/upstream plan:** keep until Chromium guarantees native child hit
  testing independently of pane construction order and exposes the AX actions
  on the visible split handle.

## `0008-ahoi-focused-split-pane-reorder.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the native
  split resize seam.
- **Affected paths:** BrowserView split binding and MultiContentsView pane-host
  ordering.
- **Rationale:** a pure split reorder must not detach focused WebContents while
  Chromium is synchronously notifying TabStripModel observers. The native
  focus hand-off otherwise attempts a nested tab activation and aborts on the
  model's reentrancy guard. Two-to-four-pane permutations now reorder their
  existing hosts in place; actual membership changes retain the overlap-safe
  detach/attach lifecycle.
- **Rejected alternatives:** weakening TabStripModel's reentrancy CHECK,
  deferring the complete model transaction, globally swallowing focus events,
  or detaching then guessing which WebContents should regain focus.
- **Tests:** installed-browser focused pane drag from side-by-side to stacked in
  both directions first; then the focused split-drop regression, native pointer
  interaction case, and ordered patch composition.
- **Security/privacy impact:** none; native view ownership, active-tab identity,
  and focus are preserved rather than recreated.
- **Expected rebase risk:** medium because Chromium's native multi-contents
  host and observer notification paths evolve with upstream split view.
- **Removal/upstream plan:** retain until upstream supports arbitrary two-to-
  four-pane in-place host permutations without synchronous focus churn.

## `0009-ahoi-empty-surface-extension-menu.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the focused
  split-pane reorder seam.
- **Affected paths:** Chromium's platform-agnostic extensions-menu model and
  contract, the desktop delegate, the focused model browser test and the site-
  permissions interactive UI test.
- **Rationale:** Ahoi deliberately supports a live zero-tab window. Chromium's
  extensions menu assumes every browser window has an active WebContents and
  dereferenced null while opening the menu from Ahoi's empty surface. The menu
  now exposes installed extensions in a generic, page-independent state while
  hiding site controls, disabling actions that require a tab, and ignoring
  stale site-access callbacks until a real tab is active.
- **Rejected alternatives:** creating a synthetic tab, disabling the complete
  extensions menu, catching the crash, or weakening Ahoi's true empty-window
  contract.
- **Tests:** installed-browser zero-tab menu opening with existing extensions
  and the open-site-permissions-to-zero-tab transition first, followed by the
  focused empty-tab-list/stale-action model regression, the site-permissions
  interactive UI regression and ordered patch composition.
- **Security/privacy impact:** site-bound extension actions and permission
  controls fail closed without active WebContents; extension management remains
  available.
- **Expected rebase risk:** low-to-medium because upstream's extensions menu is
  still evolving toward a shared desktop/Android view model.
- **Removal/upstream plan:** retain while Ahoi supports true zero-tab windows,
  unless upstream makes all extensions-menu entry points null-WebContents safe.

## `0010-ahoi-zen-standard-import-seam.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the zero-tab
  extension-menu guard.
- **Affected paths:** Chromium's normal importer registry and its macOS target
  dependency.
- **Rationale:** safe Zen profiles should appear in the established
  `Browserdaten importieren` dialog and reuse Chromium's Firefox importer for
  categories it truly supports; a separate onboarding surface is unnecessary.
- **Rejected alternatives:** a duplicate importer UI, treating every Firefox
  directory as Zen, importing passwords through unsigned NSS loading, or
  claiming Zen sidebar compatibility from a file-name/header match alone.
- **Tests:** visible standard import-dialog source detection first, then bounded
  profile/INI/path fixtures and ordered patch composition.
- **Security/privacy impact:** discovery is bounded to the real Zen data root,
  rejects traversal and symlinks, and advertises only categories backed by safe
  regular files. Sidebar mutation remains disabled.
- **Expected rebase risk:** low because the seam is one source-provider call and
  one target dependency.
- **Removal/upstream plan:** retain until upstream supports branded
  Firefox-derived profile roots through a public importer-provider API.

## `0011-ahoi-command-scroll-and-auth-policy-hardening.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the compact Zen
  importer seam.
- **Affected paths:** BrowserView command-scroll preview/activation and
  Chromium's desktop HTTP-auth prompt, coordinator, tab-helper and LoginView
  ownership seams.
- **Rationale:** command-plus-scroll must preview and commit one stable tab in
  the current workspace without stealing web zoom or operating through a modal
  pane. HTTP-auth account management must stay main-frame-only, preserve the
  Ahoi credential-service boundary and never leave an asynchronous prompt with
  a dangling handler.
- **Rejected alternatives:** re-resolving a different tab at gesture commit,
  checking only the currently active split pane, weakening modal ownership,
  enabling generic credential storage for subresources, or relying on a raw
  LoginHandler pointer after the widget closes.
- **Tests:** installed current-workspace command-scroll preview/cancel/commit
  and split-modal rejection first, followed by synthetic main-frame,
  subresource and prompt-destruction HTTP-auth cases plus ordered composition.
- **Security/privacy impact:** no URL or query telemetry is added. Credential
  storage remains profile-scoped, main-frame-gated and mutually exclusive with
  Ahoi's account service; subresource prompts remain value-blind and ephemeral.
- **Expected rebase risk:** medium because BrowserView gesture routing and the
  upstream login prompt lifecycle are milestone-sensitive.
- **Removal/upstream plan:** remove individual auth or gesture guards only when
  Chromium exposes equivalent stable-target, all-pane-modal and weak-lifetime
  contracts.

## `0012-ahoi-daily-driver-lifecycle-and-branding.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the shared
  command-scroll eligibility patch owned by the parallel navigation wave.
- **Affected paths:** macOS BrowserView global-shortcut integration plus
  Chromium default-browser resources and German translations.
- **Rationale:** Alt+Space must retry registration after early listener/native
  failure, unregister after the last regular window and start its activation
  cooldown only after a Quick Window was actually created. Default-browser
  settings, prompts, menu actions and PDF handoff must name AhoiBrowser rather
  than exposing Chromium branding.
- **Rejected alternatives:** a process-lifetime one-shot registration flag,
  suppressing the in-window fallback, starting cooldown on failed opens,
  runtime string replacement or a new onboarding surface.
- **Tests:** no test or build was run while preparing this late-visible-E2E
  wave. The required order is installed Alt+Space cold-start/reopen/conflict
  behavior and reachable DE/EN default-browser surfaces first, then focused
  unit/browser coverage and ordered patch composition.
- **Security/privacy impact:** no shortcut or string telemetry is added. The
  local fallback remains available only when native global registration is not
  active.
- **Expected rebase risk:** low-to-medium because BrowserView shortcut setup
  and upstream default-browser promos can move between milestones.
- **Removal/upstream plan:** retain while Ahoi owns the Quick Window and
  Chromium-branded default-browser resource set.

## `0013-ahoi-standard-import-surface.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the focused
  daily-driver lifecycle and branding seams.
- **Affected paths:** Chromium's standard Settings import dialog, its browser
  proxy and build inputs, localized resources, and focused macOS WebUI tests.
- **Rationale:** Arc's bounded preview and transactional import belong in the
  established `Browserdaten importieren` flow. The standard source selector
  now hands Arc to the existing profile-scoped Ahoi service while retaining a
  compact preview, explicit backup/commit confirmations, real split choices,
  and honest imported/skipped/degraded/excluded result counts.
- **Rejected alternatives:** a separate transfer center, a marketing wizard,
  letting the standard Chromium importer consume Arc's synthetic source
  index, or moving transaction ownership into WebUI.
- **Tests:** visible installed-dialog source selection, preview, commit result,
  restart and identical-snapshot no-op first; then the focused macOS WebUI and
  repository contracts plus ordered patch composition.
- **Security/privacy impact:** WebUI never receives private Arc titles or URLs
  outside the already redacted service contract and cannot invoke Chromium's
  generic importer for the Arc entry. Backup and commit remain separately
  confirmed and all mutation remains owned by `ArcImportService`.
- **Expected rebase risk:** medium because the Polymer import dialog and its
  Lit migration/build lists remain milestone-sensitive.
- **Removal/upstream plan:** retain the small dialog bridge while Ahoi owns a
  structure-aware Arc importer; remove it if upstream exposes an equivalent
  transactional custom-source provider.

## `0014-ahoi-ubo-build-gate.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the standard
  Arc import surface.
- **Affected paths:** Chromium's browser command controller, app/extension menu
  action construction, toolbar target, and direct GN dependencies.
- **Rationale:** the narrow uBlock Origin Classic MV2 exception is compiled into
  every supported Ahoi desktop profile so its explicit one-click path works in
  the product. The generated build flag still lets the unmodified control or a
  non-Ahoi embedder opt out. Disabled builds expose no menu/action entry point,
  reject the command again at execution, revoke stale authorization, and
  disable the exact Classic ID if it was retained by an enabled build.
- **Rejected alternatives:** a mutable preference, Finch/remote configuration,
  hiding only one menu item, leaving stale MV2 authorization loadable, or
  enabling the exception in every development/release profile.
- **Tests:** visible installed menu/install behavior and a gate-off control
  profile first; then focused policy/service tests, build-profile contracts,
  release GN inspection, and ordered patch composition.
- **Security/privacy impact:** the generated compile-time build flag scopes the
  exception to supported Ahoi products while preserving an explicit opt-out. A
  disabled build clears only Ahoi's local authorization for the exact pinned ID
  and uses Chromium's unsupported-manifest disable reason without widening MV2
  support.
- **Expected rebase risk:** low-to-medium because command/action dependency
  ownership and the extensions submenu implementation can move upstream.
- **Removal/upstream plan:** remove only after the Classic path is retired or
  upstream offers an equally narrow signed-package policy with a release-safe
  build-time exclusion.
- **Hook seam (16 November 2026, P9 #70):** the four gates call
  `ahoi::hooks::IsUboClassicEnabled()` from `ahoi/browser/hooks/ahoi_hooks.h`
  instead of `ahoi::extensions::IsUboClassicEnabled()`; the three targets
  depend on `//ahoi/browser/hooks` instead of `//ahoi/browser/extensions:policy`.
  `0171` installs the overlay function, so the installed browser answers as
  before; with the pointer unset the gate is false and no uBO entry appears,
  as in Chromium. `0150`'s include context follows the renamed include.

## `0015-ahoi-zen-import-availability.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the uBlock
  Origin Classic compile-time gate.
- **Affected paths:** Chromium's importer-source registry and Settings handler,
  the standard import dialog and browser proxy, localized resources, and the
  focused macOS WebUI launcher/build inputs.
- **Rationale:** Zen must be represented by real backend discovery state. An
  absent installation adds no option, a running source adds one visibly
  disabled sentinel with an actionable close-Zen reason, and an available
  source exposes only profiles and categories confirmed by bounded discovery.
  Parallel metadata preserves the exact backend index even after Ahoi's Arc
  option is inserted in the rendered selector.
- **Rejected alternatives:** an always-enabled frontend-only Zen option,
  silently dropping a running source, trusting a renderer-supplied index, or
  advertising passwords/sidebar structure without a verified importer.
- **Tests:** visible installed-dialog not-installed/running/available behavior
  first, followed by deterministic application/profile fixtures, the focused
  WebUI availability suite, handler fail-closed coverage and ordered patch
  composition.
- **Security/privacy impact:** unavailable or forged selections are rejected in
  the browser process before import-type evaluation. Discovery sends only
  source/profile metadata already required by Chromium's standard dialog and
  never exposes history, bookmark or sidebar contents.
- **Expected rebase risk:** medium because importer list ownership, WebUI
  payload construction and the Lit dialog may change together upstream.
- **Removal/upstream plan:** retain until Chromium exposes a first-class
  availability/disabled-reason contract for branded Firefox-derived sources.

## `0016-ahoi-current-session-receipt.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after Zen importer
  availability.
- **Affected paths:** Chromium's session command-storage backend/manager,
  desktop `SessionService`, and their focused unit/browser tests.
- **Rationale:** an Arc structure import may be called committed only after a
  complete Current Session reset has been flushed to durable storage and the
  exact file has been decoded back into the expected windows, tabs and native
  split commands. The rebuild also preserves Ahoi workspace/tree extra-data
  and records the most recently active trackable window.
- **Rejected alternatives:** waiting for the normal 2.5-second save timer,
  treating a posted backend task as a durable receipt, reading Last Session,
  accepting only one side of a dual-write stage, or rebuilding without Ahoi
  extra-data.
- **Tests:** visible Arc import/restart/recovery proof first; then focused
  backend flush/read, empty-reset, encryption-not-ready, dual-write mismatch,
  and current-session browser receipt coverage plus ordered patch composition.
- **Security/privacy impact:** verification remains profile-local and exposes
  only Chromium's already-decoded session model to the browser process. It
  fails closed on missing markers, flush/read errors, unavailable encryption
  or unequal cleartext/encrypted command sequences, and never moves old Last
  Session files or initializes platform-session state.
- **Expected rebase risk:** medium because encrypted session rollout stages,
  command-storage file ownership and full session rebuild hooks may move.
- **Removal/upstream plan:** retain until Chromium offers a public durable
  Current Session reset-and-readback receipt with equivalent dual-write and
  embedder extra-data guarantees.

## `0017-ahoi-session-receipt-durability.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the Current
  Session receipt seam.
- **Affected paths:** Chromium's session command-storage backend/manager and
  their focused unit tests.
- **Rationale:** a successful receipt must survive a crash that follows a new
  Current Session file creation. The file and, on POSIX, its containing
  directory are therefore flushed before readback. Decode, marker, flush or
  reopen failures close the suspect backend and notify the existing delegate
  so its normal full-session rebuild repairs persistence.
- **Rejected alternatives:** continuing to append to a file that failed its own
  readback, treating file-only flush as directory-entry durability, or
  returning an error without scheduling Chromium's established rebuild path.
- **Tests:** visible Arc import/restart/recovery proof first; then the focused
  corrupt-file close/reset and manager delegate-notification cases.
- **Security/privacy impact:** no session payload leaves the profile. Receipt
  failures remain fail-closed and now avoid extending a corrupt Current file.
- **Expected rebase risk:** low; this is a narrow durability/error-propagation
  follow-up around the APIs introduced by patch 0016.
- **Removal/upstream plan:** fold into an upstream durable Current Session
  receipt API if Chromium adopts one.

## Retired: `0018-ahoi-arc-import-web-component-build.patch` (30 September 2026)

Removed from `series` at the M154 roll: M154 builds the people-page dialogs
as Lit `ts_files`, and the rebased 0013 now puts `ahoi_arc_import_section.ts`
there directly, which was this patch's only change. The history below is kept
for reference.

### Former entry

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after session receipt
  durability.
- **Affected paths:** Chromium Settings WebUI `BUILD.gn` only.
- **Rationale:** `web_component_files` requires a raw sibling `.html` and then
  generates its `.html.ts` wrapper. The Ahoi section already provides an
  authored Lit pair (`.ts` plus `.html.ts`), so declaring it as a web component
  both duplicated the generated JavaScript output and later made Ninja require
  a nonexistent raw `.html`. The fix keeps both authored modules in `ts_files`;
  the existing `css_files` entry continues to generate the style wrapper.
- **Rejected alternatives:** adding a second raw HTML source, renaming a
  generated output, or maintaining two competing template pipelines.
- **Tests:** successful GN generation and installed import-surface journey first,
  followed by the focused Settings WebUI test and ordered patch composition.
- **Security/privacy impact:** none; this changes build ownership only.
- **Expected rebase risk:** low; remove the follow-up when patch 0013 is folded
  or rebased.
- **Removal/upstream plan:** squash into the standard import-surface patch after
  the feature wave is accepted.

## `0019-ahoi-session-receipt-callback-adapter.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the Arc WebUI
  build declaration correction.
- **Affected paths:** Chromium session command storage manager only.
- **Rationale:** `PostTaskAndReplyWithResult` delivers the backend's single
  `ReadCommandsResult` value. The durability follow-up bound that value directly
  to a callback expecting separate `(commands, read_error)` arguments. Reusing
  Chromium's existing `OnBackendReadFinished` adapter preserves the manager's
  fail-closed rebuild callback while moving the command vector exactly once.
- **Rejected alternatives:** exposing the backend's nested result type through
  the manager header, adding three duplicate lambdas, or weakening the delegate
  rebuild path on receipt errors.
- **Tests:** successful `chrome` compile first; after installed runtime
  acceptance, the parameterized current-session receipt manager tests cover
  success, dual-write mismatch, empty reset, and delegate error propagation.
- **Security/privacy impact:** none; the adapter remains in-process and does not
  log or export session commands.
- **Expected rebase risk:** low; this composes existing Chromium callback types.
- **Removal/upstream plan:** squash into the session-receipt durability patch
  after the feature wave is accepted.

## `0020-ahoi-sidebar-navigation-non-overlap.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the current
  session callback adapter.
- **Affected paths:** Chromium's tabbed browser layout and vertical sidebar
  region implementation/header.
- **Rationale:** a mounted docked, floating or edge-revealed sidebar is a hard
  obstruction for browser chrome even when it remains an overlay for page
  content. The navigation surface now stays beyond the actual sidebar card
  through reveal/hide animation, while temporary edge reveal shares the
  content card's leading inset and cannot expose the former 6-DIP sliver.
- **Rejected alternatives:** painting the toolbar above the sidebar, shrinking
  omnibox controls, resizing WebContents for floating presentation, or hiding
  the visual collision behind a clipping layer.
- **Tests:** visible docked/floating/edge-reveal and narrow-window journeys
  first, then the focused floating-browser geometry/animation browser tests,
  ordered composition and the exact installed-bundle crash-difference gate.
- **Security/privacy impact:** none; geometry and hit testing only.
- **Expected rebase risk:** medium because Chromium owns top-container and
  vertical-tab layout sequencing.
- **Removal/upstream plan:** retain while Ahoi owns a floating sidebar; rebase
  onto a future upstream obstruction API if one becomes available.

## `0021-ahoi-zero-tab-extension-context-menu.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the navigation
  non-overlap correction.
- **Affected paths:** Chromium's extension context-menu model and its
  parameterized browser test.
- **Rationale:** Ahoi supports a real zero-tab window. The per-extension
  context menu must therefore retain generic pin/manage/options actions while
  omitting site- and tab-bound sections, and every active-tab lookup must fail
  closed instead of dereferencing a null `TabInterface`.
- **Rejected alternatives:** disabling the extensions menu in empty windows,
  converting Chromium's status pin affordance into a different toggle, adding
  a synthetic tab, or swallowing the resulting process crash.
- **Tests:** visible menu/pin/context-menu E2E on the installed zero-tab
  candidate first, followed by feature-on/off browser coverage for construction,
  pin/unpin and absence of page/side-panel controls.
- **Security/privacy impact:** site-specific permissions never appear without
  an active page; generic navigation uses the owning browser window and stays
  within Chromium's normal navigation and extension-management paths.
- **Expected rebase risk:** low-to-medium because the extension menu is being
  redesigned upstream.
- **Removal/upstream plan:** remove when upstream makes the extension context
  menu natively safe for windows with no active tab.

## `0022-ahoi-zero-tab-split-command.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the zero-tab
  extension context-menu guard.
- **Affected paths:** Chromium's central split command, command controller,
  action registry and tab-strip delegate browser test.
- **Rationale:** Ahoi supports a real zero-tab window. Invoking Split there
  previously passed `kNoTab` (`-1`) into `TabStripModel::IsTabPinned()` and
  aborted the browser. The central command now seeds one regular NTP, then
  creates the second pane through Chromium's normal split path; shortcut and
  ActionItem entry points also tolerate a missing active tab.
- **Rejected alternatives:** disabling the visible split action, swallowing
  the fatal check, or synthesizing a non-model WebContents.
- **Tests:** the installed zero-tab Split-button journey first, followed by the
  focused delegate browser regression proving two tabs with one shared split
  ID and the no-new-Crashpad-dump difference gate.
- **Security/privacy impact:** none; both panes use Chromium's ordinary local
  new-tab URLs and tab model.
- **Expected rebase risk:** low-to-medium because upstream owns split command
  registration and may eventually make the empty state native.
- **Removal/upstream plan:** remove when every upstream split entry point is
  explicitly zero-tab safe.

## `0023-ahoi-sidebar-presentation-geometry.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the zero-tab
  split command correction.
- **Affected paths:** Chromium's tabbed browser layout and vertical sidebar
  region implementation/header.
- **Rationale:** sidebar pixels, shadow, toolbar obstruction, docked viewport
  reservation and content-card leading gutter now consume one per-frame visible
  extent. Only the Ahoi card moves; the native region remains fixed. This
  removes the stale toolbar gap and the 8-DIP content-shadow rail/notch while
  preserving non-overlap throughout reveal and hide motion.
- **Rejected alternatives:** keeping a full-width obstruction until unmount,
  moving the complete native region layer, fading the artifact, or covering it
  with a second overlay.
- **Tests:** visible docked/floating/hidden transitions and zero-tab journey on
  the exact installed candidate first, then focused animator, geometry browser,
  ordered composition and source-binding checks.
- **Security/privacy impact:** none; presentation geometry only.
- **Expected rebase risk:** medium because Chromium owns vertical-tab layout,
  shadow and top-container sequencing.
- **Removal/upstream plan:** fold into the navigation non-overlap patch after
  runtime acceptance, or rebase onto an upstream presentation-progress API.

## `0024-ahoi-sidebar-settled-viewport-refresh.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the sidebar
  presentation-geometry correction.
- **Affected paths:** Chromium's vertical sidebar region implementation and
  header; the Ahoi-owned refresh endpoint remains in the tracked overlay.
- **Rationale:** the sidebar reveal is compositor-driven, so its final frame
  can restore pixels without changing descendant bounds. A single pending
  refresh is consumed only by the final visible layout pass, allowing the
  virtualized saved tree to reconcile changes made while hidden.
- **Rejected alternatives:** polling timers, retaining a permanently eager
  tree, forcing layout from the animation callback, or rematerializing while
  Views is traversing visible-bounds observers.
- **Tests:** reproduce hide/mutate/reveal on the exact installed candidate
  first, followed by the focused transient-empty-viewport unit and production
  host browser regression.
- **Security/privacy impact:** none; the callback only reconciles already
  profile-scoped sidebar model rows after presentation settles.
- **Expected rebase risk:** low-to-medium because Chromium owns vertical-tab
  animation and layout sequencing.
- **Removal/upstream plan:** fold into the presentation-geometry patch after
  runtime acceptance, or remove when upstream publishes a settled-visibility
  lifecycle hook to descendants.

## `0025-ahoi-import-source-truth.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the settled
  sidebar viewport refresh.
- **Affected paths:** Chromium's macOS importer registry and metadata bridge,
  the standard Settings import dialog, localized resources, and focused Arc
  and Zen WebUI tests.
- **Rationale:** Arc and Zen must be rendered only from authenticated backend
  discovery. The dialog receives global not-installed, no-safe-profile,
  source-running and available states; Arc no longer has a frontend-created
  phantom row; and Zen exposes its bounded structure capability, rejection
  reason and validated upstream revision without advertising unsupported
  structure import.
- **Rejected alternatives:** inferring installation from support directories,
  synthesizing source options in the renderer, treating file names as verified
  structure support, or collapsing safety failures into a successful empty
  preview.
- **Tests:** installed-browser source-state, Arc preview/commit/no-op and Zen
  capability journeys first; then the focused discovery, transaction,
  recovery, backup-retention and WebUI sources carried by the overlay and this
  patch.
- **Security/privacy impact:** application bundles and source files are
  authenticated before they influence availability; running sources and
  changing snapshots fail closed; backup retention deletes only fully
  revalidated Ahoi-owned payloads and protects the active prepared journal.
- **Expected rebase risk:** medium because Chromium's importer registry,
  Polymer dialog contract and generated localization catalogs are
  milestone-sensitive.
- **Removal/upstream plan:** keep the metadata bridge while Chromium has no
  authenticated custom-source provider; retire individual fields if upstream
  gains equivalent discovery and capability contracts.

## `0026-ahoi-extension-accelerator-compatibility.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the import
  source-truth patch.
- **Affected paths:** the macOS Ahoi shortcut registrations in Chromium's
  `BrowserView::LoadAccelerators()` focus-manager block.
- **Rationale:** Chromium extension commands intentionally own the sole
  high-priority handler for a matching accelerator. Ahoi's additional
  browser-local shortcuts are normal-priority fallthrough handlers, so an
  enabled extension can override them and Ahoi resumes automatically after
  the extension unregisters. This prevents the duplicate-high-priority DCHECK
  observed during two normal AnyChat Web Store installation attempts, whose
  `toggle-sidebar` command uses `Command+Shift+S`.
- **Rejected alternatives:** an AnyChat-specific installer or exception,
  remapping only `Command+Shift+S`, demoting extension commands, weakening
  Chromium's single-priority invariant, or lifecycle-specific unregister
  workarounds.
- **Tests:** install AnyChat through the normal Chrome Web Store path on the
  exact installed candidate, covering cancellation, accepted permission,
  action and Side Panel use, disable/enable and restart without a crash;
  afterward run the repository priority assertion and focused extension and
  accelerator checks.
- **Security/privacy impact:** none; Chromium continues to own extension
  installation, permissions and command registration. No permission bypass,
  unpacked-extension path or Ahoi-managed AnyChat distribution is added.
- **Expected rebase risk:** low because the change is confined to Ahoi-added
  registrations, although the surrounding BrowserView accelerator setup is
  milestone-sensitive.
- **Removal/upstream plan:** fold the priority constant into the base Ahoi seam
  after runtime acceptance, or remove only if Ahoi shortcuts move to an
  upstream conflict-aware registration facility.

## `0027-ahoi-arc-schema-preview-and-sidebar-a11y.patch`

- **Owner:** AhoiBrowser project.
- **Upstream baseline:** the exact M152 pin above, applied after the extension
  accelerator-compatibility patch.
- **Affected paths:** Chromium's generated Settings resources and localized
  string provider. Companion overlay changes cover the Arc parser, discovery
  orchestration and WebUI, plus the docked/floating sidebar header action.
- **Rationale:** Arc 1.162 serializes `newContainerIDs` as strict selector/ID
  pairs, while the previous parser expected the pair in reverse order. The
  parser now recognizes the bounded current and legacy map shapes, rejects
  duplicate or unknown selectors, and canonicalizes pinned before unpinned
  independently of serialized map order. Invalid schemas receive a precise
  fail-closed message. Immutable snapshot parsing now precedes the expensive
  process-wide open-file scan, while a preview is still withheld until that
  scan succeeds and commit/backup retain their independent source checks. The
  visually working presentation button also publishes its actual toggle role
  and checked state.
- **Rejected alternatives:** rewriting or normalizing Arc source data, guessing
  unknown selector shapes, falling back to legacy data after a malformed
  current map, skipping the source-use gate, adding polling, or changing the
  sidebar's geometry merely to work around an accessibility-state omission.
- **Tests:** first repeat the real installed Arc preview and the visible
  docked/floating toggle journey; then run the current/legacy/order/negative Arc
  parser cases, the specific WebUI status test, and the sidebar action
  accessibility unit. A confirmed real import still requires immutable backup,
  visible result inspection and a second identical no-op run.
- **Security/privacy impact:** Arc remains read-only; malformed data fails
  closed, source generation is captured immutably, open files still block every
  published preview, and commit plus backup revalidate process, handle and hash
  state. No source path, secret category or imported data is added to logs.
- **Expected rebase risk:** medium because generated localization catalogs and
  the importer WebUI are milestone-sensitive; the overlay parser and sidebar
  helper are Ahoi-owned.
- **Removal/upstream plan:** retain the explicit Arc schema adapter while Arc
  has no stable export contract; retire only with a documented upstream export
  or migrate the resource seam if Chromium gains an equivalent custom importer
  status facility.

## `0028-ahoi-empty-window-commands-and-quit.patch`

- **Owner:** AhoiBrowser Desktop.
- **Upstream baseline:** the pinned M152 tree after the preceding series.
- **Affected paths:** central browser command dispatch and macOS quit preference.
- **Rationale:** the real native Import menu action returned success without
  executing in a zero-tab Ahoi window. An explicit list of tab-independent
  window/profile commands can now execute in constructed normal windows.
  Tab-dependent operations and other window types retain Chromium's guard.
  Fresh local state uses normal short Command-Q; explicit hold-to-quit choices
  are preserved by changing only the registered default.
- **Tests:** visible empty-window native menu import first, then
  `VerticalTabStripRegionViewTest.AhoiImportCommandFromEmptyWindowOpensSettings`,
  which uses the actual command dispatcher and expects exactly one Settings tab.
  Normal menu/short/held quit, Before-Unload and restart are visible gates.
- **Security/privacy impact:** no new privilege or importer route, no synthetic
  page needed to enable window actions, no change to permission/policy checks.
  Imports still use Chromium's normal Settings route and explicit import consent.
- **Expected rebase risk:** low-to-medium at the command-dispatch guard.
- **Removal/upstream plan:** remove the whitelist when upstream command
  eligibility correctly supports a persistent zero-tab normal window. The
  product quit default remains an intentional, reversible preference choice.

## `0029-ahoi-arc-import-backup-notice.patch`

- **Owner:** AhoiBrowser Desktop.
- **Affected paths:** English GRIT message and its matching German translation.
- **Rationale:** the mandatory backup is explained as a status next to the
  explicit Import action, replacing two redundant confirmation checkboxes.
  The overlay keeps genuine profile/category choices and its flex layout fix.
- **Security/privacy impact:** backend snapshot, backup, confirmation, journal
  and rollback checks are unchanged. Both authorizations are sent only by the
  primary click on a valid preview; the synchronous committing stage prevents
  duplicate submissions. No source or profile mutation occurs during preview.
- **Tests:** visible source/preview/category selection and deliberate import,
  then focused Settings WebUI and Arc transaction regression coverage.
- **Rebase/removal:** low-risk message-context hunk; the German ID is computed
  by Chromium GRIT from the exact new English text and preserved meaning.

## `0030-ahoi-bookmark-context-menu-presentation.patch`

- **Owner:** AhoiBrowser bookmark shelf.
- **Affected paths:** `bookmark_menu_delegate.h` and `.cc` under
  `chrome/browser/ui/views/bookmarks`.
- **Rationale:** an optional presentation callback runs after the asynchronous
  clipboard-capability check creates a native bookmark context menu, immediately
  before display. It can decline display when the originating surface was
  closed or hidden. Ahoi uses it to hide stock bookmark-bar/Apps/tab-group display
  options which do not control its sidebar shelf.
- **Rejected alternatives:** filtering a null menu before clipboard completion,
  polling/PostTask timing, a global test hook, or duplicating Chromium's node,
  clipboard, mutation, context-menu and permission controllers.
- **Security/privacy:** unchanged Chromium model and permission ownership; an
  unset callback preserves upstream behavior. The Ahoi callback only hides
  inapplicable presentation options.
- **Tests:** direct and nested native context-menu visible journeys, focused
  shelf regressions and the complete ordered roll/composition preflight.
- **Rebase/removal:** low risk at the existing creation seam; remove when an
  equivalent upstream per-client presentation hook is available.

## `0031-ahoi-rounded-navigation-surface.patch`

- **Owner:** AhoiBrowser Desktop.
- **Affected paths:** `browser_view.cc` and
  `layout/browser_view_tabbed_layout_impl.cc` under `chrome/browser/ui/views/frame`.
- **Rationale:** a typed material callback updates the existing native
  `CustomCornersBackground`; appearance changes must not replace the painter
  required by Chromium layout. Layout retains geometry ownership without
  resetting the resolved material alpha. The overlay applies matching rounded
  output clipping and truthful nonopaque corners, preserving caller-owned
  sidebar geometry, external shadows and rectangular blur-input sampling.
  `CalculateTopContainerLayout` floats the toolbar inside the content card
  (visual_style `NavigationSurfaceLeadingInset`, `...TrailingInset`,
  `...TopInset`: card gutter plus the spec's 12) instead of flush on the
  card's top edge; it stays an overlay, the viewport is unchanged. This
  hunk needs `GetAhoiContentCardLeadingInsetForLayout` from 0023. The
  material callback skips full screen only for non-Ahoi windows: an Ahoi
  window keeps its floating row there (0275, #113).
- **Tests:** visible sidebar/navigation seam and Glass/fallback journeys first,
  then `NavigationSurfaceControllerTest.*` and
  `VerticalTabStripRegionViewTest.AhoiNavigationMaterialPreservesNativeBackground`.
  Source preparation does not establish the reported screenshot's exact cause.
- **Security/privacy:** presentation only; profile, permissions and native
  toolbar ownership stay unchanged.
- **Rebase/removal:** low-to-medium risk at native toolbar initialization/layout;
  retain while Ahoi uses its floating navigation material.

## `0032-ahoi-explicit-arc-recovery.patch`

- **Owner/baseline:** Desktop; the same M152 pin after the ordered stack.
- **Scope:** English/German strings and Settings exposure for the overlay-owned
  explicit failed-import recovery action. No automatic rollback or import retry.
- **Safety:** recovery requires a verified owner-only backup, exact unchanged
  tree/journal and no affected live or durable native tab, including temporary
  tabs in workspaces that would disappear. Retains the backup and never closes
  tabs. Conflicting or completed native transactions remain blocked.
- **Tests:** visible failed-import recovery first, then real Service/Session
  browser tests and Settings single-submit/busy/no-auto-retry WebUI tests.
- **Rebase/removal:** low risk; keep while this local recovery path is exposed.

## `0033-ahoi-sidebar-layout-idempotence.patch`

- **Owner/baseline:** Desktop; the same M152 pin after the ordered stack.
- **Scope:** the Ahoi branch of `SetToolbarHeightForLayout`. The layout engine
  calls it every pass; unchanged computed margins must not invalidate the root
  again. Changed margins retain native propagation protection during layout,
  and docked/floating/edge-revealed transitions keep their existing geometry.
- **Evidence:** installed `3d413ef` timed out during UI access with sustained
  native CPU near one core. A short stack sample showed compositor property-tree
  work. Source proves redundant layout invalidation; it does not yet prove the
  complete runtime hang cause. See the candidate-bound diagnostic README.
- **Tests:** three native layout/observer regressions plus an overlay test for
  repeated material application not requesting another compositor commit.
  Visible interaction/CPU readback on the corrected candidate remains required.
- **Security/rebase:** no profile or permission change; narrow Views seam,
  matching the native top-container guard. Low rebase risk.

## `0049-ahoi-workspace-website-session-routing.patch`

- **Owner:** Desktop. `chrome/browser/ui/navigator/browser_navigator.cc`: a new WebContents for a Workspace with its own website session is created in that session's persistent fixed StoragePartition before its first request; an opener keeps its own SiteInstance, and a same-Profile page-initiated tab inherits the initiating SiteInstance.
- **Safety:** Development-gated, like the whole 0049–0054 group. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## `0050-ahoi-workspace-website-session-restore.patch`

- **Owner:** Desktop. `chrome/browser/sessions/session_restore.cc`, `chrome/browser/ui/browser_tabrestore.cc`: a restored tab reopens in its recorded website-session partition with the matching SessionStorage namespace.
- **Safety:** A corrupt binding never falls back to the shared default jar; the tab opens in a fresh, separate partition and the error is logged. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## `0051-ahoi-fixed-website-session-noopener.patch`

- **Owner:** Desktop. `content/browser/web_contents/web_contents_impl.cc`: a `noopener` window from a page in a non-default fixed partition stays in that partition instead of the BrowserContext default.
- **Safety:** Script access stays suppressed; only the storage authority is kept. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## `0052-ahoi-website-session-restore-authority.patch`

- **Owner:** Desktop. Session restore and tab restore read the binding with the Profile as authority and use the Profile's recovery binding (or a fresh context) for foreign or corrupt restored contexts.
- **Safety:** Never the shared default jar for an unverifiable binding. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## `0053-ahoi-workspace-session-cookie-restore.patch`

- **Owner:** Desktop. `chrome/browser/net/profile_network_context_service.cc` (+ one GN dependency on `//ahoi/browser/session:session_preferences`): Ahoi's persistent native website-session partitions (`Storage/ext/ahoi/…`) follow the regular profile's session-cookie restore policy.
- **Safety:** Other non-default partitions (extensions, guests) are unchanged. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## `0054-ahoi-empty-workspace-address-context.patch`

- **Owner:** Desktop. `browser_navigator.cc`: typed address-bar input in a selected Workspace without a visible tab opens a new foreground tab in that Workspace's session instead of navigating the hidden tab of another Workspace, and drops inherited opener and referrer.
- **Safety:** Applies only to browser-initiated `CURRENT_TAB` address-bar input. Details, evidence and gating are in the shared notes
  for 0049–0054 below.
- **Tests:** see the shared notes (guarded M153 build, visible two-account
  and restart journeys).
- **Rebase/removal:** see the shared notes.

## Shared notes for 0049–0054: M153 workspace website-session routing (development gate)

- **Owner:** Desktop; native Chromium M153, ordered after the fullscreen UI
  correction. `0049` selects a persistent fixed StoragePartition before a new
  WebContents is created, `0050` restores the same partition and SessionStorage
  namespace, `0051` preserves it for `noopener` windows, `0052` rejects a
  foreign or corrupt restored context instead of using the shared default jar,
  and `0053` gives only Ahoi's persistent native partitions the regular
  profile's session-cookie persist/restore policy. That last correction follows
  a visible `93dc235` restart in which the isolated context retained Bob's
  LocalStorage but lost its session cookie; Inbox retained Alice's cookie.
  `0054` prevents typed address-bar input in a tabless selected Workspace from
  navigating Chromium's still-active tab in another Workspace. A visible
  `79a7752` probe in a fresh "Leer-Test" Workspace changed the hidden Inbox
  tab to `?empty-probe=1` and showed Alice's Cookie after switching back;
  the correction creates a new foreground tab with the selected Workspace's
  partition before any request and clears inherited opener/referrer state.
- **Safety:** existing Workspaces are explicitly bound to their original default
  partition. New Workspaces get device-local random context IDs; local IDs,
  cookies, site data and grants never enter portable tree/sync records. The
  routing is disabled by default while M153's profile-wide native permission
  map is not yet scoped to the website-session context. Source composition or
  a cookie-only trial is not feature acceptance.
- **Tests:** guarded M153 build, then short visible two-account/restart journey
  on an isolated profile with the development feature enabled; afterward
  popup/noopener, restore, transfer, site-permission and extension boundaries.
- **Rebase/removal:** medium-to-high at navigation, restore and content popup
  seams. Keep the feature gated until the native permission boundary and the
  complete acceptance journey are proven.

## `0055-ahoi-group-before-unload.patch`

- **Owner:** Desktop. Routes `BrowserWebContentsDelegate::BeforeUnloadFired`
  through `ahoi::session::GroupPageClose` before the existing popup-overlay
  hook. Chromium offers all-or-nothing before-unload only for whole windows
  (`UnloadController`); Ahoi's group closes (Workspace deletion, archive,
  "close all temporary tabs", split close) need the same for a subset of tabs
  (crest-hardening handoffs 003 and 006). While a page belongs to a running
  group question the hook reports its answer and sets
  `proceed_to_fire_unload = false`, so an agreeing page is not closed before
  every page agreed and the semantic change is committed. Late answers of a
  cancelled group are swallowed, never closing the tab.
- **Safety:** pages outside a group question take the unchanged upstream and
  popup paths. No renderer, profile or permission change.
- **Tests:** guarded M153 build; CLOSE-GRP-01..04 and WS-DEL-01..05 visible
  journeys on the exact candidate.
- **Rebase/removal:** low; one delegate call and one GN dependency.

## `0056-ahoi-no-gaia-policy-invalidations.patch`

- **Owner:** Desktop (from crest-hardening handoff 004, H5/N1).
  `UserFmRegistrationTokenUploaderFactory` returns no service when the
  profile's cloud policy manager is the Gaia-based `UserCloudPolicyManager`.
  Ahoi disallows Google sign-in, so that manager can never register a client;
  its policy and remote-command invalidation listeners otherwise made every
  fresh profile check in with GCM, request FCM tokens and open MCS about 10 s
  after launch (`registration_request.cc … DEPRECATED_ENDPOINT`).
- **Safety:** profile-level management (`ProfileCloudPolicyManager`,
  enrollment token) keeps invalidations. No GCM code is removed; Web Push and
  `chrome.gcm` still start GCM when a site or extension uses them (product
  decision NET-GCM-02 pending).
- **Tests:** next guarded build; NET-GCM-01 fresh-profile 10-minute idle log and
  capture without `registration_request`, `android.clients.google.com` or
  `mtalk.google.com:5228`.
- **Rebase/removal:** low; one early return in a single factory.

## `0057-ahoi-route-external-links.patch`

- **Owner:** Desktop. In `app_controller_mac.mm`'s `OpenStartupTabsInBrowser`
  (reached from `-application:openURLs:`, the pre-launch `_startupTabs` queue
  and handoff), trusted `kNormal` http/https startup tabs are first offered to
  `ahoi::navigation::RouteExternalUrls` (overlay
  `ahoi/browser/navigation/link_routing_dispatch`). When routing takes them
  over, Chromium's last-profile open is skipped for exactly those URLs; the
  rest (stripped `google-chrome://` launches, `.webloc` shortcuts, other
  schemes) keeps the upstream path. One GN dependency on the new source_set in
  `chrome/browser:core`'s macOS deps, next to 0001's `//ahoi/browser/updater`.
- **Safety:** routing uses the main Profile's `ahoi.navigation.link_routing`
  (logical Workspace UUIDs only). It selects the target Workspace in a main
  window before the tab exists, or presents the fully separated Workspace's
  Profile window, so the website session is fixed before the first request.
  It never opens incognito; a Quick Window is not used for a Workspace with its
  own website session. URLs it accepted but cannot place go back to Chromium's
  default through a fallback callback; disabled routing returns them unchanged.
- **Tests:** `ahoi_navigation_unittests` (`LinkRoutingTest.*`),
  `ahoi_session_unittests` (`FindsEntryByWorkspaceId`); guarded build, then the
  WS-ISO-06 visible journey (rule to a `Vollständig getrennt` Workspace, Quick
  Window and hand-over from it, default route without a rule) on the exact
  candidate.
- **Rebase/removal:** low; one hunk in a file-local helper and one GN line.
  Context depends on 0001's `app_controller_mac.mm` include and
  `chrome/browser/BUILD.gn` hunk.

## `0058-ahoi-keyboard-shortcut-catalog.patch`

- **Owner:** Desktop. `BrowserView::LoadAccelerators` registers every
  rebindable Ahoi command through `ahoi::shortcuts::ShortcutRegistration`
  (overlay `ahoi/browser/navigation/keyboard_shortcut_registration`) instead
  of the fixed key list from 0001; `AcceleratorPressed` resolves a key to its
  catalog command first and runs it by id (`HandleAhoiShortcutCommand`, and
  `HandleAhoiSplitCommand` replacing the key-based split handler). Quick
  Window, sidebar Undo, the command bar and Save keep their 0001 handling;
  they are listed in the catalog but not rebindable yet (0085 makes them
  rebindable).
- **Safety:** defaults are the keys 0001 registered, plus Option+Tab for the
  new last-used-tab command (`SessionBridge::ActivateLastUsedTab`, active
  Workspace of the window only). A key Chromium's own accelerator table
  already registers for the view is never registered or unregistered by the
  catalog, so rebinding an Ahoi command hands such a key back to Chromium.
  Bindings are device-local profile prefs; conflicting changes are refused
  in the model, never overwritten.
- **Tests:** `ahoi_navigation_unittests` (`KeyboardShortcutsTest.*`,
  `ShortcutRegistrationTest.*`, `TabMruTest.*`); guarded build, then the
  WORKFLOW-03 visible journey (defaults, rebind, conflict, reset, last-used
  tab versus Control+Tab) on the exact candidate.
- **Rebase/removal:** medium; it rewrites the Ahoi blocks 0001 adds to
  `LoadAccelerators`, `AcceleratorPressed` and the split handler, so its
  context follows 0001 and 0026's fallthrough priority.

## `0059-ahoi-link-peek-context-menu.patch`

- **Owner:** Desktop. Adds `IDC_CONTENT_CONTEXT_AHOI_PEEK_LINK` (50119, in
  the free range after `OPENLINK_ISOLATED`) and one link item in
  `RenderViewContextMenu`, right after "Open link in new window": "Link in
  Vorschau öffnen" / "Open link in preview". Enabling and execution call the
  overlay hook `ahoi/browser/popup:link_peek` (one GN dependency), which asks
  the window's `PopupOverlayController` to show the link.
- **Safety:** shown only where "Open link in new tab" is allowed and the
  overlay can host the page (a normal window of the same Profile whose
  visible pane shows it, no other overlay open), and only for http/https.
  The preview is a real WebContents in the opener's StoragePartition, so it
  stays in the Workspace's website session; it follows the popup overlay's
  contract (Escape, focus, before-unload, sensitive-flow fallback to a
  window) and enters the tab tree, session restore or sync only when the
  user promotes it to a tab or split. The label is chosen at run time by
  locale, so no grd/xtb change is needed.
- **Tests:** guarded build, then the WORKFLOW-02 Peek journey (open, close
  keeps the page, promote to tab and to split without reload, same login)
  on the exact candidate.
- **Rebase/removal:** low; three local hunks and one GN line next to
  upstream's link items.

## `0060-ahoi-auto-peek-throttle.patch`

- **Owner:** Desktop. Registers `ahoi::popup::LinkPeekNavigationThrottle`
  (overlay `ahoi/browser/popup:link_peek_throttle`) in
  `CreateAndAddChromeThrottlesForNavigation`, next to 0001's developer
  profile throttle, plus its GN dependency in `chrome/browser:core`.
- **Safety:** the throttle is only added when the Profile opted in
  (`ahoi.peek.auto_from_saved_pages`, default off), for renderer-initiated
  primary-main-frame navigations with a user gesture. In `WillStartRequest`
  it cancels only a GET link click from a saved page of the tab tree to
  another site that the window's overlay can preview, and opens that link
  as a Peek after the cancellation. Same-site links, forms, script
  navigations, pages that are not saved and windows without an overlay go
  through unchanged; nothing ever switches account context or opens
  incognito.
- **Tests:** guarded build; the WORKFLOW-02 journey covers auto-peek on and
  off on the exact candidate.
- **Rebase/removal:** low; one include, one call and one GN line.

## `0061-ahoi-peek-shift-click.patch`

- **Owner:** Desktop. In `BrowserWebContentsDelegate::OpenURLFromTab`, a
  renderer-initiated link navigation with a user gesture and the
  `NEW_WINDOW` disposition (Shift-click on macOS) is offered to
  `ahoi::popup::PeekLink` when the Profile opted in
  (`ahoi.peek.shift_click`, default off); on success no window opens. One GN
  dependency on `//ahoi/browser/popup:link_peek`.
- **Safety:** off by default, so Shift-click keeps Chromium's new window.
  Context-menu, command and script-opened windows are browser-initiated or
  go through `AddNewContents` and are unaffected; if the overlay cannot show
  the preview, the normal window path runs.
- **Tests:** guarded build; the WORKFLOW-02 Peek journey covers Shift-click
  with the option on and off.
- **Rebase/removal:** low; one early-return block and one GN line.

## `0062-ahoi-no-gaia-list-accounts-without-signin.patch`

- **Owner:** Desktop (network silence). `GaiaCookieManagerService::
  TriggerListAccounts` returns early while `signin.allowed` is false, so no
  `https://accounts.google.com/ListAccounts` request is made.
- **Why:** the fresh-profile audit on installed `edced8d` (build 29) found
  four `ListAccounts` requests at startup
  (`artifacts/e2e/fresh-profile-network-audit-edced8d-20260925/`) although
  Ahoi disallows browser sign-in by default. Many Chromium callers read the
  cookie jar at startup; gating the single trigger covers all of them.
- **Safety:** callers keep the cached, not-fresh cookie-jar result, which is
  what they already handle while a request is pending. With sign-in allowed
  (never by Ahoi default), upstream behavior is unchanged.
- **Tests:** guarded build, then the fresh-profile network audit on the exact
  candidate must show no `accounts.google.com` origin.
- **Rebase/removal:** low; one early return in one function.

## Overlay-owned M152 compile corrections

The following follow-up fixes intentionally live in `overlay/chromium/src`
rather than the ordered patch series because they modify files already owned
by the overlay. Listing them as patches would apply each change twice during
deterministic composition.

- Arc Settings events use `CrLitElement.fire()` with the existing
  bubbling/composed detail contract.
- Arc journal partial I/O uses bounded `base::span` subviews.
- Arc split receipts use Chromium `raw_ptr` fields for non-owning session
  references.
- The CloudKit provider Core lifecycle is defined out of line to satisfy the
  Chromium style plugin without changing shutdown semantics.
- Sidebar split actions include M152's public tabs header, and the row paint
  unit no longer duplicates constants owned by its interaction unit.
- Sidebar presentation motion accepts the host's complete travel distance and
  exposes one clamped visibility fraction to Chromium layout and shadow code.
- Arc tests directly depend on the public session bridge API they include.

These corrections are covered by the same compile, visible runtime, focused
test, and overlay-composition gates described by the owning feature sections
above.

## `0089-ahoi-developer-document-subresources.patch`

- **Owner:** Desktop, Developer Toolkit DEV-09/14/15.
- **Change:** `ChromeContentBrowserClient::WillCreateURLLoaderFactory` adds
  the overlay's developer network adapter for document and dedicated-worker
  subresource factories, ahead of webRequest so extensions still see and can
  block the requests. Since 5 October 2026 (`b21aa146`) webRequest receives
  the factory's navigation ID only for navigation factories, as upstream
  does; 0094's subresource ID made it DCHECK on every subresource request
  of a webRequest extension (uBO Classic, AnyChat on e86c929f).
- **Test:** `ahoi_developer_toolkit_unittests`, devtoolkit journey 7/7 and
  `tools/desktop_e2e/webrequest-subresource-probe.sh` on installed b21aa146.
- **Rebase/removal:** modification-only; drop with the adapter.

## `0090-ahoi-temporary-header-lifetime-ui.patch`

- **Owner:** Desktop, Developer Toolkit temporary headers.
- **Change:** localized strings (en/de) for the current-tab versus persistent
  header lifetime selection used by the overlay editor.
- **Test:** Developer Toolkit unit and WebUI tests.
- **Rebase/removal:** resource-only; drop with the editor.

## `0091-ahoi-scoped-login-keychain-fallback.patch`

- **Owner:** Desktop, own Safe Storage keychain (Crest 148, patch 0079).
- **Change:** in relocated account homes the Safe Storage lookup is scoped
  to the existing user login keychain instead of waiting on the default
  search list; metadata-only evidence of the default/login keychain stays.
- **Test:** mock-keychain unit tests and installed windowed launches.
- **Rebase/removal:** modification of `crypto/apple`; drop when the
  relocated-home lookup no longer blocks upstream.

## `0092-ahoi-tab-local-cache-control.patch`

- **Owner:** Desktop, Developer Toolkit cache-off (DEV-09).
- **Change:** localized strings for the explicit tab-local cache policy; the
  policy itself lives in the overlay and is never persisted through origin
  profiles.
- **Test:** cache12 journey and native factory/navigation tests.
- **Rebase/removal:** resource-only.

## `0093-ahoi-native-document-factory-refresh.patch`

- **Owner:** Desktop, Developer Toolkit tab-cache policy.
- **Change:** build wiring for `DocumentLoaderFactoryRefresh`, which refreshes
  document and dedicated-worker factories when the tab-cache policy changes
  while keeping unrelated header rules. Since 5 October 2026 its two new
  files (`content/public/browser/document_loader_factory_refresh.h`,
  `content/browser/renderer_host/document_loader_factory_refresh.cc`) live
  unchanged in the overlay, so the patch is modification-only.
- **Test:** focused Mojo/content tests; cache12 journey.
- **Rebase/removal:** drop with the tab-cache policy.

## `0103-ahoi-split-restore-focus.patch`

A restored split comes back with the Omnibox focused and no pane focused.
Upstream only moves focus into the split when a *different* pane already had
it, so after a session restore every pane stayed unfocused even though the
correct pane was active. The patch extends the `kAdded` condition to focus the
active pane whenever no visible pane holds focus. Membership, layout, ratios
and the active pane were already correct (SPLIT-21/SPLIT-03).

## `0102-ahoi-no-ai-settings-or-model-components.patch`

AhoiBrowser ships no AI platform (`ahoi/app/startup_policy.cc` disables the
AI features at startup). M156 nevertheless showed Settings → "KI-Innovationen"
(user report, 25 October 2026): its new default-enabled `SkillsEnabled` control
alone made `showAiPage` true, because upstream shows the page when any AI
control is visible. A fresh profile also downloaded the Optimization Guide
on-device model manifest, since `ManifestMonitor` registers that component
unconditionally, and registered Glic's Actor Safety Lists component.

- `settings_ui.cc`: `showAiPage` is always false and the Glic state update no
  longer re-enables it, so the `/ai` route and its menu entry stay
  unregistered whichever AI control a later roll adds. The individual control
  values remain unchanged.
- `optimization_guide_on_device_model_installer.cc`: the manifest component
  is registered only while on-device model execution
  (`OptimizationGuideModelExecution`) is enabled; no manifest means no model
  download.
- `registration.cc`: Actor Safety Lists register only with `GlicActor`.
- `main_menu_builder.mm`: the macOS View menu no longer offers "Always show
  AI Mode"; the command stays defined for the omnibox context menu, which
  already hides it while the feature is off. Google Lens is not feature-locked
  (decision D1'): `ahoi/browser/privacy/privacy_defaults.cc` defaults the Lens
  overlay setting to disabled and the NTP camera and region search prefs to
  false, and policy can enable them again. "Always show Google Lens button"
  therefore stays in the View menu. It stays greyed out even with Lens enabled
  while upstream's default-disabled `LensOverlayOmniboxEntryPoint` is off.
- **Test:** `tests/repository/test_ai_debloat_contract.py`; at build time
  `tools/check_ai_debloat.py` verifies these postimages, that every deny-listed
  feature still exists and that the reviewed AI settings values and
  component updater installer policies are unchanged. Installed E2E: Settings without
  "KI-Innovationen", no `OptimizationGuideModelsManifest` in a fresh profile.
- **Rebase/removal:** keep while Ahoi has no AI platform; on a roll, review new
  AI controls/components the check reports instead of extending the allowlist
  blindly.

## `0101-ahoi-thumbnail-overlay-scrollbar-edges.patch`

Every tab capture lost a scrollbar-wide strip at its right and bottom edge:
`ThumbnailTabHelper::GetInitialCaptureInfo()` insets both edges by the web
theme's scrollbar track width, and the background video capturer crops the
same insets. With macOS overlay scrollbars the page lays out under that strip
and the scrollbar fades out when idle, so the strip is real viewport content.
The split hover preview fits complete captures since 129303f8 and showed the
missing strip (ARC14 visual acceptance, 19 October 2026). The inset is now
zero while the web theme uses overlay scrollbars; classic always-visible
scrollbars keep Chromium's clipping. Normal hover and drag cards keep their
crop logic, but their source now includes that edge too, so their 224:126
crop shifts or widens by up to one scrollbar width. Known limits: a capture
taken while an overlay scrollbar is still visible after scrolling, or of a
page with its own `::-webkit-scrollbar` track, may show the scrollbar. A
public `GetInitialCaptureInfoForTesting()` exposes the private geometry.

- **Test:** `SidebarDragImageTest.CaptureKeepsOverlayScrollbarEdges` in
  `ahoi_sidebar_tree_unittests`.
- **Rebase/removal:** drop when upstream stops clipping overlay scrollbars.

## `0100-ahoi-split-maximize-hidden-pane-bounds.patch`

Maximizing the active split pane hid its siblings but left their split
rectangles, because views layout skips hidden children with empty bounds; the
hidden panes then still reported their old geometry (17 October 2026, floating
browser tests on 3d20d653). `MultiContentsView::ToggleActivePaneMaximized()`
now clears the bounds of each hidden sibling; restoring lays them out again.

- **Test:** `TwoThreeFourPanes/AhoiSplitMaximizeBrowserTest.PreservesPagesAndRestoresBeforeMembershipChanges/*`
  in `multi_contents_view_browsertest.cc` (Native22/93).
- **Rebase/removal:** drop when upstream maximize clears hidden pane bounds.

## `0099-ahoi-settings-sail-icon.patch`

The AhoiBrowser entry of the Settings menu pointed at
`chrome://theme/IDR_PRODUCT_LOGO_32`, which the theme source does not serve,
so the menu showed a broken image (user report, 13 October 2026). The entry
now uses a monochrome `settings:ahoi-sail` glyph, added to both 24 px
`settings` iconsets, so it follows the menu's icon colour, size and selected
state like every other entry. 0001's dedicated `<img>` styling is removed.

## `0098-ahoi-browser-import-sources.patch`

User report, 13 October 2026: the standard import dialog listed only Arc and
the HTML file although Safari, Firefox, Chrome, Brave and Vivaldi were
installed. macOS 27 denies AhoiBrowser other apps' data without asking
(`kTCCServiceSystemPolicyAppDataDetailed`, Safari's Bookmarks.plist), so
Chromium's own Safari/Firefox detection silently found nothing; Chromium also
has no macOS importer for Chromium-family browsers. Lead decision A:

- `ImporterList` appends `ahoi/browser/importer/chromium` detection: every
  readable Chrome, Brave, Vivaldi and Edge profile (`TYPE_CHROMIUM = 7`,
  macOS only, IPC traits extended), then each installed browser whose data
  macOS blocks as a disabled entry
  (`ImporterSourceProfileDisabledReason::kAccessBlocked`). The browser
  process rejects disabled entries as before.
- The dialog shows a notice naming the blocked browsers with an "Open Full
  Disk Access" button (fixed `x-apple.systempreferences` URL opened by the
  handler) and preselects the first available source.
- The overlay adapter `chrome/utility/importer/ahoi_chromium_family_importer`
  (registered in `chrome/utility/BUILD.gn` and `importer_creator.cc`) imports
  bookmarks and visible HTTP(S) history through the existing ProfileWriter
  path. The
  overlay reader parses Bookmarks JSON and reads History from a private
  temporary copy; the source browser is never written. New visit source
  `SOURCE_CHROMIUM_IMPORTED = 9` / `VISIT_SOURCE_CHROMIUM_IMPORTED = 4` and
  SQL tag `AhoiChromiumImport`. Passwords, cookies and extensions are not
  imported.

Tests: `ahoi_chromium_import_unittests` (profile order, blocked detection via
an unreadable file, bookmarks shape, history copy without source change) and
the installed-dialog journey with all installed browsers.

## `0097-ahoi-active-workspace-extension-ui.patch`

Extension action, menu, toolbar and contextual side-panel lookups reject tabs
outside the window's active Workspace. Native non-tab delegate contexts remain
available. An empty Workspace clears stale request-access confirmation, and
late side-panel callbacks recheck the tab handle and active Workspace before
showing content. Chromium's extension, Profile and permission ownership remain
authoritative; these checks do not grant access or create another tab model.

Hook seam (16 November 2026, P9 #70): the eight checks call
`ahoi::hooks::IsCurrentTabInActiveWorkspaceForNavigation()` from
`ahoi/browser/hooks/ahoi_hooks.h`, and the five targets depend on
`//ahoi/browser/hooks` instead of `//ahoi/browser/session:session_restore_integration`.
The hook forwards to the unchanged session function once `0171` installed it;
unset, it returns `std::nullopt`, which every caller already treats as "no
Workspace information" and answers with Chromium's active tab, exactly as the
session function did before a Workspace provider existed.

## `0096-ahoi-tab-switcher.patch`

The Arc-style tab switcher (user decision 6 October 2026, design reference
`design/references/2026-10-06/01`). `BrowserView::HandleAhoiShortcutCommand`
handles the rebindable catalog command `tab.switcher` (default ⌃T) by
creating, on first use, one `ahoi::tab_switcher::TabSwitcherController`
(`overlay/.../ui/tab_switcher`) per window, like the command bar, and
toggling it. The controller lists only the open tabs of the window's active
Workspace and shows its panel through the shared `ModalOverlayController`.
The destructor resets it next to the command bar controller, before the
modal overlay it uses. `chrome/browser/ui` gains a dependency on
`//ahoi/browser/ui/tab_switcher`.

## `0095-ahoi-action-toasts.patch`

Ahoi's action confirmations (user decision 6 October 2026, from the Crest
community review in `docs/reviews/2026-10-06-crest-adoption.md`). The minimal
chrome otherwise gives no feedback for some actions. Two browser-side triggers
call `ahoi::toast::Show` (`overlay/.../ui/toast`), which uses Chromium's own
per-window `ToastController` with Ahoi's text and icon:
`ToastId::kCopiedToClipboard` is registered unconditionally and fully
overridden, so no Chromium toast ID is added.

- `BrowserWebContentsDelegate::OpenURLFromTab`: a user-gesture link opened
  as `NEW_BACKGROUND_TAB` (⌘-click, middle click) shows "Im Hintergrund
  geöffnet".
- `BrowserView::SaveCurrentTabToAhoiTree` (⌘D) shows "Tab gespeichert" after
  a successful save.

The delegate target gains a dependency on `//ahoi/browser/ui/toast`. Sidebar
triggers (archive, move to Workspace, copy links) live in the overlay.
Journey: `tools/desktop_e2e/toast-confirmations-journey.sh`.

## `0094-ahoi-document-factory-navigation-id.patch`

An actual installed72 native UI test found configured document headers absent,
while the same-origin worker headers passed. Document factories created before
commit had omitted the existing ContentClientParams navigation ID, causing the
Ahoi proxy to bind the previous RFH navigation. Carry matching pending/committed
configuration IDs through private factory helpers, including factory refresh.
All existing origin/frame/generation/navigation guards remain. Two document browser
regressions added. Source application check only; not built or runtime accepted.
Evidence: `artifacts/tests/document-factory-navigation-id-20261003/README.md`.

## `0104-ahoi-stream-promise-detach-check.patch`

Upstream gap in four stream promises: both tee engines' `cancel_promise_`, the
`pipeTo` promise and the pending promise of `WritableStream.abort()`. A page may
drop such a stream while the promise can never settle, for example a clone it
cancelled, a pipe stuck on a write that never ends, or an abort algorithm that
never returns. The resolver then dies unsettled, and with DCHECKs on, as in the
development build, the renderer dies at `script_promise_resolver.cc:68`. Seen as
a crash while scrolling location.guru. A probe over the stream API found the
other two by dropping pending promises and collecting garbage; every other
stream resolver either suppresses the check already or survived that probe.
Release builds are not affected. The user approved this exception to the Control
Surface's "no new Chromium patch" on 31 October 2026.

## `0111-ahoi-webstore-icon-is-optional.patch`

Upstream Chromium treats the Chrome Web Store's store logo as an install gate:
`extensions/browser/webstore_install_helper.cc` aborts the whole Web Store
install with `kIconError` and the message `Image decode failed` whenever that
image cannot be fetched or decoded. The logo is decorative — it is not part of
the package, the CRX signature or the permission decision — yet that gate ties
every Web Store install to an unrelated Google image host. Ahoi keeps
unreviewed `googleusercontent.com` image hosts blocked, and the user reported
exactly this failure while Ahoi kept trying to install uBlock Origin Lite. After
this patch a missing or undecodable logo leaves the parsed manifest intact and
the install continues with the extension's own manifest icon; no install fails
because of a decorative image, and no repeated "Image decode failed" message can
appear. The blocked image host stays blocked. Repository contract:
`tests/repository/test_extension_install_contract.py`.

## `0112-ahoi-command-bar-web-suggestion-strings.patch`

- **Owner:** Desktop (command bar web suggestions, 7 November 2026).
- **Change:** strings only. `IDS_AHOI_COMMAND_BAR_WEB_SUGGESTION` ("Web
  suggestion" / "Web-Vorschlag", the accessible description of a web row)
  next to the command bar key hints, and the AhoiBrowser settings section
  `IDS_SETTINGS_AHOI_COMMAND_BAR_SECTION` ("Command bar" / "Befehlsleiste")
  with its toggle `IDS_SETTINGS_AHOI_COMMAND_BAR_WEB_SUGGESTIONS` ("Web
  suggestions in the command bar" / "Web-Vorschläge in der Befehlsleiste") and
  `_SUBLABEL`, which says that the typed text is sent to the search engine.
  The three settings strings are registered in
  `settings_localized_strings_provider.cc` after `ahoiGlassEnabledSublabel`;
  `de` and `en-GB` translations are appended. The toggle itself is the overlay
  page `ahoi_page.html.ts` (pref `search.suggest_enabled`, default off).
- **Safety:** strings only.
- **Tests:** `tools/check_ahoi_translations.py` on a patched checkout;
  `ahoi_command_bar_unittests` (row description); the settings WebUI test
  `commandBarWebSuggestionsAreOptIn`.
- **Rebase/removal:** trivial; resource files only.

## `0113-ahoi-command-bar-design-a-strings.patch`

- **Owner:** Desktop (command bar design A, guessed website, preview card,
  7 November 2026).
- **Change:** strings only, after `IDS_AHOI_COMMAND_BAR_WEB_SUGGESTION`: the
  footer hint `IDS_AHOI_COMMAND_BAR_HINT_SITE_SEARCH` ("Website search" /
  "Website-Suche"), the search row label `IDS_AHOI_COMMAND_BAR_SEARCH_WITH`
  ("Search with ENGINE" / "Mit ENGINE suchen"), the group headers
  `IDS_AHOI_COMMAND_BAR_GROUP_WEB`, `_GROUP_WEB_SOURCE` ("Suggestions from
  ENGINE" / "Vorschläge von ENGINE") and `_GROUP_LOCAL` ("Tabs · Bookmarks ·
  History" / "Tabs · Lesezeichen · Verlauf"), the guessed-website row
  `IDS_AHOI_COMMAND_BAR_WEBSITE` ("Website") and `_WEBSITE_HINT` ("Preview" /
  "Vorschau"), the row kinds `IDS_AHOI_COMMAND_BAR_KIND_OPEN_TAB`,
  `_KIND_SAVED_PAGE`, `_KIND_HISTORY` ("Offener Tab", "Gespeichert",
  "Verlauf"), and the preview card lines `IDS_AHOI_COMMAND_BAR_PREVIEW_*`
  ("Noch nicht geöffnet – kein Vorschaubild", "Nie besucht", "Zuletzt besucht
  TIME", "Website-Vorschlag"). `de` and `en-GB` translations are appended;
  their ids are grit fingerprints of text and meaning. The settings sublabel
  `IDS_SETTINGS_AHOI_COMMAND_BAR_WEB_SUGGESTIONS_SUBLABEL` from 0112 now also
  says that a website name guessed from the typed text is looked up in DNS;
  its two translations are replaced under the new fingerprint.
- **Safety:** strings only.
- **Tests:** `tools/check_ahoi_translations.py` on a patched checkout;
  `ahoi_command_bar_unittests`.
- **Rebase/removal:** trivial; resource files only.

## `0114-ahoi-media-handoff-safari.patch`

- **Owner:** Desktop (V1 Safari handoff, issue #5, 9 November 2026).
- **Change:** registers the automatic Safari handoff of ADR 0014
  (`overlay/chromium/src/ahoi/browser/media_handoff/`, target `auto_handoff`).
  `chrome_content_browser_client_navigation_throttles.cc` adds
  `SafariRuleNavigationThrottle` on macOS before the Peek throttle, so a site
  with a Safari rule opens in Safari also from a link on a saved page.
  `page_load_metrics_initialize.cc` adds `PlaybackSignalObserver` on macOS.
  `browser_prefs.cc` registers the two device-local list prefs
  `ahoi.media_handoff.safari_sites` and `ahoi.media_handoff.no_notice_sites`.
  `components/infobars/core/infobar_delegate.h` gets the identifier
  `AHOI_MEDIA_HANDOFF_INFOBAR_DELEGATE = 141` for the in-tab notice. The GN
  files add the matching deps (`chrome/browser:core` and
  `page_load_metrics:impl` on macOS, `chrome/browser/prefs`).
- **Safety:** the throttle only cancels a navigation after Safari was asked to
  open the sanitized address; it never runs in private windows and ignores
  POST and script navigations without a user gesture. No new IPC.
- **Tests:** `ahoi_media_handoff_unittests`; visible E2E of AK1/AK2/AK4/AK5
  under `artifacts/e2e/`.
- **Rebase/removal:** small; the infobar identifier must stay above the last
  upstream value.

## `0115-ahoi-playback-signal-use-counters.patch`

- **Owner:** Desktop (V1 Safari handoff, issue #5, 9 November 2026).
- **Change:** the renderer signals of ADR 0014 as Blink use counters
  `kAhoiUnsupportedKeySystemRequest = 9000`, `kAhoiMediaUnsupported = 9001`
  and `kAhoiEncryptedMediaWithoutKeys = 9002` (`web_feature.mojom`, values far
  above upstream so a roll cannot collide silently). `MediaKeySystemAccessInitializer::RequestNotSupported` counts a
  rejected key system other than Clear Key; `HTMLMediaElement` counts
  a format error reported by the player (no supported stream; opaque media is
  never counted) and a resource whose content type it cannot play, but not an
  empty `src`, a rejected URL or a missing frame; `MediaSource::addSourceBuffer` counts an unsupported type;
  `HTMLMediaElementEncryptedMedia::Encrypted` counts protected media (an
  `encrypted` event) while the element has no MediaKeys, whatever the codec
  (issue #87: with H.264/AAC built in, the codec failure no longer fires for
  avc1/mp4a). The
  counters reach the browser through the existing page-load-metrics feature
  channel; no page content leaves the renderer.
- **Safety:** counting only; no behaviour change of EME, media or MSE.
- **Tests:** visible E2E with `fixtures/e2e/drm_handoff/serve.py` (a
  CENC-protected stream plus key system shows the notice; clear H.264 plus key
  system and a key-system probe alone do not).
- **Rebase/removal:** trivial; five small insertions.

## `0116-ahoi-infobar-below-navigation-surface.patch`

- **Owner:** Desktop (V1 Safari handoff, issue #5, 10 November 2026).
- **Change:** in the Ahoi shell the top container does not advance the client
  area because the navigation surface floats over the content card. Infobars
  were therefore laid out at the window top, under that surface, which hid
  their text and buttons (observed with the V1 media-handoff notice).
  `BrowserViewTabbedLayoutImpl::CalculateProposedLayout` remembers the top
  container's bottom edge in the Ahoi shell and starts a visible infobar there
  while the toolbar is visible; the content still starts below the infobar.
  Non-Ahoi windows keep the upstream layout. The rule depends on where the
  top container hangs, not on the window state (issue #55, 16 November
  2026): while immersive fullscreen hosts it in its overlay widget,
  `ahoi_navigation_bottom` stays 0 and the infobar follows upstream (client
  top plus reveal offset); during the enter and exit transitions, when
  `window_state` already reports fullscreen but the container still hangs in
  the browser view, the infobar stays below it. Do not restore a
  `!is_fullscreen(...)` condition on rebase.
- **Safety:** layout only; no new state, IPC or input handling.
- **Tests:** visible E2E of the V1 notice under `artifacts/e2e/`.
- **Rebase/removal:** small. Extends the `!IsAhoiShell(views())` top
  container branches from `0001k`; the previous revision of the file comes
  from `0048`, and `0230` stacks on this patch in the same file.

## `0117-ahoi-safe-storage-key-guard.patch`

- **Owner:** Desktop (P3, issue #61).
- **Change:** a missing, unreadable or wrong Safe Storage key no longer
  destroys data. `KeychainPassword` writes an item only when the browser's
  gate allows it (data directory without profile data), only with a new
  random secret and only through the new add-only
  `KeychainV2::AddGenericPasswordIfAbsent`; with a gate the legacy secret of
  `0079` is not adopted. `KeychainKeyProvider` asks the installed check
  whether the secret belongs to the data directory, retries, keeps the key
  callback pending and asks the handler installed by
  `//ahoi/browser/os_crypt` instead of reporting a missing key;
  `PrefHashStoreImpl` keeps a tracked preference whose encrypted hash does not
  verify while its HMAC still holds. `--ahoi-safe-storage-test-item` selects a
  test item for E2E runs.
- **Safety:** fail-closed. No gate, check or handler installed means the
  behaviour of `0079` (unit tests, other embedders, `--use-mock-keychain`),
  except that the write is add-only. The HMAC fallback follows
  `kDisallowLegacyPrefMacFallback`.
- **Tests:** `ahoi_os_crypt_unittests`; upstream `KeychainPasswordTest.*`,
  `KeychainKeyProviderTest.*`, `PrefHashStoreImpl*`; E2E plan in
  `overlay/chromium/src/ahoi/browser/os_crypt/README.md`.
- **Rebase/removal:** last in `series`. Builds on `0079` (item name, legacy
  adoption) and `0091` (login keychain scope) in the same files. Derived from
  Helium and ARDIA, see `docs/THIRD_PARTY_REVIEW.md`.

## `0118-ahoi-background-test-mode.patch`

- **Owner:** Desktop (P2 focus-free test mode, issue #62, 12 November 2026).
- **Change:** `-[AppController mainMenuCreated]` calls
  `ahoi::InstallBackgroundTestModeIfRequested()` first, before the first
  window exists
  (`overlay/chromium/src/ahoi/browser/ui/shell/background_test_mode_mac.{h,mm}`).
  `chrome/browser/BUILD.gn` adds the dep
  `//ahoi/browser/ui/shell:background_test_mode_mac` to the macOS part of
  `core` as its own `deps +=` statement.
- **Safety:** without `--ahoi-background-test-mode` the call returns at once.
  With the switch it only takes effect together with an explicit
  `--user-data-dir` that is absolute and separate from the default data
  directory; the rule is the same in every build
  (`background_test_mode.{h,cc}`, `BackgroundTestModeTest`). No profile, pref,
  IPC or sandbox change.
- **Tests:** `ahoi_navigation_surface_state_unittests`
  (`BackgroundTestModeTest.*`) and `ahoi_control_unittests`
  (`ControlSocketPathTest.*`, `WindowSnapshotTest.*`). The runtime evidence
  (`lsappinfo front`, two instances side by side, the picture with a locked
  screen) is taken at the installed candidate, see `docs/TESTING.md`.
- **Rebase/removal:** small; last in `series`. Written against
  `157.0.8103.79`, where `app_controller_mac.mm` is byte-identical to
  `156.0.8078.80`; the three hunks share no context line with `0001`, `0057`,
  `0060` or `0114`, so they apply to the pristine file and to the composed one.

## `0120-ahoi-first-run-setup.patch`

- **Owner:** Desktop (P8 first-run setup, issue #66, 12 November 2026).
- **Change:** part A: `StartupBrowserCreatorImpl::DetermineURLsAndLaunch`
  calls `ahoi::startup::MaybeShowFirstRun()` in the `kDeferToChromium` case
  right after `RestoreOrCreateBrowser`; `chrome/browser/ui/startup/BUILD.gn`
  depends on `//ahoi/browser/ui/startup:first_run`. Part B:
  `import_data_dialog.ts` preselects the source named by
  `chrome://settings/importData?ahoiSource=<key>` (keys of
  `GetFirstRunSourceInfo`) and sets the select once its options exist; an
  unknown or unavailable source falls back to the first available one. Part
  C: `SettingsUI::RegisterProfilePrefs` registers
  `import_dialog_saved_passwords` with `false`, so passwords are imported
  only after an explicit choice on every path.
- **Safety:** `MaybeShowFirstRun` checks the five conditions itself (empty
  data directory, process start, new regular profile, no command line
  intent); `--no-first-run` keeps the E2E fixtures unchanged.
- **Tests:** `ahoi_first_run_unittests`, `ahoi_chromium_import_unittests`;
  `import_data_dialog_test.ts` (`AhoiPreselectsTheRequestedSource`,
  `AhoiFallsBackWithoutTheRequestedSource`, macOS only).
- **Rebase/removal:** the startup hunk sits inside the `0001` startup seam;
  the dialog hunk next to the initial choice of `0098`.

## `0121-ahoi-interrupted-restore-and-page-first-shortcuts.patch`

- **Owner:** Desktop (F4, issue #68, 12 November 2026).
- **Change:** part A: the Ahoi continue path reopens the last session only
  through `RestoreAttemptGuard::BeginAttempt()` (mark committed before the
  restore starts), fills `StartupPolicyContext::has_interrupted_restore`
  from the guard, and "start without tabs" in the startup choice settles an
  interrupted attempt (`DeclineInterruptedSession`). Part B: on macOS,
  `BrowserView::PreHandleKeyboardEvent` offers a key-down of a rebindable
  Ahoi catalog shortcut to the page first
  (`ahoi::shortcuts::PageFirstShortcutGate`, `NOT_HANDLED_IS_SHORTCUT`);
  `HandleKeyboardEvent` tells the gate when the page handed it back, and the
  redispatch then runs the command as before. A second press within
  600 ms on the same page runs the Ahoi command through the focus manager
  and is not offered to the page again. The gate runs before
  `BrowserWidget::PreHandleKeyboardEvent`: on macOS the widget reports every
  main-menu key equivalent as a shortcut, Ahoi's ⌘K among them, so a gate
  behind it never ran for ⌘K and a page that kept ⌘K kept every press
  (wave 2b, #68 K3). Not offered to the page:
  keys pressed in an editable field (they keep Ahoi first, e.g. ⌃T
  instead of Cocoa's transpose) and sidebar Undo (⌘Z).
- **Safety:** Chromium's own accelerators and their menu key equivalents
  (`FindCommandIdForAccelerator` succeeds) are untouched; so is shortcut
  recording. An Ahoi binding on a main-menu item (⌘K, ⌘L, ⌘D) does go
  through the gate. A second press whose Ahoi command declines
  (`ProcessAccelerator` fails, e.g. the command bar in an app window)
  continues to the widget and so to the page. Known limit: if the page has
  not yet answered the first press when the second one runs the command,
  its late unhandled return redispatches the command once more. Private profiles neither set nor read the restore mark;
  Chromium's crash path keeps priority.
- **Tests:** `ahoi_session_unittests` (`RestoreAttemptGuard*`,
  `StartupPolicy*`), `ahoi_navigation_unittests`
  (`PageFirstShortcutGate*`); E2E at the candidate.
- **Rebase/removal:** both startup hunks sit in the `0001` seam after
  `0120`; the keyboard hunks follow `0058`.

## `0130-ahoi-request-policy-purpose-and-websocket.patch`

- **Owner:** Desktop (F1 request policy, issue #60, 13 November 2026).
- **Change:** `WebSocketFactory::CreateWebSocket` asks
  `ahoi::ShouldBlockWebSocket()` before the throttler and answers a blocked
  handshake with `OnFailure(…, net::ERR_BLOCKED_BY_CLIENT)`; the
  `URLLoader::OnReceivedRedirect` hunk of `0110` now passes the request's
  traffic annotation to `ahoi::ShouldBlockRedirect()`. Every exception of the
  overlay policy is a pair of purpose (annotation) and host (`kExceptions`);
  a host alone grants nothing.
- **Safety:** a WebSocket is judged only when the browser process opened it
  or its origin is not a page context (`chrome://`, `chrome-untrusted://`,
  `devtools://` and other browser UI); a page's or a user-installed
  extension's handshake is untouched. The phone
  passkey tunnel (`cable.ua5v.com`, `cable.auth.com`) is outside the Google
  families.
- **Tests:** `ahoi_google_request_policy_unittest`
  (`ExceptionsArePairsOfPurposeAndHost`, `RedirectKeepsThePurpose`,
  `BrowserWebSocketsToGoogleAreBlocked`, `PageWebSocketsAreUntouched`,
  `BrowserUiWebSocketsAreJudged`, `PhonePasskeyTunnelStaysReachable`,
  `BranchedCompletionIsThePurpose`);
  `tests/repository/test_browser_request_policy.py`; the NetLog journey of
  #60 at the candidate.
- **Rebase/removal:** stacks on `0110` (its redirect hunk); the WebSocket hunk
  sits next to the throttler check in `websocket_factory.cc`.

## `0160-ahoi-auto-pip-global-switch.patch`

- **Owner:** Desktop (P6, issue #64, 13 November 2026).
- **Change:** the default of `ContentSettingsType::AUTO_PICTURE_IN_PICTURE`
  is the global switch and starts at "allow"
  (`content_settings_registry.cc`); the "Allowed" option of
  `chrome://settings/content/autoPictureInPicture` now stores "allow"
  instead of "ask". `AutoPictureInPictureTabHelper` treats a stored "ask" as
  allowed (`ahoi::auto_pip::EffectiveSiteSetting`) and shows no per-site
  prompt in the floating window; an explicit "block", global or per site,
  still wins. A window the user closed while its tab stays in the background
  does not reopen until the tab has been in the foreground again
  (`ahoi::auto_pip::ReentryGuard`, released on tab activation, on an
  uncovered window and on `OnVisibilityChanged(VISIBLE)`). A tab the user
  muted counts as silent (`ahoi::auto_pip::CountsAsAudible`). Closing the floating window from its
  own UI or as a window never pauses the video
  (`VideoOverlayWindowViews::CloseAndPauseIfAvailable`,
  `OnNativeWidgetDestroyed`). `kAutoPictureInPictureOnWindowOccluded` is on,
  so an app switch starts automatic picture-in-picture only when the browser
  window is really covered. The rest of Chromium's media eligibility
  (playing, audio focus, safe URL, recently audible) is untouched.
- **Safety:** no new permission path; incognito inherits the "allow"
  default like any other non-sensitive content setting default.
- **Tests:** `ahoi_media_unittests` (`AutoPipPolicyTest.*`); Chromium
  `unit_tests` `VideoOverlayWindowViewsTest.*` (close expectations now
  `Close(false)` / `OnWindowDestroyed(false)`). Chromium's
  `AutoPipSettingHelperTest` and the auto-PiP browser tests still assume the
  upstream "ask" default and are not part of Ahoi's test set. E2E at the
  candidate.
- **Rebase/removal:** modification-only hunks in upstream files no other
  patch touches; drop with `overlay/chromium/src/ahoi/browser/media/auto_pip_policy.*`.

## `0161-ahoi-pip-window-corners-edge-pinch.patch`

- **Owner:** Desktop (Z6, issue #82, 13 November 2026).
- **Change:** `VideoOverlayWindowViews` feeds user drags to
  `ahoi::pip::PipWindowPlacement`: moves made while the primary button is
  held, and pointer samples that `ahoi::pip::WindowDragMonitor` takes once a
  frame after `NSWindowWillMoveNotification` until the release (the window
  server moves a background-dragged window and reports the frame only at the
  end). When the existing
  `enable_controls_after_move_timer_` fires with the button up, the window
  animates (`PictureInPictureBoundsChangeAnimation`) into the nearest corner
  of its work area, carried by the release velocity, or parks at an outer
  edge of the horizontally reachable screen area with a 28 px handle when
  at least 40 % of it was dropped beyond that edge. While parked the hit test
  returns `HTCLIENT`, controls stay hidden, and a left click brings the
  window back into a corner on that side. A trackpad pinch over the window
  (`ahoi::pip::MagnifyGestureMonitor`, an `NSEvent` local monitor limited to
  this window) scales it with the video's aspect ratio, accumulated over the
  gesture, keeping the snapped corner fixed and staying within min/max size
  and the work area. A new session (`ShowInactive`) starts unparked. None of
  this touches playback.
- **Safety:** Chromium's forced tucking keeps priority (it stops Ahoi's
  animation and drops a pending drag; the parked state survives); magnify
  events over any other window pass through unchanged. Document
  picture-in-picture windows are not covered.
- **Tests:** `ahoi_media_mini_player_ui_unittests` (`PipWindowGeometryTest.*`,
  `PipWindowPlacementTest.*`); E2E at the candidate.
- **Rebase/removal:** applies after `0160` in `video_overlay_window_views.*`
  and the overlay `BUILD.gn`; drop with
  `overlay/chromium/src/ahoi/browser/ui/media/pip_window_*`.

## `0170-ahoi-control-indicator-client-names.patch`

- **Owner:** Desktop, control surface (P12 #72 and Z7 #83, 14 November 2026).
- **Change:** strings only. The sidebar control indicator names the connected
  clients and disconnects them one by one:
  `IDS_AHOI_CONTROL_SIDEBAR_CLIENT_NAMES` ("Control active · $1" /
  "Steuerung aktiv · $1"), `IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT_CLIENT`
  ("Disconnect $1" / "$1 trennen") and `IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT_ALL`
  ("Disconnect all clients" / "Alle Clients trennen"), after
  `IDS_AHOI_CONTROL_SIDEBAR_DISCONNECT` from `0001`; the German translations
  follow its `de` line. The view is the overlay
  `ahoi/browser/ui/sidebar/sidebar_control_indicator_view.*`.
- **Safety:** strings only; client names reach the view already stripped of
  control and direction characters (`control_text.*`).
- **Tests:** `tools/check_ahoi_translations.py` on a patched checkout;
  `ahoi_control_unittests` (`DisplayClientName`).
- **Rebase/removal:** trivial; resource files only. The integration
  regenerates `config/patch-upstream-anchors.json`, since the composed
  `generated_resources.grd` and `generated_resources_de.xtb` change.

## `0140-ahoi-tab-list-shortcuts.patch`

- **Owner:** Desktop (Z2 "Tabs im Alltag", issue #78, 13 November 2026).
- **Change:** the last fallback of `BrowserView::HandleAhoiShortcutCommand`
  hands any remaining catalog id to
  `ahoi::sidebar::RunBrowserSidebarTabListCommand(tree, command_id)` instead
  of returning `false`. That overlay function (`sidebar_tab_list_host.cc`)
  runs `tab.close-all` (temporary tabs of the active Workspace, asks from ten
  on, ⌘Z reopens them), `tab.toggle-mute-all` (mutes every tab of the
  window, or unmutes them once all are muted) and the menu-only tab-list
  commands `tab.*`, `group.*`, `sidebar.toggle-bookmark-shelf` and
  `browser.bookmark-manager` (`sidebar_tab_list_commands.cc`), and returns
  `false` for every other id, so unknown ids keep today's result.
- **Safety:** no new include (the sidebar host header is already included);
  "close" commands close live tabs and keep saved rows, except
  `tab.close-duplicate-pins`, which removes duplicate saved rows as one ⌘Z
  step; the command dispatch keeps its page-first gate from `0121`.
- **Tests:** `ahoi_navigation_unittests`
  (`KeyboardShortcutsTest.TabListCommandsAreRebindableWithFreeDefaults`,
  `KeyboardShortcutsTest.EverydayTabListCommandsAreInTheCatalog`),
  `ahoi_sidebar_tree_unittests` (`SidebarTabListPolicyTest*`); E2E at the
  candidate.
- **Rebase/removal:** one hunk at the end of `HandleAhoiShortcutCommand`
  after `0058`/`0085`; the integration regenerates the `after` anchor of
  `browser_view.cc` and adds this patch to its list.

## `0150-ahoi-window-always-on-top-and-merge.patch`

- **Owner:** Desktop (Z5 "Fenster und macOS", issue #81, 13 November 2026).
- **Change:** two command ids, `IDC_AHOI_WINDOW_ALWAYS_ON_TOP` (40381) and
  `IDC_AHOI_MERGE_ALL_WINDOWS` (40382), in `chrome_command_ids.h`.
  `BrowserCommandController` enables both for normal windows only and runs
  `ahoi::window_level::ToggleAlwaysOnTop()` and
  `ahoi::window_commands::MergeAllWindows()`; `BuildWindowMenu` adds the two
  Window menu items (not for PWAs, ⌃⌘A for "Immer im Vordergrund";
  Chromium's macOS key table, checked before the menu, binds ⌃⌘P to
  `IDC_CREATE_NEW_TAB_GROUP`); `chrome_action_id.h` maps both ids to
  `kActionAhoiWindowAlwaysOnTop` and `kActionAhoiMergeAllWindows`, and
  `BrowserActions` adds their action items, because M157 resolves browser
  commands through `CommandActionUpdater`: an id without an action is
  unsupported there, so the menu item stayed disabled;
  `BrowserNativeWidgetMac::ValidateUserInterfaceItem` shows the toggle state
  and greys out the merge item while no other window of the Profile could
  move in. `chrome/browser/BUILD.gn` adds the `window_commands` and
  `window_level` overlay targets.
- **Safety:** merging uses Chromium's own tab move between windows of one
  Profile; incognito and separate-Profile Workspaces stay untouched. The
  "Im Vordergrund" badge takes no clicks.
- **Tests:** `ahoi_navigation_surface_state_unittests` (`WindowLevelTest.*`,
  `WindowLevelBadgeTextTest.*`, `WindowMergePlanTest.*`); E2E at the candidate.
- **Rebase/removal:** additive hunks; drop with
  `overlay/chromium/src/ahoi/browser/ui/shell/window_{level,commands,menu_mac}*`
  and `window_merge_plan*`.

## `0151-ahoi-dock-menu-workspaces.patch`

- **Owner:** Desktop (Z5, issue #81, 13 November 2026).
- **Change:** `applicationDockMenu:` in `app_controller_mac.mm` asks
  `ahoi::workspace_window::AddWorkspaceItemsToDockMenu()` for a "Workspaces"
  section in switcher order; an item opens its Workspace in a window without
  hiding any other window. `chrome/browser/BUILD.gn` adds the
  `//ahoi/browser/ui/shell:app_window` dependency of `core` on the Mac.
- **Safety:** no new permission or profile path; the Dock lists main
  Workspaces only while the main Profile is loaded.
- **Tests:** E2E at the candidate (Dock menu).
- **Rebase/removal:** one include and one hunk in `applicationDockMenu:`;
  drop with `overlay/chromium/src/ahoi/browser/ui/shell/dock_menu_mac.*` and
  `workspace_window.*`.

## `0152-ahoi-last-window-keeps-tabs.patch`

- **Owner:** Desktop (Z5 row R27, issue #81, 13 November 2026).
- **Change:** `app_controller_mac.mm` installs
  `ahoi::last_window::InstallReopenTracking()` at launch, which remembers the
  `TabRestoreService` entry of the last closing window of a Profile: its
  WINDOW entry, or the TAB entry with the window's id when its last tab
  closed it (⌘W).
  The Dock icon (`applicationShouldHandleReopen:`) and `IDC_NEW_WINDOW`
  without a window call `CreateBrowserOrRestoreLastWindow()`, which restores
  exactly that entry by id once, and otherwise opens a plain window. ⌘T
  without a window keeps opening a plain one.
- **Safety:** only the window's own entry, only once and only while no window
  of the Profile opened since; an entry removed meanwhile (history cleared)
  leaves the plain new window. A cold start keeps the startup policy (#68).
- **Tests:** `ahoi_navigation_surface_state_unittests`
  (`LastWindowReopenTest.*`); E2E at the candidate.
- **Rebase/removal:** stacks on `0151` in `app_controller_mac.mm`; drop with
  `overlay/chromium/src/ahoi/browser/ui/shell/last_window_reopen*`.

## `0171-ahoi-browser-hook-install.patch`

- **Owner:** Desktop (F3/P9, issue #70, 16 November 2026).
- **Change:** the `ChromeContentBrowserClient` constructor calls
  `ahoi::hooks::InstallBrowserHooks()`, `//chrome/browser:core` depends on
  `//ahoi/browser/hooks:browser_install`, and `chrome/browser/DEPS` allows
  `+ahoi/browser/hooks` for every directory below it. The constructor runs in
  the browser process before any browser window, menu or extension UI, and in
  every test that creates the client, so the hooks of `0014` and `0097` see
  their overlay implementation wherever the direct calls did.
- **Why after `0152`:** it only adds lines next to existing Ahoi lines
  in three files, so no other patch has to carry its context.
- **Rebase/removal:** low; one include, one call, one dependency and one
  include rule. Remove together with the last hook in
  `ahoi/browser/hooks/ahoi_hooks.h`.

## `0200-ahoi-open-link-in-workspace.patch`

- **Owner:** Desktop (ADR 0015 F2, issue #67, 16 November 2026).
- **Change:** the link context menu (`render_view_context_menu.cc`) adds the
  submenu "Link in anderem Workspace öffnen" after Link-Peek. Its model and
  commands belong to `ahoi::navigation::OpenLinkInWorkspaceMenu`
  (`overlay/chromium/src/ahoi/browser/navigation/open_link_in_workspace_menu.*`),
  which `render_view_context_menu.h` owns as one member; Chromium only adds
  the submenu and enables it (`kOpenLinkInWorkspaceSubmenuCommandId`, a range
  52600–52698 that `chrome_command_ids.h` does not use). Choosing a Workspace
  opens the link in a Quick Window of its Profile, titled
  "Ahoi Quick Window · <Workspace> · Profil <Name>" for a separated one.
- **Safety:** offered only where "Open link in new tab" is; never for an
  off-the-record page, never the page's own Workspace and never a Workspace
  with its own website sessions (a Quick Window carries only its Profile's
  shared session). Opening the menu reads prefs only.
- **Tests:** `ahoi_navigation_unittests` (`OpenLinkInWorkspaceTest.*`); E2E
  at the candidate.
- **Seam:** a direct include, not an `ahoi_hooks.h` pointer: Chromium's menu
  owns the overlay menu model as a member (like the Link-Peek seam in the
  same file), which a function-pointer hook cannot express without a
  factory. The upstream lines stay limited to one include, one member, the
  submenu entry and its enable check.
- **Rebase/removal:** stacks on `0059`, `0077` and `0102` in
  `render_view_context_menu.cc` and on `0004`/`0059` in its `BUILD.gn`; drop
  with `overlay/chromium/src/ahoi/browser/navigation/open_link_in_workspace*`.

## `0230-ahoi-sidebar-trailing-edge.patch`

- **Owner:** Desktop, window/tab package (issue #59 criterion 2, 16 November
  2026; concept `docs/design/2026-11-12-seitenleiste-rechts-und-hover-karte.md`).
- **Change:** the Ahoi sidebar can sit at the window's trailing edge.
  `VerticalTabStripRegionView` gains `SetAhoiSidebarOnTrailingEdge()` and
  `IsAhoiSidebarOnTrailingEdge()` (only true with the Ahoi tree mounted). With
  it, the tabbed layout places the region at the trailing edge, reserves the
  docked viewport there, swaps the content card's sidebar gutter and the
  navigation surface's sidebar-side inset, rounds the trailing window corners
  of the docked background, clips Chromium's side panel against a docked
  trailing sidebar instead of the leading edge, and lets the floating card
  and its shadow travel out over the trailing edge. The region mirrors the floating margins, puts
  the resize grip on its leading side and reads grip travel inverted, so
  keyboard arrows follow the pointer and the accessible increment still
  widens. `BrowserView` reads the position at construction, observes it
  through `registrar_` and places the edge-reveal hot zone at the sidebar's
  edge. The preference (`ahoi.appearance.sidebar_position`) and its reading
  stay in the overlay (`IsBrowserSidebarOnTrailingEdge()`,
  `ObserveBrowserSidebarPosition()` in `ahoi/browser/ui/sidebar`), so no
  upstream BUILD or DEPS file changes.
- **Safety:** stock vertical tabs and the default (left) position take the
  unchanged code path; the window controls keep their leading exclusion, so
  the navigation surface starts beside them when the sidebar is on the right.
- **Tests:** `ahoi_floating_browser_view_browsertests`
  (`AhoiSidebarTrailingEdgeBrowserTest.*`); E2E at the candidate (E2E-59-K2).
- **Rebase/removal:** stacks on `0001k`, `0005`, `0020`, `0023`, `0031`,
  `0044`, `0047`, `0048`, `0116` (layout), `0001k`–`0048` (region) and the
  `browser_view.*` stack; generated against the composed M157 bytes recorded
  in `config/patch-upstream-anchors.json`. Removing it requires removing
  the overlay menu item `kToggleSidebarPosition` too, which would otherwise
  store a position nothing reads.

## `0261-ahoi-shortcut-catalog-before-hidden-mac-keys.patch`

- **Owner:** Desktop (issue #100, 17 November 2026).
- **Why a new patch instead of a change to `0058`:** `0058` moved every Ahoi
  shortcut into the rebindable catalog and registers it with the views focus
  manager, which is correct and stays untouched. The defect sits one layer
  earlier, in Chromium's macOS key dispatch:
  `-[ChromeCommandDispatcherDelegate prePerformKeyEquivalent:window:]` runs a
  shortcut from `GetShortcutsNotPresentInMainMenu()` (for example ⌥⌘←/→ →
  `IDC_SELECT_PREVIOUS_TAB`/`IDC_SELECT_NEXT_TAB`) directly, before any
  normal-priority views accelerator. The catalog's default "Previous/Next
  Workspace" binding therefore never reached `BrowserView`. Moving the main
  menu's key equivalents (`0085`) cannot help, because these keys have no
  menu item.
- **Change:** before running such a hidden shortcut, the dispatcher asks
  `ahoi::hooks::IsAhoiShortcutKey()` (`ahoi_hooks.h`, installed by
  `browser_hooks_install.cc`) whether the window's Profile binds the key to a
  rebindable catalog command. If so, the views focus manager gets the key at
  normal priority, where `BrowserView::AcceleratorPressed()` resolves the
  catalog first. A command that does not apply leaves the key to Chromium's
  command as before. Main-menu keys and keys the catalog does not bind keep
  the upstream path; while the shortcut editor records a key, the hook
  answers false. `chrome/browser/ui/cocoa/BUILD.gn` adds the
  `//ahoi/browser/hooks` dependency (base only, no cycle); the include rule
  comes from `0171`.
- **Tests:** E2E at the candidate (⌥⌘→/⌥⌘← switch the Workspace of the
  focused window); the catalog lookup is covered by `ahoi_navigation_unittests`
  (`KeyboardShortcutsTest.*`).
- **Rebase/removal:** low; one method, one guarded early return, two includes
  and one dependency in files no other patch touches. Remove together with
  `IsAhoiShortcutKey` in `ahoi_hooks.h`.

## `0262-ahoi-infobar-below-revealed-toolbar.patch`

- **Owner:** Desktop (issue #103, 17 November 2026).
- **Why a new patch:** it stacks on `0116`'s Ahoi infobar position in the
  same function; `0116` stays unchanged.
- **Change:** in immersive fullscreen the navigation surface lives in the
  overlay widget. With the pointer at the top edge AppKit stacks that widget
  below the menu bar and the titlebar row. Chromium's
  `GetExtraInfobarOffset()` counts the menu bar (only an autohiding one) and,
  with the toolbar hidden, the overlay height, but not the titlebar row, which
  with vertical tabs holds no tab strip. With the toolbar hidden the infobar
  therefore started about 31 pt too high. With "Always Show Toolbar" (the
  default) on a screen whose menu bar does not count as autohiding the offset
  is zero, although the toolbar still moves down about 62 pt over the page,
  so the infobar did not move at all. While the Ahoi shell's top container
  lives in the visible overlay widget, the immersive controller reports it
  revealed and its screen bounds reach into the browser view, the infobar now
  starts no higher than that container's bottom edge, converted from screen
  into browser-view coordinates. The first
  version required a non-zero reveal offset instead and so missed the
  always-show case (#103 follow-up, 18 November 2026). The content below
  keeps its position, as upstream does (crbug.com/40278831).
- **Safety:** stock Chromium layouts, windowed mode and a hidden toolbar that
  is not revealed take the unchanged path. An overlay that does not reach
  into the browser view (parked off screen, as in content fullscreen, or left
  on another display) changes nothing. The infobar can only move down, never
  above upstream's position.
- **Tests:** `ahoi_floating_browser_view_browsertests`
  `InfobarFullscreenRevealTest.*` (always-show toolbar pushed down and back,
  hidden toolbar leaves the infobar at the top, also with the overlay at a
  stale position over the page); E2E at the candidate with
  the pointer at the top edge, light and dark.
- **Rebase/removal:** low; one include and one guarded adjustment after
  `0116`'s `infobar_top`. Regenerate the `after` anchor of the layout file.

## `0263-ahoi-occlusion-other-app-cover.patch`

- **Owner:** Desktop (issue #102, #64 K4b, 17 November 2026).
- **Why a new patch:** Chromium's macOS occlusion checker
  (`content/app_shim_remote_cocoa/web_contents_occlusion_checker_mac.mm`) is
  touched by no other patch; `0160` (automatic picture-in-picture) stays
  unchanged. The `content/browser/BUILD.gn` hunk stacks on `0093`.
- **Cause:** automatic picture-in-picture on an app switch depends on the
  tab's WebContents turning OCCLUDED. The checker marks a window occluded when
  AppKit reports it not visible, or when one of the browser's *own* windows
  contains its frame. AppKit keeps a browser window visible while a sliver of
  it shows, measured on macOS 27: a maximised TextEdit window over a browser
  window with 22 pt margin on both edges of a corner leaves it visible, with
  40 pt or more, or 22 pt on one edge only, it turns hidden. Other apps'
  windows never reached the manual check, so the page stayed visible and no
  floating window opened.
- **Change:** after the existing manual check, a window also counts as
  occluded when one normal (layer 0), fully opaque window of the frontmost
  app, which is not the browser, contains its whole Quartz frame
  (`CGWindowListCopyWindowInfo`, windows above it only). The rule lives in
  `ahoi/browser/media/auto_pip_window_cover.h`. The checker now also
  re-checks on `NSWorkspaceDidActivateApplicationNotification` (once at
  once and once 0.5 s later, since the activated app may order its windows
  in front only after the notification) and, while such a cover holds, once
  per second, because AppKit sends nothing when the other app's window moves
  away. The polling ends as soon as no cover holds, for example when the
  browser is frontmost again.
- **Safety:** only with Chromium's manual occlusion detection enabled (so its
  emergency shutoff still applies); background apps, overlays, panels,
  faded windows (window alpha below 1) and two windows that only together
  span the browser window never count; as soon as the browser is frontmost
  the upstream result applies unchanged. Window titles are not read, so no
  screen-recording permission is involved. Own emergency switch:
  `--disable-features=AhoiOtherAppCoverOcclusion`.
- **Known limit:** Quartz reports a window's alpha, not whether its content
  is see-through. A maximised terminal or Electron window with a transparent
  background (window alpha 1) in front of the browser counts as a cover, so
  the page behind it stops rendering and automatic picture-in-picture opens
  until the user returns.
- **Tests:** `ahoi_media_unittests` (`AutoPipWindowCoverTest.*`); E2E at the
  candidate (E2E-64-K4b: app switch to a window over the whole browser window
  opens the floating window, the return closes it without a pause; partial
  cover opens nothing; light and dark).
- **Rebase/removal:** low; one helper method, two notification hooks and one
  dependency. Remove with `auto_pip_window_cover.*`. Regenerate the `after`
  anchors of the three touched files.

## `0270-ahoi-sidebar-clears-window-controls.patch`

- **Owner:** Desktop (issue #106 K2, 19 November 2026).
- **Why a new patch:** it stacks on `0048` (fullscreen toolbar height) and
  `0230` (margins with the trailing edge) in two functions those patches
  already shape; both stay unchanged. It reuses the revealed-surface test of
  `0262` without touching the infobar.
- **Cause:** a hidden sidebar revealed at the window edge is a floating card.
  `GetAhoiSidebarMargins()` gave every floating card the fixed outer inset
  (14 pt) at the top and ignored the titlebar band (`toolbar_height`, 40 pt in
  a window) that the docked sidebar reserves for the macOS window controls, so
  the controls sat on the card's header. In immersive fullscreen the layout
  passes no band at all (`0048`), while the pointer at the top edge makes
  AppKit show the menu bar, the titlebar row with the window controls and the
  overlay widget's toolbar over the browser view, and so over the sidebar's
  top (the same reveal as #103).
- **Change:** a floating card at the leading edge starts no higher than the
  titlebar band (`GetAhoiFloatingSidebarTop()`); its caption area ends at that
  top edge, so the band above it still drags the window. In fullscreen, while
  the immersive controller reports the surface revealed and the overlay's top
  container reaches into the sidebar region, the layout passes the distance
  from the region's top to that container's bottom as the band, so a revealed
  card starts below the window controls and the toolbar and returns when the
  surface leaves. The surface's real screen
  position counts, so each display's menu bar height is included.
- **Safety:** stock layouts, a docked sidebar in a window and a floating card
  at the trailing edge keep their geometry. An overlay that does not reach
  into the sidebar region (at rest below the menu bar with "Always Show
  Toolbar", parked off screen, or on another display) changes nothing.
- **Known limit:** a floating card at the trailing edge is not moved below a
  revealed fullscreen toolbar; no window control is near it. A docked sidebar
  in fullscreen moves only if the revealed top container reaches into its
  region; that case is not part of #106 K2 and is not covered by a test.
- **Tests:** `ahoi_floating_browser_view_browsertests`
  (`AhoiSidebarWindowControlsBrowserTest.*`, and the card top and caption
  expectations of `AhoiSidebarLayoutInvalidationBrowserTest.
  SameHeightRetainsPresentationSpecificMargins`,
  `VerticalTabStripRegionViewTest.AhoiKeepsStableWindowDragBand` and
  `AhoiSidebarHideAndRevealUseCompositorMotion` updated to the titlebar band);
  E2E at the candidate: hide the
  sidebar, reveal it at the left edge in a window and in fullscreen with the
  pointer at the top edge, on both displays, light and dark.
- **Rebase/removal:** low; one helper, one margin and one caption expression
  in the region view, one guarded block in the layout after `0048`.
  Regenerate the `after` anchors of both files.

## `0271-ahoi-edge-hint-and-domain-pill.patch`

- **Owner:** Desktop (issue #106 phase 2, 19 November 2026).
- **Why a new patch:** it adds three calls to `BrowserView` code that `0001k`
  (edge reveal view, navigation surface controller) and `0031` (controller
  construction) introduced, plus one hook each in the stock
  `UpdateToolbar()` and `UpdateToolbarSecurityState()`. Those patches stay
  unchanged; the product views live in the overlay
  (`ahoi/browser/ui/sidebar/sidebar_edge_reveal_view.*`,
  `sidebar_edge_hint_style.*`, `ahoi/browser/ui/shell/navigation_domain_pill_view.*`,
  `navigation_page_identity.*`).
- **Change:** while the hidden sidebar's card is revealed,
  `UpdateAhoiSidebarEdgeRevealView()` keeps the edge view drawn but without
  pointer events and tells the edge hint ("Lichtkante") that the card covers
  it, so the line fades out instead of vanishing and returns with the card's
  retreat. After the navigation surface controller is built,
  `BrowserView` gives it the address-field focus action
  (`HandleAhoiShortcutCommand(kFocusAddressBar)`, the same path as the
  shortcut), which a click on the domain pill runs. A separate copy button
  for HTTP(S) pages uses the sidebar's active-page link action, including
  clean links and private clipboard handling. Whenever the toolbar or its
  security state updates, the controller receives the page identity from the
  window's `LocationBarModel` (URL only where the omnibox displays one, and its
  security level), so the pill never disagrees with the address field.
- **Safety:** no stock behavior changes; without an Ahoi surface the
  controller and edge view are absent and every call is skipped. The edge hint
  stays inside the existing 5 pt hot zone and watches the pointer through a
  window event monitor that never consumes events.
- **Known limit:** the pill shows the identity of the active pane only; in a
  split view it follows the focused pane as the address field does.
- **Tests:** `ahoi_floating_browser_view_browsertests`
  (`AhoiSidebarEdgeHintBrowserTest.*`,
  `AhoiNavigationDomainPillBrowserTest.*`), unit tests
  `SidebarEdgeHintStyleTest.*` (`ahoi_sidebar_tree_unittests`),
  `NavigationPageIdentityTest.*` and the domain pill cases of
  `OmniboxNavigationSurfaceControllerTest`
  (`ahoi_navigation_surface_state_unittests`). E2E at the candidate: hidden
  sidebar edge on white and black pages on both displays, approach and
  reveal, reduced motion; hidden navigation with pill on HTTPS and HTTP pages,
  4 s dimming, hover and top-edge reveal, click into the address field.
- **Rebase/removal:** low; one helper, the edge view's visibility rule and
  four guarded call sites in `browser_view.cc`. Regenerate its `after` anchor.

## `0272-ahoi-navigation-shadow-room.patch`

- **Owner:** Desktop (issue #107, 22 November 2026).
- **Why a new patch:** it changes the two Ahoi branches of the top container
  placement that `0001k` and `0116` introduced in
  `BrowserViewTabbedLayoutImpl::CalculateProposedLayout()`; those patches stay
  unchanged.
- **Cause:** the navigation row's shadow (`views::ViewDecoration`, elevation
  `kNavigationSurfaceShadowElevation`) is a layer beneath the toolbar inside
  the top container, and the compositor ends it at the container's bounds.
  The container stopped at the row's bottom edge, so the shadow ended there
  in a hard line, while it faded out at the sides where the container was
  wider than the row.
- **Change:** outside fullscreen, with a visible toolbar, the top container
  is `kNavigationSurfaceShadowBottomExtent` taller than its rows: one pixel
  for the fine edge since the row's shadow is gone (`0273`, 23 November). `ahoi_navigation_bottom`, which bounds the
  infobar, is still taken from the row itself.
- **Safety:** the top container uses `OverlayViewTargeterDelegate`, which hits
  only its children, so the extra room takes no pointer events; it paints no
  background in the Ahoi shell. Immersive fullscreen keeps Chromium's square,
  full-width toolbar in its overlay widget and is unchanged.
- **Tests:** E2E at the candidate (`artifacts/e2e/sammel-20261121`, j107):
  the shadow profile below the row on a striped page, light and dark, window,
  hidden sidebar, private window and fullscreen, before and after.
- **Rebase/removal:** low; one constant and two guarded lines. Regenerate its
  `after` anchor.

## `0273-ahoi-surface-edge.patch`

- **Owner:** Desktop (issue #112, 22 November 2026; replaces the #107
  criterion "the shadow fades out softly"; user decision 22 November: the
  shadows of sidebar and floating row go entirely, 23 November correction).
- **Why a new patch:** it attaches the overlay's fine edge where `0001k`
  creates the content card's and the navigation row's `views::ViewDecoration`
  in `BrowserView`, drops the row's shadow there, and replaces the floating
  sidebar's shadow that `0023` turns on in
  `BrowserViewTabbedLayoutImpl::DoPostLayoutVisualAdjustments()`; those
  patches stay unchanged.
- **Change:** `ahoi::appearance::AttachSurfaceEdge()` frames the content card
  (rounded top corners) and the navigation row with a one-ring
  `ui::Decoration` highlight border below their layers (black 10 % on light,
  white 14 % on dark surfaces). The row no longer gets a `ViewDecoration`
  (`ahoi_toolbar_shadow_` stays empty); the content card keeps elevation 1.
  The Ahoi sidebar's `ShadowFrameView` stays off; instead
  `ahoi::appearance::SetSurfaceEdgeOpacity()` gives the floating card (the
  sidebar tree view's rounded layer) the same fine edge at its visibility
  fraction, and the docked sidebar none.
- **Safety:** the edge is a decoration layer below the view's own layer, as
  `ViewDecoration` is; it takes no events and never covers page or controls. The
  view owns it through a class property, so `browser_view.h` is unchanged.
  `0272` keeps one pixel of room below the row for the edge.
- **Tests:** `GlassMaterialTest.SurfaceEdgeIsFineAndFollowsTheSurface`; E2E
  at the candidate (`artifacts/e2e/korrektur-20261123`), light and dark,
  window, hidden sidebar, private window and fullscreen.
- **Rebase/removal:** low; one include per file, two calls in `BrowserView`
  and one block in the layout. Regenerate its `after` anchors.

## `0274-ahoi-empty-window-without-domain-badge.patch`

- **Owner:** Desktop (issue #126, 23 November 2026; empty workspace page
  identity, 18 December 2026).
- **Why a new patch:** it changes the `BrowserView` code that `0001k`
  (`SetAhoiEmptyStateVisible()`) and `0271` (the page identity hooks in
  `UpdateToolbar()` and `UpdateToolbarSecurityState()`) introduced, and the
  page seams of `ToolbarView`, `LocationBarView`, `BrowserCommandController`
  and the macOS `HandoffObserver`; those patches stay unchanged and no earlier
  patch touches `handoff_observer.{h,mm}`.
- **Cause:** an empty workspace keeps the shared `TabStripModel`'s active tab,
  which belongs to another workspace. `MultiContentsView` only detached its
  WebContents, so the domain badge, the pinned omnibox with its copy and star
  buttons, the window title, the page commands, the pinned print, translate
  and send-tab buttons, the reload/stop mode and the Handoff activity still
  named or acted on that hidden page (#126 for the badge; Build 19 and the
  review of `0621212d5` for the rest).
- **Change:** `BrowserView::IsAhoiEmptyStateVisible()` is the one predicate.
  While it holds, `ToolbarView::GetWebContents()` returns null and
  `GetLocationBarModel()` a model that names no page; `LocationBarView` binds
  no page actions and disables its copy button; `GetWindowTitle()` and the
  accessible title take the no-page path and the accessible URL is cleared;
  `BrowserCommandController::IsCommandEnabled()` refuses page commands (copy
  URL, bookmark, close tab, reload, print, find, zoom …) and disables
  back/forward/reload, print, translate, send tab and the copy-link action
  item. The controller's `CommandActionUpdater` writes these action items, so
  a pinned toolbar button shows them disabled and `ActionItem::InvokeAction()`
  refuses a direct invocation; `UpdatePrintingState()` keeps print disabled
  when the hidden tab's printing state changes. `UpdateReloadStopState()`
  keeps the reload mode while the hidden tab loads, and
  `BrowserView::UpdateReloadStopState()` keeps the reload button disabled
  (`ReloadButton::ChangeMode()` enables it). `HandoffObserver` offers
  no page while the active browser shows the empty state and follows
  `BrowserView::RegisterAhoiEmptyStateChanged()`; it still observes the hidden
  tab so its page reaches Handoff on return. The developer site data and
  cache actions refuse. Leaving the empty state refreshes toolbar, title,
  commands, reload/stop mode and Handoff at once, also when the active tab did
  not change.
- **Safety:** the tab model, the empty state itself and every surface outside
  the empty state are unchanged; the refresh waits for the widget, because the
  constructor sets the initial state before it exists. Leaving the empty state
  recomputes every disabled command from the shown page.
- **Tests:** `AhoiNavigationDomainPillBrowserTest.EmptyWindowShowsNoDomainOfAClosedPage`;
  `BrowserSidebarHostPageActionsTest.*` (sidebar and command bar page
  commands); `EmptyWorkspaceActionItemsTest.DisabledCommandDisablesItsPinnedItem`
  (the mechanism: a disabled print, translate or send-tab command disables
  its pinned item, which refuses a direct invocation); ACP journey on a throwaway profile
  (omnibox, title, copy button; AX state of the pinned print, translate and
  send-tab buttons and of reload in an empty workspace).
- **Rebase/removal:** medium; guarded calls in seven files. Regenerate the
  `after` anchors of all seven (the two `handoff_observer` files are new
  inputs).

## `0275-ahoi-fullscreen-as-window.patch`

- **Owner:** Desktop (issue #113, user 22 November 2026: in full screen the
  address bar floats as in the window and hides with the seam; also the
  full-screen gaps of #107, #108 and #124).
- **Why a new patch:** it changes Chromium's macOS full-screen mode choice
  (`WindowFeatureController`), the frame's top-UI style
  (`BrowserFrameViewMac`), `BrowserView::IsToolbarVisible()` and the layout
  delegate's window state; no earlier patch owns these lines.
- **Change:** normal windows no longer use immersive full screen (web apps
  still do), so the top container stays in the browser window instead of
  the overlay widget. For an Ahoi window in browser full screen the frame
  keeps the top UI (`TOOLBAR_PRESENT`), the toolbar stays available and the
  layout delegate reports `kMaximized`: sidebar, content card, floating row,
  seam and badge lay out as in the window, and the row hides by Ahoi's own
  auto-hide setting. Content full screen (video, `requestFullscreen`) still
  gives the page the whole screen. Chromium's "Always Show Toolbar in Full
  Screen" no longer affects Ahoi windows.
- **Safety:** no new widget, no profile or permission change; the immersive
  code paths of `0116`, `0262` and `0270` stay for web apps. The overlay
  widget is not created for normal windows.
- **Tests:** `AhoiCommandTapBrowserTest.CommandTapShowsAndHidesTheBarInFullscreen`,
  `InfobarFullscreenRevealTest.InfobarStaysBelowTheShownRowInFullscreen`,
  `AhoiSidebarWindowControlsBrowserTest.RevealedCardKeepsTheWindowLayoutInFullscreen`,
  the full-screen steps of the floating browser view tests; E2E at the
  candidate (`artifacts/e2e/korrektur-20261123`).
- **Known risk:** without immersive mode, macOS lays the menu bar and the
  title row over the window's top edge when the pointer reaches it; that is
  where the row and the seam sit. The layout does not move for it; the E2E
  pictures at the candidate show the resting state, the pointer case is a
  user check. The "Always Show Toolbar" menu item still toggles its pref.
- **Rebase/removal:** medium; four small hunks in Chromium's macOS
  full-screen code. Regenerate its `after` anchors.

## `0276-ahoi-red-destructive-menu-labels.patch`

- **Owner:** Desktop (issue #110, board decision 20 November 2026:
  destructive entries red and at the bottom; review 23 November: "Rot nur am
  Icon").
- **Why a new patch:** the Cocoa menu controller ignores
  `ui::MenuModel::GetForegroundColorId()`, which the Views menus already
  honour; Ahoi's sidebar menus run as native Cocoa menus.
- **Change:** `MenuControllerCocoa` gives an enabled row whose foreground
  colour id is `ui::kColorSysError` an attributed title in
  `NSColor.systemRedColor` (a disabled one keeps AppKit's grey)
  (combined with an existing label font). `ahoi::menus::ActionMenuModel`
  marks the destructive rows (trash, delete Workspace).
- **Safety:** only rows that ask for `kColorSysError` change; Chromium's own
  menus return no foreground colour and stay as they are.
- **Tests:** `SidebarMenuBuildersTest.OpenAndSavedTabsShareOneMenu`
  (foreground colour of the trash row); E2E screenshots of the tab, folder
  and Workspace menus at the candidate.
- **Rebase/removal:** low; one block in `validateUserInterfaceItem:`.
  Regenerate its `after` anchor.

## `0280-ahoi-back-to-opener-and-last-used-tab.patch`

- **Owner:** Desktop (issue #117 R3 „Tab-Alltag 2“, 23 November 2026).
- **Why a new patch:** Chromium already carries both behaviours behind seams
  Ahoi only has to steer: `back_to_opener::BackToOpenerController` (behind
  `tabs::kBackToOpener`) closes a link-opened tab on Back, and
  `TabStripModel::DetermineNewSelectedIndex()` ranks the successor of a
  closing tab. Neither is touched by another patch.
- **Change:**
  - `kBackToOpener` is enabled by default. The relationship stays while the
    opener is open, also after the opener navigated on (Chromium drops it on
    the opener's first navigation); the menu entry and the new Back tooltip
    name the opener's current title through `ahoi::hooks::BackToOpenerLabel`
    (German or English, Chromium's string has no German translation yet).
  - `ahoi::hooks::AllowsBackToOpener` limits it to temporary tabs: a saved
    page or favorite keeps its history (#117 K3).
  - `BackToOpenerController::GetOpenerOfBackClose` names the opener a pending
    Back close returns to (from `TabCloseObserver`, null once cancelled), so
    the successor hook activates that opener directly instead of the last
    used tab.
  - `BackForwardButton::OnMouseEntered` sets the tooltip „Schließen und
    zurück zu „Titel““ while Back would close the tab (K2).
  - `find_candidate` asks `ahoi::hooks::TabToActivateAfterClosing` first: the
    tab used before the closing one in its Workspace, an awake one before a
    sleeping one (also an awake tab that was never active, nearest first),
    behind the setting
    `ahoi.navigation.close_activates_last_used_tab` (K4). The candidate still
    has to pass Chromium's own eligibility (focus group, collapsed groups);
    the split-pane rule after it is unchanged.
  - `BuildViewMenu` adds „Alle Ordner einklappen“ after the vertical-tabs
    toggles through `ahoi::shortcuts::InitializeViewMenu` (K5).
- **Safety:** unset hooks return Chromium's behaviour. The successor hook only
  answers for the active tab of a tracked normal window and only names a tab
  of the same TabStripModel and Workspace.
- **Tests:** `SessionBridgeTest.ClosingActivatesTheLastUsedTabOfItsWorkspace`,
  `SessionBridgeTest.OnlyTemporaryTabsGoBackToTheirOpener`,
  `TabMruTest.SuccessorOnClosePrefersTheLastUsedAwakeTab`,
  `KeyboardShortcutPlatformMacTest.ViewMenuCarriesCollapseAllFolders`; E2E
  under `artifacts/e2e/r3-117`.
- **Rebase/removal:** low; each change is a hook call or one menu call next to
  an upstream anchor. On a roll check that `kBackToOpener` and
  `OpenerWebContentsObserver::DidFinishNavigation` still exist and regenerate
  the anchors. Written on 157 and rebased onto 159.0.8154.13: the include
  block, the `kBackToOpener` definition and `OnMouseEntered` moved there.

## `0287-ahoi-auto-pip-respects-controlslist.patch`

Blink recognizes `nopictureinpicture` in the media controls list and checks it
before automatic entry. Explicit script requests and user commands retain
their upstream behavior (#143). This desktop change has no iOS Blink target.
The token uses `base::NoDestructor<AtomicString>`: 160 removed
`DEFINE_STATIC_LOCAL` and uses that form throughout Blink itself.

## `0290-ahoi-ubo-bundled-preinstall.patch`

- **Owner:** Desktop (issue #10 V2 „uBlock Origin fest integriert“,
  ADR 0013, 6 December 2026).
- **Why a new patch:** the bundled preinstall lives in the overlay
  (`ahoi/browser/extensions/ubo_service_bundled.cc`,
  `ubo_bundled_navigation_throttle.cc`, `ui/extensions/ubo_bundled_notice.cc`,
  `ui/settings/ahoi_settings_ubo.cc`, `ahoi_page/ahoi_ubo.ts`); Chromium only
  needs three registrations no other patch owns.
- **Change:**
  - `CreateAndAddChromeThrottlesForNavigation` adds
    `ahoi::extensions::UboBundledNavigationThrottle` right after
    `MetricsNavigationThrottle` (it may defer, so it must come after it, as
    Chromium's comment there requires): while a profile's bundled uBO copy is
    still being verified and installed, its primary main-frame HTTP(S)
    navigations wait (at most 10 s) until uBO is installed and authorized.
    `chrome/browser:core` depends on
    `//ahoi/browser/extensions:bundled_navigation`.
  - `BrowserCommandController`'s constructor calls the idempotent
    `ahoi::extensions::InstallUboBundledNoticeTracking()`, which shows the
    one-time notice „Behalten / Entfernen“ in an existing profile's window.
    `browser_command_controller.cc` already includes the uBO dialog
    (patch 0001j), so no new GN edge is needed.
  - `chrome/browser/resources/settings/BUILD.gn` lists
    `ahoi_page/ahoi_ubo.ts` and `ahoi_page/ahoi_ubo.html.ts`.
- **Safety:** the throttle is added only while
  `UboService::IsBundledInstallPending()`; a failed, rejected or slow install
  resumes the navigation. The verifier, the pinned identity and the MV2
  allowance are unchanged; no second identity is installed.
- **Tests:** `UboBundledStateTest.*`, `UboBundledPrefsTest.*`,
  `UboServiceBundledTest.TamperedBundledPackageIsRejected`,
  `UboServiceBundledTest.MissingBundledPackageDownloadsNothing`,
  `UboServiceBundledTest.UserRemovalIsRememberedRollbackIsNot`
  (`ahoi_extension_policy_unittests`); the throttle, the notice and the real
  verifier against tampered bundle bytes need the installed-app E2E. On a roll
  check the anchors of the `MetricsNavigationThrottle` line, the
  `BrowserCommandController` constructor and the `ahoi_page/` list in the
  settings `BUILD.gn`.

## `0281-ahoi-handoff-from-mobile.patch`

- **Owner:** Desktop (issue #69 K5, 6 December 2026; contract version 1 in the
  issue comment of 18 November 2026).
- **Why a new patch:** Chromium's `AppController` continues only
  `NSUserActivityTypeBrowsingWeb`, and `app-Info.plist` declares only that
  type, so macOS would open Ahoi Mobile's tab in the default browser.
- **Change:** `app-Info.plist` also declares `app.ahoibrowser.handoff.tab`;
  `-application:willContinueUserActivityWithType:` accepts it and
  `-application:continueUserActivity:restorationHandler:` hands it to
  `ahoi::handoff::ContinueTabActivity()` (`overlay/.../ui/shell/
  handoff_activity_mac.mm`). The rules (`handoff_activity.h`) take version 1's
  `url`, which must match `webpageURL`, with the external-link check plus no
  user name or password; an unknown version uses `webpageURL` alone.
  `ahoi::navigation::OpenHandoffUrl()` opens it as a normal foreground tab of
  the main Profile, in the hinted Workspace only when that is a main Workspace
  sharing the Profile's website session (with website sessions on: an existing
  default binding) and only when it can be activated, otherwise in the active
  one; the link-routing target chooser never appears.
  `OpenAhoiRoutingFallback` (`0057`) takes the URL when no Ahoi window can.
- **Safety:** never routing rules, Quick Windows, separated Profiles or
  incognito; a hint never creates a website-session binding. Chromium's own
  `NSUserActivityTypeBrowsingWeb` path is unchanged.
- **Tests:** `HandoffActivityTest.*` in
  `ahoi_navigation_surface_state_unittests`; real devices for the E2E (Handoff
  needs an iPhone and a Mac on the same Apple ID).
- **Rebase/removal:** low; one plist string, one include, two branches and one
  GN dependency. Regenerate its `after` anchors.

## `0291-ahoi-media-handoff-infobar-allowlist.patch`

- **Owner:** Desktop (Chromium 160 roll, issue #111, 14 December 2026).
- **Why a new patch:** 160 gates `CreateConfirmInfoBar()` behind
  `ConfirmInfoBarCreationAllowlist`, whose pass-key only named friends can
  obtain. The Safari and Apple checkout notices in
  `ahoi/browser/media_handoff/media_handoff_notice.cc` predate the gate, and no
  other patch owns this header.
- **Change:** `ahoi::media_handoff::MediaHandoffNotice` joins the list of
  legacy callers; nobody else gains access.
- **Safety:** compile-time only. The notices' text, buttons and triggers are
  unchanged.
- **Tests:** compile proof; `ahoi_media_handoff_unittests` cover the triggers.
- **Rebase/removal:** low; one forward declaration and one friend line. Drop it
  once both notices use `infobars::BrowserInfoBarManager`, at the latest when
  upstream removes `GetPassKeyForMigration()`.

## `0292-ahoi-sidebar-presentation-throughput.patch`

- **Owner:** Desktop (issue #121, 14 December 2026).
- **Why a new patch:** the animator in the overlay has no view. Only its host,
  `VerticalTabStripRegionView` (call from `0001k`), knows the compositor whose
  frames a show or hide of the sidebar uses; `0001k` stays unchanged.
- **Change:** the host passes `layer()->GetCompositor()` to
  `SidebarPresentationAnimator::SetVisible()`. With `--ahoi-motion-trace` the
  animator writes one throughput line per transition
  (`sidebar-presentation-open`, `sidebar-presentation-close`).
- **Safety:** without the switch no tracker is created and the motion is
  unchanged.
- **Tests:** `SidebarPresentationThroughputTest.*` in
  `ahoi_sidebar_tree_unittests`; real frame counts need the candidate.
- **Rebase/removal:** low; one argument. Regenerate its `after` anchor.

## `0293-ahoi-fullscreen-address-shortcut.patch`

- **Purpose** — #122 routes the rebindable ⇧⌥⌘L command to the floating
  navigation controller in macOS browser full screen. Page full screen
  stays untouched. ⇧⌘F remains sidebar search.
- **Tests** — AhoiCommandTapInteractiveUiTest.ToggleAddressBarInFullscreenWithShortcut
  and the keyboard shortcut catalog collision test.
- **Rebase/removal** — review the two BrowserView dispatch points after
  0275 and regenerate the browser_view.cc after anchor.

## `0294-ahoi-zero-tab-extension-icons.patch`

- **Purpose** — show the extension's own default icon on pinned toolbar
  buttons even when installed into an empty window. Do not fetch a hidden
  tab's site state, badge or permissions.
- **Test** — close the last tab before the bundled uBlock Origin installation
  finishes. Check the icon beside the extensions menu before and after the
  notice, then open a page and return to the empty workspace.
- **Rebase** — check the null-content path in the extension action model
  after 0097 and the tab validity guard in ToolbarActionView::UpdateState.

## `0295-ahoi-settings-mac-caption-clearance.patch`

- **Purpose** — keep the Settings title and narrow drawer below the macOS
  window buttons and floating address bar.
- **Test** — resize Settings from wide to narrow and open the drawer. Check
  that the title, menu button and first drawer item remain accessible.
- **Rebase** — verify the macOS-only toolbar margin and drawer header padding
  in `settings_ui.css` against Chromium's current toolbar layout.

## `0296-ahoi-history-swipe-and-tab-transition.patch`

- **Owner:** Desktop (17 December 2026).
- **Purpose:**
  1. Restore reliable macOS Web-content history navigation across all three
     input devices while keeping Sidebar workspace swipes untouched:
     - **Trackpad 2-finger swipe:** reset stale per-gesture touch/vertical
       state on `NSEventPhaseBegan` for chained gestures without lifting
       fingers, and require `GetCanProcessEventsWithinSubtree()` on the
       floating/auto-hiding sidebar region so an outgoing sidebar never steals
       page-edge swipes.
     - **Apple Magic Mouse 1-finger swipe:** lower Chromium 160's touchless
       threshold from `200 pt` to `80 pt`, preserve pre-ACK horizontal deltas
       while still gating activation on renderer overscroll confirmation (so
       wide tables/carousels stay scrollable), reset stale ACK state on
       `NSEventPhaseBegan`, and restore the detached-overlay safety guard.
     - **Mouse side buttons 3/4 (Back/Forward):** map macOS `buttonNumber` 3/4
       to `ui::EF_BACK_MOUSE_BUTTON` / `ui::EF_FORWARD_MOUSE_BUTTON` in
       `ui/events/cocoa`, handle side-button clicks in `BrowserView` over Views
       chrome, and forward unconsumed WebContents side-button releases to
       `BrowserWebContentsDelegate` so Back-to-Opener works consistently.
  2. Wire Ahoi's subtle `140 ms` compositor-layer `TabSwitchAnimator` fade in
     `BrowserView::OnActiveTabChanged` (interruptible, respects macOS Reduce
     Motion / `ShouldRenderRichAnimation()`, normalized before workspace
     transitions and teardown).
- **Tests:** `MacHistorySwiperTest.*`, `EventsMacTest.*`,
  `ahoi_navigation_unittests` (`HistoryMouseButtonTest.*`,
  `WorkspaceSwipeEventHandlerTest.*`), `ahoi_navigation_surface_state_unittests`
  (`TabSwitchAnimatorTest.*`), and `ahoi_sidebar_tree_unittests`
  (`SidebarBookmarkShelfViewTest.NonInteractiveSidebarCannotStealPageHistorySwipe`).
- **Rebase/removal:** low; small targeted hunks in `HistorySwiper`,
  `ui/events/cocoa`, `WebContentsDelegate`, and `BrowserView`.

## `0297-ahoi-tilt-wheel-history-navigation.patch`

- **Owner:** Desktop (17 December 2026).
- **Purpose:** Enable macOS Back/Forward history navigation in web content via
  discrete horizontal mouse tilt-wheel clicks (e.g. Logitech MX wheel tilt
  left/right) without regressing Sidebar workspace switching or horizontal page
  scrolling:
  - Wire `ahoi::HistoryTiltWheelTracker` (`//ahoi/browser/navigation:tilt_wheel_history`)
    into `HistorySwiper` for phase-less, non-precise `NSEventTypeScrollWheel`
    events over WebContents.
  - Normalize `scrollingDeltaX` with `NSEvent.isDirectionInvertedFromDevice` so
    physical left tilt always maps to Back and physical right tilt always maps
    to Forward regardless of macOS Natural Scrolling.
  - Always forward the wheel event to Blink first and navigate only after Blink
    confirms matching-axis/sign horizontal root overscroll (`PropagatesXScroll()`
    with non-zero horizontal `latest_overscroll_delta.x` + matching unconsumed
    horizontal `GestureScrollUpdate`), so wide tables/canvases/carousels, JS
    `wheel` handlers, vertical overscrolls, rapid opposite-direction flips and
    CSS `overscroll-behavior-x: none/contain` keep priority.
  - Reject modified scrolls (`Shift`/`Cmd`/`Ctrl`/`Option`, preserving
    `Shift+Scroll` horizontal scrolling), expire un-ACKed pending tilts after
    `1000 ms` on a unified `base::TimeTicks` clock (without wiping newly armed
    tilts on synthetic `kGestureScrollEnd` from prior wheel latching), and
    enforce a `300 ms` per-direction repeat cooldown for held tilt wheels.
  - Path B (`NSEventTypeSwipe` / `swipeWithEvent:`) is already covered upstream
    via `BridgedContentView::swipeWithEvent:` -> `BrowserView::OnGestureEvent`
    (`IDC_BACK`/`IDC_FORWARD`).
- **Tests:** `ahoi_navigation_unittests` (`HistoryTiltWheelTest.*`,
  `WorkspaceSwipeEventHandlerTest.*`) and `MacHistorySwiperTest`
  (`TiltWheelNavigatesBackAndForwardWithNaturalToggle`,
  `TiltWheelRespectsScrollGuardsModifiersAndCooldown`).
- **Rebase/removal:** low; targeted hunks in `chrome/browser/renderer_host/`
  (`BUILD.gn`, `DEPS`, `HistorySwiper` + unit test) after `0296`.

## `0298-ahoi-toolbar-icon-container-border-layer-bounds.patch`

- **Owner:** Desktop (17 December 2026).
- **Purpose:** Fix the displaced oval highlight border (`ToolbarIconContainerView::RoundRectBorder`)
  cutting across the floating toolbar's extensions puzzle button, divider,
  profile avatar, and app menu button when hovering a pinned extension icon.
  `ToolbarIconContainerView` attaches `border_.layer()` via
  `AddLayerToRegion(border_.layer(), LayerRegion::kBelow)`, placing it in
  `layer()->parent()`'s coordinate space (`toolbar_->layer()` in Ahoi's
  floating navigation surface), but `OnBoundsChanged()` previously set its
  bounds using `ConvertRectToWidget(GetLocalBounds())`. That added the
  sidebar width and floating toolbar top/leading inset (~308 dp x, ~24 dp y)
  a second time inside `toolbar_->layer()`. Copying `layer()->bounds()` (already
  updated in parent-layer coordinates by `View::SetBoundsRect()`) keeps the
  border aligned in both layered and non-layered toolbars.
- **Tests:** `ToolbarButtonViewsTest.ToolbarIconContainerBorderTracksLayeredFloatingToolbarBounds`
  and `ToolbarButtonViewsTest.ToolbarIconContainerBorderTracksNonLayeredToolbarBounds`
  in `chrome/browser/ui/views/toolbar/toolbar_button_unittest.cc`.
- **Rebase/removal:** trivial; single-line fix in
  `chrome/browser/ui/views/toolbar/toolbar_icon_container_view.cc` plus two
  unit tests in `toolbar_button_unittest.cc`.

## `0299-ahoi-system-default-microphone-selection.patch`

- **Owner:** Desktop (17 December 2026).
- **Purpose:** Fix macOS microphone selection in permission prompts, Page Info,
  and `chrome://settings/content/microphone` when CoreAudio enumerates a
  non-default audio input (such as a USB dock jack or virtual audio device)
  ahead of the macOS System Default microphone:
  - Previously, `MicCoordinator::OnAudioSourceInfosReceived` and
    `MediaDevicesSelectionHandler::UpdateDevicesMenu` simply skipped the
    virtual `"default"` entry at index 0 once `GetRealDefaultDeviceId` found
    the matching real device, leaving the real system default at its raw
    CoreAudio position and promoting index 1 (e.g. an unplugged Thunderbolt
    dock mic jack) to index 0. Accepting the first microphone permission
    prompt then persisted that silent device at rank 0 of
    `media.audio_input.user_preference_ranking`, overriding macOS's System
    Default on every subsequent `getUserMedia` call.
  - Replace the virtual `"default"` entry in place with the real system default
    device when `"default"` ranks earlier (deduplicating the later real entry),
    while keeping any explicit user preference ranking ahead of `"default"`
    intact.
- **Tests:** `MicCoordinatorTest.DefaultMicHandling`,
  `MicCoordinatorTest.ExplicitPreferenceOverridesSystemDefault`,
  `MediaDevicesSelectionHandlerTest.InitializeCaptureDevices_Mic`, and
  `MediaDevicesSelectionHandlerTest.InitializeCaptureDevices_Mic_SystemDefaultNotFirstInEnumeration`
  (plus repository contract test `tests/repository/test_macos_microphone_contract.py`).
- **Rebase/removal:** low; targeted hunks in
  `chrome/browser/ui/views/media_preview/mic_preview/mic_coordinator*.cc` and
  `chrome/browser/ui/webui/settings/settings_media_devices_selection_handler*.cc`.

## `0300-ahoi-magic-mouse-history-swipe.patch`

- **Owner:** Desktop (18 December 2026).
- **Purpose:** Fix Apple Magic Mouse horizontal Back/Forward swiping over web
  content (both 1-finger continuous scroll swipes and 2-finger `swipeWithEvent:`
  swipes) without regressing Sidebar workspace switching, Trackpad 2-finger
  swiping, Logitech MX discrete tilt-wheel navigation, or horizontal page
  scrollers:
  - Wire pure C++ `ahoi::MagicMouseHistorySwipeTracker`
    (`//ahoi/browser/navigation:magic_mouse_history`) into `HistorySwiper` for
    touchless (`!_receivingTouchEvents`) phased `NSEventTypeScrollWheel`
    streams:
    - Preserve initial `scrollingDeltaX`/`scrollingDeltaY` on
      `NSEventPhaseBegan` and final deltas on `NSEventPhaseEnded`, and reset
      cleanly on `NSEventPhaseMayBegin`.
    - Prevent slight initial vertical finger-arc wobble on vertically-scrollable
      pages from permanently poisoning `_firstScrollUnconsumed` when Blink
      reports full horizontal root overscroll (`delta_y != 0` and
      `latest_overscroll_delta.x` matching `delta_x * backingScaleFactor` with
      `PropagatesXScroll()`), while guarding against stale pre-GSB /
      opposite-sign ACKs and locking out horizontally scrollable containers
      (tables, carousels, canvases), JS `wheel` `preventDefault()`, and CSS
      `overscroll-behavior-x: none/contain`.
    - Lower touchless threshold to `60 pt`, continue brisk 1-finger flicks
      across finger lift (`NSEventPhaseEnded`) into `momentumPhase` (`Began`/
      `Changed`) with bounded grace/inactivity timers (`120 ms` / `250 ms` /
      `1.5 s` active tracking) plus app/window focus-loss observers so overlays
      never strand, and resolve late Blink ACKs arriving within `350 ms` after
      `NSEventPhaseEnded` (fail-closed if the source window closes/detaches).
    - Honor `AppleEnableMouseSwipeNavigateWithScrolls` (type-checked, off the
      120-Hz vertical-scroll hotpath) for touchless swipes before falling back
      to `NSEvent.swipeTrackingFromScrollEventsEnabled` (which only reads
      `AppleEnableSwipeNavigateWithScrolls` on macOS).
    - Recover cleanly from an orphaned Trackpad `_receivingTouchEvents == YES`
      latch after sustained precise touchless scrolls with zero touch movement
      (without breaking long-resting Trackpad fingers or cross-device
      Magic Mouse -> Trackpad overlay cleanup).
    - Reject modified scrolls (`Shift`/`Cmd`/`Ctrl`/`Option`) and preserve
      detached-overlay/detached-window navigation guards.
  - Handle `NSEventTypeSwipe` (`swipeWithEvent:`) directly on
    `RenderWidgetHostViewCocoa` -> `HistorySwiper` (consuming horizontal swipes
    over disallowed/unnavigable WebContents such as docked DevTools or inactive
    split panes so `BridgedContentView` cannot navigate a different active tab,
    while passing vertical swipes to `[super swipeWithEvent:event]`).
- **Tests:** `ahoi_navigation_unittests` (`HistoryMagicMouseTest.*`,
  `HistoryTiltWheelTest.*`, `WorkspaceSwipeEventHandlerTest.*`) and
  `MacHistorySwiperTest` (`MagicMouseVerticalWobbleAndBeganDeltaNavigates`,
  `MagicMouseBriskFlickWithMomentumAndGraceTimeout`,
  `MagicMouseFastFlickPendingAtEndedAndLateAck`,
  `MagicMouseRecoversFromOrphanedTrackpadTouchAndHonorsMousePref`,
  `DiscreteTwoFingerSwipeEventNavigatesBackAndForward`).
- **Rebase/removal:** low; targeted hunks in `chrome/browser/renderer_host/`
  (`BUILD.gn`, `DEPS`, `HistorySwiper` + unit test) and
  `content/app_shim_remote_cocoa/render_widget_host_view_cocoa.mm` after `0297`.

## `0301-ahoi-google-search-hint.patch`

- **Owner:** Desktop, site compatibility (19 December 2026).
- **Cause:** On Google results pages the fixed 64px left rail hides the
  beginning of the keyboard hint placed at 16px. Both belong to the page.
- **Change:** In the outermost macOS document only, require HTTPS, Google's
  search URL check and the exact /search path. Keep the LTR live region
  16px beyond the rail at widths of at least 600px. No script, extension
  dependency or change to keyboard handling. No iOS change (desktop rail).
- **Tests:** `ChromeRenderFrameObserverTest.AhoiGoogleSearchHintClearsLeftRail`
  covers desktop, resizing, RTL, missing rail, two Google domains, unrelated
  paths and a lookalike host. Manually check the German / shortcut hint at
  the page footer with the sidebar expanded in a fresh profile without filters.
- **Rebase/removal:** Recheck the renderer commit hook and the two DOM markers
  on each roll. Remove this patch once Google clears the rail itself.

## `0302-ahoi-ubo-framework-only-bundle.patch`

- **Owner:** Desktop, internal uBlock Origin Classic package (19 December 2026, #158).
- **Cause:** The package was `bundle_data` of `//ahoi/browser/extensions:service`.
  GN collects it through `:chrome_dll` for every bundle that links the framework,
  so internal builds carried six copies: framework, app and four helpers.
- **Change:** `:chrome_framework` depends on the package directly, like its other
  resources. One copy remains at the path the browser reads. Builds with
  `enable_ahoi_ubo_classic = false` are unchanged.
- **Tests:** `tests/repository/test_verify_built_app_ubo.py`;
  `scripts/verify-built-app.sh` rejects any further copy in the bundle.
- **Rebase/removal:** low; one import and one `bundle_deps` block in
  `chrome/BUILD.gn` after `0001a`.

## `0303-ahoi-wheel-end-before-back-forward-cache.patch`

- **Owner:** Desktop, macOS history swipe (19 December 2026, #157).
- **Cause:** On macOS a wheel end waits up to 100 ms for momentum. A touchless
  history swipe navigates on that same `NSEventPhaseEnded`, so the page entered
  the back/forward cache first, and Chromium dropped the waiting end. The cached
  page kept its scroll open. After a restore its next swipe produced no
  `GestureScrollBegin`, `MagicMouseHistorySwipeTracker` (patch `0300`) ignored
  the acknowledgements, and the swipe was lost. The one after it worked.
- **Change:** Send the waiting end when the page enters the cache. Route an end
  whose event the swipe consumed to the latched wheel target, so that a
  cross-process iframe under the pointer is closed too.
- **Tests:** `RenderWidgetHostViewMacTest.PendingWheelEndIsSentWhenEnteringBackForwardCache`
  (`content_unittests`); `mouse-trials.sh` with synthetic swipes, figures in
  `artifacts/build/internal-0.0.8-21/`.
- **Rebase/removal:** Recheck `MouseWheelPhaseHandler::DidEnterBackForwardCache`
  (crbug.com/447423251) on each roll. Remove the first hunk once Chromium ends
  the scroll itself.

## `0304-ahoi-handle-and-first-page-line-take-clicks.patch`

- **Owner:** Desktop, hidden navigation row (19 December 2026).
- **Cause:** `BrowserView::NonClientHitTest()` treats everything above the
  toolbar's origin as window caption. With the floating row that origin is
  24 px, while the content card starts at 12 px. On macOS a caption hit never
  reaches Views, so a click on the handle or on the first 12 px of the card
  moved the window.
- **Change:** Points of the handle or the card above that line are client area.
  The frame beside the handle still moves the window, and the sidebar keeps its
  own rule where it covers the card.
- **Tests:** `AhoiNavigationDomainPillBrowserTest.HandleAndFirstPageLineAreNotWindowCaption`
  (`ahoi_floating_browser_view_browsertests`); real clicks with
  `accept-handle.mjs` in `artifacts/build/internal-0.0.8-21/e2e/`.
- **Rebase/removal:** Recheck `GetClientAreaTop()` on each roll. Remove when the
  hit test takes the card's origin instead of the toolbar's.

## `0305-ahoi-empty-workspace-omnibox-draft.patch`

- **Owner** Desktop, #150, 19 December 2026.
- **Cause** An empty workspace can detach the visible surface without a native
  tab change. The normal deactivation hook then runs too late to capture the
  draft, and can save the cleared field over it.
- **Change** Save the draft on its original WebContents when entering the
  empty surface. After the toolbar refresh, revert the focused input and
  dismiss the separate command palette so neither shows the previous tab's
  text. Skip the redundant save if that tab is later deactivated
  from behind the empty surface. No new persistence or sync fields.
- **Tests** `MultiContentsViewBrowserTest.AhoiEmptyStateKeepsWindowAndAvoidsSyntheticTab`
  covers A → empty → A and A → empty → C → A.
- **Rebase/removal** Recheck both the native tab deactivation hook and the
  toolbar refresh. Remove once a workspace change has native tab semantics.

## `0306-ahoi-backport-m160-published-security-fixes.patch`

Chrome 159.0.8154.112/.113 (17 December 2026) published 16 security fixes.
Eleven were already in `160.0.8195.44`, among them the critical
CVE-2026-155242. This patch adds the published fixes that reached branch 8195
later and that apply to the Mac.

- `26a7c780920850e2338c8a88620ae90ad98b7f79` LevelDB: disable reuse_logs: CVE-2026-155250, bug 590196187.
- `70b9de06d86b66f1041bbae01a4f956bd9ffca0f` [HFM] Don't use tab-wide upgrade state for non-primary or non-GET navs: CVE-2026-155251, bug 590196556.
- `a5c89757c6f7ed512d381eb2db7266d5590c1e40` [Download Service] Don't use Entry after client calls that can free it: use after free, bug 572438172. The next commit builds on it.
- `e79c9ed7995e2227c956f10d5f4c26977f0b5924` [BackgroundFetch] Prevent non-GET retry downgrade and stale headers: CVE-2026-155244, bug 576203568.

Upstream code, Copyright The Chromium Authors, BSD-3-Clause. The upstream
tests are not part of the patch. Not taken: CVE-2026-155255 changes Android
code only. Drop this patch with the first pin that contains all four commits.

## `0307-ahoi-backport-m160-searchbox-profile-checks.patch`

CVE-2026-155246, bug 583365959: WebUI handlers resolved tab ids without
checking the profile. ContextualTasks is off in Ahoi, but Chromium enables the
WebUI omnibox popup by default and that popup uses the same handlers. The
patch therefore takes the whole branch 8195 series in upstream order:

- `69f373f93e97a92bde13249e8fc808a567419980` [omnibox] Validate Profile and window in WebuiOmniboxHandler
- `92e203308ea1bcab6f76f18b345c68538a17458c` [omnibox] Gate ContextualSearchboxHandler tab lookups on Profile
- `b9cbf08b8d7cde438e649a1bf476b5a9443b1e5c` [ContextualTasks] Gate tab context helpers and UserData on Profile
- `c8a9fa12ea774e7b510b874400421a92b991c299` [ContextualTasks] Gate Composebox and PageHandler tab lookups
- `794a1b72a9eb81d15bfb8b28135dcaf617536e97` [ContextualTasks] Gate coordinator and extension TabHandle lookups
- `7303766e873631e0c95d005d299da70842a9245e` [ContextualTasks] Profile-gate DesktopQueryContextualizerDelegate

Same license and exclusions as patch 0306. Drop it with the first pin that
contains the series.

## `0308-ahoi-live-preview-registration.patch`

- **Owner:** Desktop, live preview of local tabs between the user's own Macs
  (23 December 2026, `ahoi/browser/live_preview`).
- **Change:** Creates the profile service, allows its preference in the settings
  page, gives the bar in a shown tab its identifier and access to the gate for
  bars, registers the page `chrome://ahoi-live-preview` with the other internal
  pages, and declares the Bonjour type `_ahoi-tab._tcp` with a reason for the
  local network prompt of macOS.
- **Tests:** `ahoi_live_preview_unittests`, `ahoi_page_test.ts`.
- **Rebase/removal:** low; single lines next to existing Ahoi entries. The
  identifier follows the one of `0114`.

## `0309-ahoi-site-groups-settings-card.patch`

- **Owner:** Desktop, website groups in the sidebar
  (23 December 2026, `ahoi/browser/ui/site_groups`).
- **Change:** Adds the two files of the settings card "Website-Gruppen" to the
  file list of the settings page.
- **Tests:** `ahoi_settings_private_unittests`, `ahoi_page_test.ts`.
- **Rebase/removal:** low; two lines in the Ahoi block of `0001n`.

## `0310-ahoi-toolbar-sync-status.patch`

- **Owner:** Desktop, sync state in the toolbar
  (23 December 2026, `ahoi/browser/ui/sync_status`).
- **Change:** Adds Ahoi's cloud button before the profile button. The button
  hides itself while Ahoi Sync is off and does not exist in private windows.
- **Tests:** `ahoi_sync_status_unittests`.
- **Rebase/removal:** low; one block in `ToolbarView::Init()` like the pin of
  `0034`.

## `0311-ahoi-pin-split-and-preview-motion.patch`

- **Owner:** Desktop, motion (`docs/design/2026-11-22-bewegung/README.md`,
  packages M2, M3 and M6; 23 December 2026).
- **Change:** Pinning or releasing the sidebar moves margins, corner radius and
  the width taken from the page through `SidebarDockMorph` instead of switching
  them. Opening or closing a split moves the panes through `SplitPaneMorph`;
  switching to a tab that is already split does not move. The ⌘-scroll label
  fades through `ahoi::motion::FadeIn/FadeOut`.
- **Reduced motion:** the sidebar and the panes change at once; a joining pane
  and the label keep a 120 ms crossfade.
- **Tests:** `sidebar_dock_morph_unittest.cc`, `split_pane_morph_unittest.cc`.

## `0312-ahoi-passkeys-on-this-mac.patch`

- **Owner:** Desktop, passkeys (#15, 23 December 2026).
- **Change:** Names Ahoi's own Keychain group for Chromium's Touch ID
  authenticator, so a passkey can be created and used on this Mac with Touch ID
  or the login password. The key lives in the Secure Enclave and is not synced.
  The dialogs call this place "AhoiBrowser on this Mac" instead of "Your Chrome
  profile"; German is translated, other languages show English.
- **Signing:** `config/macos-entitlements.json` carries the same group. The team
  wildcard of both provisioning profiles already covers it; Apple's browser
  passkey entitlement is not needed for this path, only for iCloud Keychain.
- **Tests:** `tests/repository/test_macos_entitlements.py` and the ceremony in the
  signed app.

## `0313-ahoi-no-save-of-split-chooser.patch`

- **Owner:** Desktop, saving a tab (#159, 23 December 2026).
- **Change:** ⌘D does nothing while the active pane still shows the chooser of a
  new split. `SessionBridge::SaveTabAtWorkspaceRoot()` refuses the chooser for
  every caller; `BrowserView` reports the key as handled so that Chromium's
  bookmark dialog does not open instead.
- **Tests:** `SessionBridgeTest.DoesNotSaveTheChooserOfANewSplit` and ⌘D in the
  built app, on the chooser and on a page.
- **Rebase/removal:** low; one condition in `SaveCurrentTabToAhoiTree()` of
  `0001k`.
