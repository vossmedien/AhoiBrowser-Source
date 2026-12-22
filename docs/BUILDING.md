# Building

## Supported host

Phase 0 targets Apple Silicon with macOS 26, Git and APFS. Disk admission uses estimated phase growth plus a safety
reserve, as described below. The [toolchain file](../config/toolchain.json)
pins the development and reference tools to Xcode 27.3 (27C47), macOS SDK 27.3
(26C57) and iOS SDK 27.3 (24C60). Use `--compatible-dev-xcode` for
standalone development checks. The `dev` and `full-dev` scripts select this
mode themselves. Upstream and release require the separately bound
`pinned-reference` inputs with identical installed SDK builds.
Keep development and release evidence separate.
The global Xcode selection is not changed.
Repository/build tooling requires Python 3.9 or newer.
The authoritative upstream requirements remain recorded alongside the Chromium
pin; `chromiumOfficial*` keeps the actual upstream macOS SDK 27.0/26A425.
The host check still fails on a mismatch with the exact selected mode's pins.

A full checkout and optimized build can exceed 100 GiB. Do not place it on a
nearly full system volume. Set an explicit absolute work root when needed:

```sh
export AHOI_WORK_ROOT="/absolute/path/to/ahoi-work"
export AHOI_XCODE_DEVELOPER_DIR="/Applications/Xcode-27.3.app/Contents/Developer"
```

The canonical work root may contain spaces. M160's pinned V8 revision
already writes relative Inspector Protocol depfile paths. The wrapper verifies
that upstream fix without modifying V8. Chromium's Rust wrapper still needs
the pinned patch for escaped absolute `OUT_DIR` paths. Both scripts read
`config/dependency-build-workarounds.json` and apply the Rust patch only
while `gn gen` and `autoninja` run. The wrapper restores the original file and
modification time on success, failure, or signal, and writes the verified
hashes to build provenance.
Preserving the original times keeps Ninja's incremental frontier intact, so a
resumed build does not rebuild thousands of already valid outputs merely
because the temporary workaround was restored. A milestone update fails closed
until the new Chromium and V8 revisions, original target bytes, and patch
applicability are reviewed and repinned.

The latest explicit user decision of 4 October 2026 removes the fixed 100 GB
host floor. `config/toolchain.json:diskSpace` now budgets expected additional
phase growth plus an 8 GiB safety reserve: checkout 60 GiB, build 20 GiB and
update 24 GiB by default. These are conservative starting estimates from the
measured M154 checkout (about 51 GiB without outputs) and target output (about
13 GiB), not promises about every milestone or optimized build. Assess downloads,
unpack/link/staging peaks and concurrent writers before each expensive phase.
A reviewed incremental operation may set `AHOI_PLANNED_GROWTH_BYTES` to its
estimated additional bytes; it never removes the safety reserve.
`AHOI_ALLOW_LOW_DISK=1` cannot bypass that reserve or the growth budget.
Do not count anticipated cleanup as available space or delete foreign candidates.

