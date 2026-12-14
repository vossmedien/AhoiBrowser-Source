# ADR 0013: uBlock Origin is integrated, not merely offered

Status: accepted 2026-11-09 (user decision: uBlock Origin is to be firmly
integrated, built in or shipped preinstalled, whichever way works). Supersedes
the "No built-in broad ad blocker" boundary in `README.md` and `docs/PRIVACY.md`
for uBlock Origin. Extends [ADR 0004](0004-selective-mv2.md). Implementation is
open; plan [`docs/plans/2026-11-09-funktionsluecken-umsetzung.md`](../plans/2026-11-09-funktionsluecken-umsetzung.md),
project V2.

## Context

Until now every desktop build offered one manual one-click install of the
pinned Official GitHub release uBlock Origin Classic 1.74.0
(`docs/EXTENSION_COMPATIBILITY.md`). Nothing was preinstalled; a new profile
had no content blocking. 39 of the 57 Arc successors on byearc ship a built-in
blocker (`docs/analysen/2026-11-09-funktionsvergleich-byearc.md`).

## Decision

- Every new regular Profile of AhoiBrowser on macOS starts with uBlock Origin
  Classic installed and enabled, without a click and without a network download.
  This includes isolated Workspace Profiles (ADR 0011). Incognito follows
  Chromium's per-extension incognito permission.
- The package is the existing pinned identity: Official GitHub release 1.74.0,
  ID `fkgkibajhfbepljeaefdnfnegdcjomkh`, the pinned CRX and key hashes. It ships
  inside the signed app bundle. The existing verifier
  (`ahoi/browser/extensions/ubo_package_verifier.*`) checks it before
  installation exactly as it checks a downloaded package. No second identity, no
  unpinned MV2 and no Chromium extension-system bypass is introduced.
- Existing Profiles without uBO receive it once on first start of the new
  version, with a visible notice. A Profile that has uBO Lite keeps Lite until the
  user removes it (the existing migration rules stay).
- The user can disable uBO like any extension. If the user removes it, Ahoi does
  not reinstall it silently. Settings offers "uBlock Origin wiederherstellen".
  A removal is recorded in its own durable marker, because uninstalling Classic
  clears the existing `ahoi.extensions.ubo.*` state
  (`ubo_service_inventory.cc`, `OnExtensionUninstalled`). A removal before the
  new version cannot be told apart from never having installed uBO; the
  one-time migration therefore installs with a visible notice whose
  "Entfernen" action removes it again and sets the marker.
- Ahoi's core still contains no second, opaque request-filtering engine. The
  privacy modes (`Maximale Website-Kompatibilität`, `Mehr Schutz`) are unchanged.
- Updates keep the gated signed-catalog path (`ubo-catalog-hosting-and-signing`).
  Until it exists, a uBO update ships with an Ahoi update.
- iOS uses WebKit's content-blocking path (issue #3, P4), not this package.

## Gates

Public redistribution of the bundled package keeps the
`ubo-redistribution` legal gate in `config/external-gates.json` (GPL source
offer, name and logo use). Development builds may ship it; a public release
needs that gate closed.