Space per Chromium tree (issue #116): the measured source checkout without
outputs is about 51 GiB (budget 60 GiB, `diskSpace.estimatedGrowthBytes.checkout`)
and one build output tree is about 13 GiB measured, budgeted 20 GiB
(`build`). A built tree therefore holds roughly 64 to 80 GiB. A second tree for
the next milestone (`docs/UPSTREAM.md`, "Fast security advance and second tree")
adds a full checkout of its own, about 51 to 60 GiB, plus a build output tree of
13 to 20 GiB once it is built; ARDIA and Crest report 32 GB and 50 GiB free for a
fresh source clone without build output. An in-place patch-level advance needs
only the `update` budget (24 GiB). Check free space on the volume of each
`AHOI_WORK_ROOT` before starting a second tree; the disk guards apply per work
root.

Existing-checkout updates retain official origin, valid HEAD, DEPS/VERSION,
clean source and exact managed `.gclient` checks before the update budget gate.
The budget is rechecked after prehydration and sync. A capacity question about
M155 does not authorize an engine update. During Ninja, the owned process-group
monitor checks free space every five seconds and stops only its command group
when the safety reserve is reached; resumable outputs remain. This protects
against observed growth, but cannot guarantee safety against a sudden unrelated
writer consuming the reserve between samples. Continue measuring at heavy phase
boundaries. Docker's logical cap is not already occupied physical storage.

Use `build-run --class apple` for the Inhouse host admission check.
Chromium work waits if Inhouse is unavailable or above its load threshold.
The development Mac holds the canonical repository.
An explicit `AHOI_JOBS` also limits GN's worker threads, so a bounded incremental
run does not start an unrestricted generator before the limited Ninja phase.
The coordinated external root is `/Volumes/Daten/Inhouse/AhoiBrowser/work`.
Before any write under `/Volumes/Daten`, scripts use the existing target helper
`~/.local/bin/inhouse-external-root` to check APFS, real mount and approved UUID,
then reject redirected work roots. A missing/wrong SSD fails without creating
an internal fallback. The same check runs during monitored commands. Keep the
small frozen project inputs separate; Xcode, simulators and Docker are unchanged.
Moving an old output tree does not prove its absolute GN paths are reusable;
regenerate GN and bind subsequent provenance/acceptance to the new root.

## Development bootstrap

```sh
./scripts/check-host.sh --compatible-dev-xcode
./scripts/bootstrap-depot-tools.sh
./scripts/fetch-chromium.sh
./scripts/run-chromium-hooks.sh --compatible-dev-xcode
```

During a Stable milestone roll, an existing clean partial-clone checkout can
prehydrate the exact pinned target before `gclient` changes its `HEAD`:

```sh
./scripts/fetch-chromium.sh --prehydrate-target
```

Since M155 `gclient sync` checks out `third_party/litert/src`, which carries
a Git LFS `post-checkout` hook; `git-lfs` must be on `PATH`. build-host.local
has no Homebrew: the official `git-lfs-darwin-arm64` release (3.8.0, SHA-256
checked against the release's `sha256sums.asc`) lives in
`~/inhouse/toolchains/git-lfs-v3.8.0/git-lfs-3.8.0`.

The roll tools (`chromium_roll.py`, `fetch-chromium.sh` hydration and
checkout state) need Python 3.10 or newer. build-host.local's `python3`
is Xcode's 3.9; put depot_tools' pinned interpreter first in `PATH`
(`$AHOI_WORK_ROOT/depot_tools/bootstrap-2@3.11.8.chromium.35_bin/python3/bin`,
see `python3_bin_reldir.txt`).

For a milestone roll (about 25 000 missing blobs in M154 and M155) the
guarded 16-blob batches are far too slow: each fetch against the shallow
blobless checkout takes minutes. Fetch the target tree once in a scratch
repository on the build host (`git init`, then
`git fetch --no-tags --depth=1 origin <pinned commit>`, about 15 minutes),
pack exactly the missing blob IDs (`git ls-tree -r` of the pin, then
`cat-file --batch-check` with `GIT_NO_LAZY_FETCH=1`) with
`git pack-objects --stdout`, add them with `git index-pack --stdin` in the
checkout, delete the scratch repository, and rerun
`./scripts/fetch-chromium.sh --prehydrate-target`, which verifies that nothing
is missing before `gclient` changes `HEAD`.

This opt-in mode is not used for the first checkout. It obtains missing
commit/tree metadata without writing a ref when necessary, then inventories
the pinned target with lazy fetching disabled and downloads only missing unique
blobs in small HTTP/1.1 batches. The immutable object-store progress is
resumable; rerunning the same command skips blobs already present. The report
is atomically written to
`artifacts/build/chromium-checkout-hydration.json`. Worktree, index, `HEAD`,
refs, `FETCH_HEAD`, and shallow-boundary changes fail closed before the normal
sync begins.

The depot_tools bootstrap disables automatic repository updates before running
the pinned checkout's `ensure_bootstrap` through an absolute
`DEPOT_TOOLS_DIR`. It then rejects a missing, absolute, escaping, or
non-executable `python3_bin_reldir.txt` target and re-verifies the configured
origin, exact commit, and clean checkout. A successful `gclient --help` alone
is not bootstrap evidence because that command can bypass depot_tools' Python
initialization.

The fetch script never silently deletes a checkout, resets local edits, or
changes a checkout whose origin is not official Chromium. It records resolved
Git and CIPD dependency closures under `artifacts/build/`, comparing the
DEPS-declared revisions with the actual installed revisions. Fetch deliberately
uses `--nohooks` and creates/revalidates the byte-exact, reviewable
`config/gclient.py`; local solutions, `custom_vars`, or target overrides are
rejected before sync and by all later provenance gates. The default hook step
fails closed unless exact Xcode 27.3/27C47, its SDK builds, dependency closure, clean
checkout, and build disk headroom all match. For local iteration,
`--compatible-dev-xcode` selects the separately labeled development entry,
which now resolves to the development Xcode 27.3/27C47 and its
exact SDK builds. That state remains rejected by the upstream/release
provenance path. Fetch invalidates the prior hook record
before every sync. More importantly, both build scripts run `gclient runhooks`
again themselves before `gn gen`; they never use the freely writable state JSON
as authority to skip execution. The Ahoi build uses the same gate while the
verified source overlay is present. State and artifact JSON files are removed
before execution and atomically published only after runhooks and the post-run
checkout verification succeed. They are diagnostic evidence, not a trust root.

## Build host gate

Chromium is never built on the development Mac (user rule 4 November 2026).
The three attempts of 9 November ended in Ninja without a code or toolchain
fault: 322/4923 steps with `BUILD_EXIT=241` and 138/4600 with `BUILD_EXIT=143`,
both with swap fully occupied.

`scripts/build-ahoi.sh`, `scripts/build-upstream.sh` and the shared gn/ninja
wrapper `scripts/build-chromium-with-dependency-workarounds.sh` therefore call
`ahoi_require_chromium_build_host` from `scripts/lib/common.sh` before free
space, Xcode selection, hooks, the Sparkle fetch, `gn gen` and `autoninja`. The
guard reads the local machine name (`scutil --get LocalHostName`) and accepts
only `build-host`; an unreadable host name refuses the build. Run the build
on `build-host.local` instead, for example through `inhouse-run`.

A single invocation may override the gate with a dated, named exception. It is
never the default, is not read from a file, and appears in the build log:

```sh
AHOI_CHROMIUM_BUILD_HOST_EXCEPTION="2026-11-09 Board-5 parity check" ./scripts/build-ahoi.sh dev
```

The value must start with a real calendar date (`YYYY-MM-DD`) followed by the
reason; a missing or impossible date, a missing reason or an empty value stays
refused. `./scripts/test-build-host-guard.sh` checks both host cases, the
malformed and the valid exception and the position of the guard in every entry
point; it fakes the host name through a `scutil` shim and never starts a build.
The same script runs in the repository regression suite.

## Baseline build

```sh
./scripts/build-upstream.sh
```

This produces an unbranded, unmodified Chromium ARM64 baseline first. It is the
control used to distinguish upstream/toolchain failures from Ahoi patches.
Production flags are intentionally separate from fast developer flags. Its
machine-readable provenance binds the app and binary hashes, generated and
configured GN arguments, complete dependency closure, Chromium/depot_tools
commits, trusted GN/Ninja/Clang/LLD binary hashes, and exact Xcode/SDK versions.

For an agent process with an isolated Keychain search list, development signing
can use `AHOI_DEV_CODESIGN_KEYCHAIN` (an existing absolute Keychain file) and
`AHOI_DEV_CODESIGN_IDENTITY` (the exact existing Apple Development name). If
identity enumeration omits this explicit match, its exact public certificate
must still pass native codeSign trust evaluation. The signer uses the same
Keychain for private-key access and verifies the resulting bundle. It does not
change the search list, trust settings or key permissions; Developer ID remains
reserved for release. No certificate or private key needs to be copied.

## Ahoi build

For managed builds on `build-host.local`, check the active output binding
in the private checkout's `AGENTS.md`. Confirm its owner, source pin, `AhoiDev/build.ninja`, `AhoiDev/.ninja_log`
and cleanup registration. Reuse that `AHOI_CHROMIUM_OUT_ROOT` across releases.
The shared build entry point reserves `AhoiDev` for `config/build/ahoi-dev.gn`,
including case variants of the directory name. Use the separate release profile
directory for an approved release. Never point release arguments at the warm
development output. Only when provisioning a new output root on internal storage
does the Inhouse helper allocate one with `inhouse-scratch ahoi-chromium`.

Release builds need `AHOI_SPARKLE_FEED_URL` and `AHOI_SPARKLE_PUBLIC_ED_KEY`
with the reviewed channel values from `config/release-policy.json`.
`build-ahoi.sh` checks both before it compiles.

Before reserving a release slot, compare the actual warm arguments with the
requested profile. Run this from the checkout that will supply the release
arguments, after the public export substitutes its open-codec profile if used.

```sh
python3 tools/gn_profile_warning.py "$AHOI_CHROMIUM_OUT_ROOT/AhoiRelease/args.gn" config/build/ahoi-release.gn
```

Group all work for one profile together. The public and internal variants
share `AhoiRelease`. Keep `symbol_level = 1` in both profiles. The public
profile used `0` until 0.0.9, which changed every compiler command and forced a
full rebuild on each switch. The shipped binaries are stripped either way.
Switching codecs still rebuilds the code that depends on them, even
when all object files still exist. The shared wrapper repeats this advisory
before `gn gen`. It never logs values or changes the build configuration.
Separately inspect `pgoProfile.changed` in the Chromium advance dry run.
An upstream PGO change can invalidate the compiler commands with identical
GN arguments. Keep the existing output in either case.

Keep that exact root for subsequent incremental builds. The guarded builders
select its fixed profile child (`AhoiDev`, `AhoiRelease`, etc.); source checkout,
pin, overlay and toolchain checks stay unchanged. The explicit root must already
exist and contain no symlink or redirected path components. Staging and
provenance bind the same root, and disk guards monitor its filesystem while
retaining the external source-mount check. With no override, the historical
`chromium/src/out` layout remains available to repository fixtures. Do not use
that SSD output layout for new Inhouse builds. Relocated incremental outputs
need GN regeneration and new candidate-bound provenance; copying bytes alone
does not accept the relocation.

```sh
./scripts/apply-overlay.sh
./scripts/build-ahoi.sh
```

With the active Xcode 27 compatible-development toolchain, bootstrap and apply
the overlay explicitly as follows; `build-ahoi.sh dev` then selects the same
installation under the development provenance label automatically:

```sh
./scripts/run-chromium-hooks.sh --compatible-dev-xcode
./scripts/apply-overlay.sh --compatible-dev-xcode
./scripts/build-ahoi.sh dev
```

The overlay script is idempotent and transactional. Its initial application
composes the standalone overlay plus the ordered patch series in an isolated Git
index, applies one validated delta, verifies the complete resulting tree, and
atomically publishes a new pin-bound state file. A state-publication failure or
interrupt rolls back only that exact delta; there is no reset fallback. Running
the same command after changing overlay files or the patch series safely
refreshes an already applied checkout: the recorded
`checkoutDeltaFingerprint` must first match the complete current checkout tree,
then only the checked old-tree-to-new-tree delta is applied and the state file
is replaced atomically. There is no reset or broad cleanup fallback; unrelated,
partial, staged, or foreign dirty state is refused and left untouched. A source
tree change invalidates prior hook evidence so the next build reruns hooks;
input-only changes that produce the identical tree update only overlay state.
Packaging, signing, notarization, stapling, DMG generation, and `/Applications`
installation are separate gates; a successful `autoninja` invocation is not a
release.

### Byte contract for upstream inputs

`config/patch-upstream-anchors.json` records, for every upstream file the patch
series touches and every upstream file the overlay replaces, the reviewed
`before` (pristine blob at the pinned commit) and `after` (composed blob)
SHA-256. `git apply` never accepts a fuzz factor, and
`chromium_roll_git.strict_apply_args()` rejects the options that would relax
context or whitespace matching, so every hunk must match exactly.

```sh
python3 tools/patch_anchors.py verify --checkout .work/chromium/src --composed
python3 tools/chromium_roll.py preflight --target <candidate-commit>
```

`verify` fails and names the file when the checkout no longer carries the
anchored upstream bytes, when a touched input is missing from the manifest, or
when the composed result differs from the reviewed `after` hash. `preflight`
runs the same comparison against its target and its composed tree and reports
it under `anchors`; `ready` stays false on any drift. A roll therefore has two
reviewed steps: regenerate the anchors for the new target
(`python3 tools/patch_anchors.py generate --revision <commit>`) and flip the pin
in the same commit. Never edit a hash to make a check pass.

### Engine smoke after every build

`scripts/engine-smoke.sh <app>` renders a `data:` URL with
`--headless --dump-dom` in a throwaway profile, requires the marker
`AHOI-ENGINE-SMOKE-OK` in the dumped DOM and requires the engine version the
bundle reports through `<app> --version` (`AhoiBrowser 159.0.8154.13`) to equal
the pin. `CFBundleShortVersionString` is the product's own marketing version and
is recorded separately in the receipt. Any deviation — non-zero engine exit,
missing marker, version mismatch — fails the build with a receipt under
`artifacts/build/engine-smoke-<stamp>.json` that names the failure.
`./scripts/build-ahoi.sh` runs it after `verify-built-app.sh`, so a bundle that
verifies but cannot render never counts as a candidate. It never opens the real
profile and disables background networking.

### Google request policy and its named limits

`overlay/chromium/src/services/network/ahoi_google_request_policy.{h,cc}` is
wired into `services/network/url_loader_factory.cc` (start),
`services/network/url_loader.cc` (`URLLoader::OnReceivedRedirect`) and
`services/network/websocket_factory.cc` (WebSocket handshakes, patch `0130`).
It refuses a browser-initiated request or handshake to a Google host with
`net::ERR_BLOCKED_BY_CLIENT` unless the pair of its purpose (traffic
annotation) and host is a reviewed exception (`kExceptions`); a host alone
grants nothing.

Never matched: navigations (`RequestMode::kNavigate`), document loads
(`RequestDestination::kDocument`) and user traffic, which is an opaque initiator
(sandboxed frame, `data:` page), a web origin (`http`, `https`, `file`, `blob`,
`filesystem`) or a `chrome-extension://` context of an extension the user
installed. `chrome://`, `chrome-untrusted://` (including the New Tab Page) and
`devtools://` are browser-side and are judged against the exception table. A
WebSocket handshake is judged when the browser process opened it or its origin
is not a page context (any origin outside the user-traffic list above).

Fail-closed covers every host of the listed Google families (`google.com`,
`googleapis.com`, `gstatic.com`, `googleusercontent.com`, `googlevideo.com`,
`gvt1/2/3.com`, `ggpht.com`, `youtube.com`, `ytimg.com`, `doubleclick.net`,
`google-analytics.com`, `googleadservices.com`, `googlesyndication.com`,
`googletagmanager.com`, `googletagservices.com`, `withgoogle.com`,
`googlezip.net`, `.google` and `.goog`) plus every `google.<ccTLD>` host. The
exception table is the complete exception set; the Web Store CRX host
`clients2.googleusercontent.com` is listed for the extension and update
purposes because `ExtensionDownloader` fetches without an initiator.

A redirect is judged like a fresh request with the same purpose; a pair marked
for it (`redirector.gvt1.com`, `edgedl.me.gvt1.com`) may also follow the CDN hop
onto a `gvt1.com` host (the CDN answers with `rrN---sn-*.gvt1.com`). Every other hop — including a jump into
`google.com` or `googleapis.com` — is blocked. `docs/UPDATES.md` compares
`annotations.xml` on every milestone roll so a renamed purpose is noticed.
Hosts are lower-cased and stripped of trailing dots before matching.

**Named limits — not covered by this gate.**

- Traffic that never becomes a gated `URLRequest` or WebSocket handshake: raw
  TCP/UDP sockets and QUIC connections from the socket factory (GCM push, parts
  of the component flow) carry no URL at this layer.
- `URLRequest`s the network service creates itself, without a `URLLoader`:
  Domain Reliability beacons, AIA certificate fetches, DNS over HTTPS and
  Reporting/NEL uploads.
- A component extension built into the browser shares the `chrome-extension://`
  scheme with user-installed extensions, so the network layer cannot tell them
  apart and both are treated as user traffic. Chromium's own component
  permissions and Site Isolation are unchanged; the policy simply adds no
  Google-host restriction for those contexts.

Covering either needs a second seam and its own review; the claim stops where
the gate stops.

Before changing `config/chromium.json` for a Stable roll, return an applied
checkout to the still-current pinned Chromium tree with:

```sh
./scripts/restore-overlay.sh
```

Restore recomposes the current source inputs, verifies the state and complete
checkout tree, reverse-applies only their exact delta, removes that state, and
invalidates hook evidence. Any mismatch is refused without broad cleanup. Run it
before editing the production pin; after the pin changes, the old state is
deliberately no longer authoritative.

The dependency-workaround build wrapper accepts one or more explicit Ninja
targets. Focused unit suites can therefore reuse the same pinned path-space
workarounds as `chrome` without a second ad-hoc build path, and several related
targets share one `gn gen` plus one temporary patch/apply/restore cycle.
`build-ahoi.sh` always includes `chrome` and accepts additional targets, for
example. Before deleting an old workaround receipt or invoking any build tool,
the wrapper canonicalizes the output directory, requires an absolute child of
the Chromium `out` directory, and rejects dot components, control characters,
non-directory components, and every existing symlink component:

```sh
./scripts/build-ahoi.sh dev ahoi_developer_toolkit_unittests \
  ahoi_developer_toolkit_ui_unittests
```

For a corrective package build, `AHOI_NINJA_KEEP_GOING=1` collects independent
compile failures in the same selected target graph (`ninja -k 0`). The default
remains stop after the first failed subcommand. Only `0` and `1` are accepted;
target validation and all source/provenance gates stay unchanged. Ninja still
exits nonzero if any required action fails, so an incomplete build cannot reach
staging, signing or the successful build receipt. This option does not execute
tests or add targets.

### Lean Chromium wave 1 and full baselines

The normal `dev` and `release` profiles are the conservative wave-1 Lean
profiles. They differ from their pre-wave-1 full baselines only by disabling
Chromium Compose and PDF Save-to-Drive. Core PDF support, printing, the Web
platform, Safe Browsing, extensions, Native Messaging, and background-extension
capability are unchanged. The exact decisions, M152 roll checks, rollback paths,
protected capabilities, and test-registry IDs live in
`config/lean-chromium-components.json`.

The byte-preserved `full-dev` and `full-release` GN profiles make the old Ahoi
configuration reproducible under distinct output directories and provenance
kinds:

```sh
./scripts/build-ahoi.sh full-dev
./scripts/build-ahoi.sh full-release
```

`full-release` is a measurement baseline, not a distributable release profile.
It keeps release-like toolchain and Sparkle stamping requirements, but the
signing, packaging, installation, and release-evidence chain continues to
accept only `AhoiBuildProfile=release` with `ahoi-release` provenance.

After building the upstream control, full release baseline, and Lean release
with the same pinned source/toolchain, generate the deterministic logical-byte,
Mach-O, Resources, and Framework/library inventory with:

```sh
python3 tools/measure_lean_bundles.py
```

The tool binds each candidate to its canonical schema-v2 build receipt, verifies
the configured and generated GN hashes, recomputes the receipt's bundle hash,
and requires one clean repository/Chromium/dependency/depot_tools/gclient,
pinned-toolchain, build-tool, and Ahoi-overlay provenance set across all three
candidates. Every receipt SHA-256 is retained in the report before it atomically
writes `artifacts/build/lean-wave-1-bundle-measurement.json`. Its report has no
wall-clock field and uses the exact rules and thresholds in
`config/lean-bundle-measurement.json`. A missed size threshold still writes the
explicit `PRODUCT_DECISION_REQUIRED` metric state, then exits with status 2; it
is never silently treated as a passing release gate.

## Stable development signing and Keychain access

`build-ahoi.sh dev` signs the finished bundle with the single valid
`Apple Development` identity available in the current macOS Keychain. This is
local development signing only: the `Developer ID Application` identity remains
reserved for the notarized release pipeline. If multiple development identities
exist, select the intended one by its exact displayed name:

```sh
export AHOI_DEV_CODESIGN_IDENTITY='Apple Development: Name (TEAMID1234)'
```

The stable identity is important for ordinary browser profiles. Chromium keeps
the profile encryption secret in its macOS Safe Storage Keychain item, whose
access control evaluates the requesting app's designated code requirement. An
ad-hoc signature has only a content-dependent CDHash requirement; every changed
build therefore looks like a new requester and can trigger another macOS
password prompt. An Apple Development signature has a stable Team ID and
certificate-backed requirement across normal incremental builds.

This does not promote the component-based development bundle into a release
candidate. Its staged component libraries retain their linker signatures and
the development signer does not enable a partial hardened runtime around them.
The non-component release pipeline signs every nested code object with the
reviewed entitlements before enabling hardened runtime, notarization and
distribution gates.

The first launch after moving from the old ad-hoc signature can still prompt
once because the existing Keychain ACL knows the preceding CDHash. Authorize
that expected AhoiBrowser request with **Always Allow** to update the access
decision; the build tooling deliberately does not delete the Safe Storage item,
rewrite its ACL, expose its secret, or weaken Keychain security.

Identity discovery fails closed if no valid Apple Development identity exists.
Configure one through Xcode before normal profile work. Disposable environments
which intentionally accept repeated Keychain prompts may opt into ad-hoc signing
explicitly:

```sh
export AHOI_ALLOW_ADHOC_DEV_SIGNING=1
export AHOI_DEV_CODESIGN_IDENTITY=-
```

That fallback is not suitable for daily-driver profiles or release evidence.
End users do not need a local signing identity; distributed builds use the
project's Developer ID, notarization, and update chain.

## Roll gate: the predecessor's profile opens at the candidate

Before a Chromium roll candidate is installed, prove that a profile created by
the last installed build still opens at the candidate (issue #142, roll policy
step 7 in `docs/UPSTREAM.md`):

```sh
./scripts/profile-adoption-smoke.sh \
  --candidate "${AHOI_WORK_ROOT:-${PWD}/.work}/chromium/src/out/AhoiDev/AhoiBrowser.app"
```

`--predecessor` defaults to `/Applications/AhoiBrowser.app`, the last installed
build. The gate gives both builds a throwaway home (`HOME` and
`CFFIXED_USER_HOME`), so the standard data directory, not a `--user-data-dir`,
lies inside it, and creates a login keychain in that home. Both builds run with
`--ahoi-safe-storage-test-item` (patch `0117`), so the only Safe Storage item is
a test item in that throwaway keychain; the user's keychain search list is
compared before and after. The browsers are driven over
`--remote-debugging-pipe`, never a TCP port, and only the gate's own processes
are stopped. No Open Computer Use is involved.

The predecessor opens a local test page that sets a persistent cookie, saves a
password through the password manager's own API, loads the generated test
extension unpacked (then reloads it, because a DevTools install alone does not
survive a restart) and quits. The gate checks the cookie, login and extension
entry on disk, then starts the candidate with `--restore-last-session` (Ahoi
treats the debugging pipe as an explicit startup request and defers to
Chromium) and requires the restored tab, the cookie sent to the test page, the
listed password and the enabled extension running on the test page. It also
records the `chrome://version` profile path of both runs, which must be the
standard directory inside the throwaway home.

Exit 0: all four adopted. 1: the candidate did not adopt the profile, with a
named reason, for example `Cookies nicht lesbar` when it cannot use the
profile's key. 2: nothing was judged, because a precondition, the isolation,
the predecessor's profile or the gate itself failed, or the run was
interrupted; a changed keychain search list of the user always ends with 2.
The test page issues its cookie only once, so the candidate can only send it
back from the profile. 3: incomplete because a step was skipped (a build without `0117` gets
`--use-mock-keychain` and no password step); this never counts as passed. A
quit status other than 0 after an orderly close (`exit_type` `Normal`, as left
by Chromium's teardown watchdog) is recorded as a warning, an unorderly close
fails. `--candidate-test-item <suffix>` gives the candidate another test item:
that counter-check must end with `Cookies nicht lesbar` and exit 1.

Space and time: about 10 MB for the throwaway home under `$TMPDIR`
(`ahoi-profile-adoption.*`), which the gate keeps and names instead of deleting,
and a few kilobytes of evidence under
`artifacts/e2e/profile-adoption/<stamp>/` (or `--output`): `result.json`,
`gate.log` and the last 200 log lines of each browser. A run takes about two
minutes and shows a browser window twice, one build after the other.

## Install a verified development E2E candidate

After `build-ahoi.sh dev` has stamped, staged and signed the portable
`AhoiDev` bundle, quit every running AhoiBrowser process and install that exact
candidate through the canonical development transaction. The output parent must
already exist and each transaction uses a new immutable receipt path:

```sh
mkdir -p "${PWD}/artifacts/build"
receipt="${PWD}/artifacts/build/installed-ahoi-dev-$(git rev-parse --short=12 HEAD)-$(date -u +%Y%m%dT%H%M%SZ).json"
sudo python3 scripts/install-dev-app.py \
  --app "${AHOI_WORK_ROOT:-${PWD}/.work}/chromium/src/out/AhoiDev/AhoiBrowser.app" \
  --output "${receipt}"
```

This ordinary bundle is provider-free: it has no CloudKit entitlements, so Ahoi
Sync stays off in every profile. The installer therefore refuses such a bundle
for `/Applications/AhoiBrowser.app` and names
`scripts/install-dev-app-cloudkit.sh`; only an explicit `--without-sync`
accepts the loss of Sync on purpose, and the receipt then records
`syncCapability: {cloudKitEntitlements: absent, explicitWithoutSync: true}`. To
install a candidate that keeps Sync working, use the same arguments with
`scripts/install-dev-app-cloudkit.sh`. It prepares, signs and verifies a copy
for `cloudkit-development` (see `docs/SYNC.md`) and then runs this transaction.

Omit `sudo` when the current account can write `/Applications`. The command has
no destination option: it installs only to `/Applications/AhoiBrowser.app` and
rejects a release-profile or non-canonical candidate. Before creating staging
state, after copying to the `/Applications` filesystem, and again after
activation it applies the complete `scripts/verify-built-app.sh` contract. That
binds the current source/config stamps, ARM64 binary, portable component
manifests, Sparkle contents and the existing development signature.

The development and release installers share the same process-quiescence lock,
same-volume staging, `renameatx_np(RENAME_SWAP)` replacement,
`renameatx_np(RENAME_EXCL)` first-install protection and rollback state machine.
On replacement the previous bundle remains available at the version-, source-
and hash-bound `/Applications/.AhoiBrowser.rollback-....app` path recorded by the
receipt. If activated-bundle verification or receipt publication fails, the
prior bundle (or target absence) is restored automatically. The development
receipt is explicitly not release evidence: Developer ID, Hardened Runtime,
notarization/stapling and the production manifest still require the release
pipeline documented in `docs/RELEASING.md`.

## Google API keys

AhoiBrowser intentionally builds and runs without Google API keys or OAuth
secrets. Ordinary browsing, downloads, media, permissions, DevTools and the
Chromium extension runtime do not require a user-supplied key. The product UI
must therefore never ask an end user to configure one or show Chromium's
developer-only missing-key infobar.

Google restricts private Chrome services such as Chrome Account Sync to
authorized Google products. Ahoi does not embed shared credentials or pretend
that adding a personal key enables Chrome Sync; cross-device browser state uses
the independently documented Ahoi Sync provider instead. Any optional future
Google-backed integration requires its own explicit product, privacy, quota and
distribution review and remains separate from core browsing.

## Build profiles

- `upstream-release`: unmodified Chromium control, ARM64, non-component.
- `ahoi-dev`: faster local Ahoi iteration while retaining sandbox behavior;
  uses the development provenance label for the current Xcode 27.3 toolchain.
- `ahoi-release`: optimized, non-component, unsigned candidate for the later
  signing and notarization pipeline.

Every supported Ahoi desktop profile compiles the exact, narrowly gated uBO
Classic bootstrap so the one-click product path can be tested and used. The
unmodified `upstream-release` control does not. Public redistribution and a
future signed update catalog remain separate fail-closed legal and operational
gates.

All profiles keep `mac_deployment_target = "13.0"` while
setting `mac_min_system_version = "26.0"`. The first value controls SDK symbol
availability and deprecation diagnostics throughout the upstream Chromium
core; the second writes the product's actual `LSMinimumSystemVersion` and makes
AhoiBrowser macOS-26-only. Chromium documents these as deliberately separate
levers so an application may raise its launch requirement before the entire
upstream source tree is migrated away from every older SDK API. Ahoi-owned
macOS-26 AppKit APIs belong in narrow Objective-C++ adapters guarded with
`@available(macOS 26.0, *)` (or `__builtin_available`), with no AppKit-26 types
leaking into generic Chromium headers. Do not use the deployment-target
preprocessor macro to remove the new code: the shared compiler target remains
13 by design; the linked SDK is 27.3 and `mac_sdk_min` stays 26.5 as a floor.

No supported profile uses `--no-sandbox`, `--ignore-certificate-errors`, or a
disabled site-isolation mode.
Selecting the reference Xcode through the development label is deliberately not treated
as upstream/release provenance: identical toolchain bytes do not let a
development build satisfy control, signed-candidate, or release gates.
