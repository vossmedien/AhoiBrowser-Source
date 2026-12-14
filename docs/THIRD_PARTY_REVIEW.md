# Third-party and release-brand review

Every public release candidate requires an independent product/legal review of
the exact shipped component set and branding. The automation can prove what is
in a candidate; it cannot grant distribution or trademark rights.

The machine-readable contract is `config/release-review-policy.json`. It ships
with `releasePassEnabled=false` and no trusted reviewer key IDs. Those values
must stay closed until the named external gate has actually been completed.

## Candidate evidence

Reviewers receive one immutable release directory containing:

- the exact component inventory and SPDX-2.3 SBOM;
- Third-Party Notices, the component license archive and corresponding-source
  offer generated from that inventory;
- the pinned Chromium and Sparkle revisions and archive hashes;
- ZIP, DMG, separate debug-symbol archive and canonical `SHA256SUMS`;
- the AhoiBrowser source commit, build number and signed evidence manifest;
- known deviations and the current external-gate report.

The inventory must describe every shipped component. A missing component,
`NOASSERTION`, unresolved supplier/source location, empty license evidence or a
receipt from another candidate is a blocking failure, not a review exception.

## Required review decisions

`third-party-license-and-source` covers license compatibility, attribution,
notices, source availability, Sparkle and Chromium obligations, plus any
separately distributed extension, filter list, codec or CDM. Proprietary codec,
Widevine, uBlock Origin and Apple/App Store questions retain their own external
gates; omitting a gated component from a build does not mark its review passed.

`trademark-and-branding` covers the AhoiBrowser name/logo policy, removal of
Chrome/Google product branding, Chromium attribution, public-fork rebranding
and every intended distribution channel. The normative project rules are in
`docs/TRADEMARKS.md`.

## Adopted third-party source

Source taken from another project into Ahoi's own patches or overlay is
recorded here with origin, revision, license and extent, so that the
`third-party-license-and-source` review can check attribution and
compatibility against the exact candidate. An entry records what engineering
found; it is not a completed review.

### Safe Storage key guard (issue #61)

Ahoi files: `patches/chromium/0117-ahoi-safe-storage-key-guard.patch` and
`overlay/chromium/src/ahoi/browser/os_crypt/`. Not part of any candidate until
the patch is listed in `patches/chromium/series`.

| Origin | Revision | License | What Ahoi took |
| --- | --- | --- | --- |
| ARDIA, <https://github.com/mantrakp04/ardia>, "Copyright 2026 Mantra Patel" (`NOTICE`) | `c3878ecda687f64ca08dcd02049f2793c62fe09b` | Apache-2.0 for ARDIA's own source files (`NOTICE`, `LICENSE.Apache-2.0`, `docs/engine-build.md`); ARDIA as distributed is GPL-3.0 | From `engine/patches/chromium-safe-storage-no-silent-reset.patch`: the add-only Keychain write that reads back an existing item on `errSecDuplicateItem`, and the hook that lets the embedder decide whether a missing key may be created. From `engine/patches/chromium-pref-hash-safe-storage-key-change.patch`: accepting a tracked preference by its HMAC when the encrypted hash does not verify. From `engine/ardiacore/src/ardia/core/ac_safe_storage.mm`: the idea of probing the data directory for profile files before a key may be created. |
| Helium for macOS, <https://github.com/imputnet/helium-macos>, The Helium Authors | `37efe2c65dccc21aaf1d8ea66fd35d1348c386a8` (`patches/helium/macos/prevent-reset-on-keychain-unavailability.patch`) | GPL-3.0 | The fail-closed start that ARDIA's patch builds on: reading the key with its Keychain status, a bounded number of retries one second apart, keeping the key callback pending instead of reporting a missing key, and a dialog that ends the process without an orderly shutdown. |

**Status: behalten mit Lizenzhinweisen (Nutzerentscheidung 04.12.)**

The user decided on 4 December 2026 to keep this inherited code and to add
licence notices instead of replacing it. The notices are in
[`NOTICE`](../NOTICE) at the repository root and in the file headers of the
overlay files and of patch 0117, which name origin, commit, path, SPDX
identifier and copyright. The table above stays the provenance record. Files
without an origin header are Ahoi's own. Attribution per file of patch 0117 is
in its preamble. Where it is not clear from the evidence, the preamble lists
the file as open.

The Ahoi code is a reimplementation against Chromium 157.0.8103.79 on top of
Ahoi patches `0079` and `0091`, not a copy of either patch: names, structure,
the data-directory rule, the dialog texts and Ahoi's own tests are Ahoi's.
The scripted-keychain test set-up of `safe_storage_key_guard_unittest.mm`
follows the test code in ARDIA's
`chromium-safe-storage-no-silent-reset.patch` and is named as adopted in that
file's header. The
adopted parts above are nevertheless derived from the named sources, and the
overlay files name them in their header comments.

Findings for the review:

- Issue #61 assumed that ARDIA's patches are BSD-3-Clause like Chromium. The
  patch files carry no license header; ARDIA's `NOTICE` places its own work
  under Apache-2.0, and the Safe Storage patch itself builds on Helium's
  GPL-3.0 patch. The effective terms for the adopted parts are therefore
  Apache-2.0 and GPL-3.0, not BSD-3-Clause.
- Both are compatible with a GPL-3.0 distribution of Ahoi. Apache-2.0
  requires the attribution above and a statement of changes; ARDIA's `NOTICE`
  text belongs in the generated Third-Party Notices of any candidate that
  ships this patch.
- ARDIA states that its patches which change Helium's code are
  `GPL-3.0-only` (`docs/engine-build.md`, "Licence and source"); Helium's
  repository is published as GPL-3.0 without an "or later" statement that
  engineering could find. Ahoi's overlay files carry the project's
  `GPL-3.0-or-later` header. Whether the guard files, which name both sources
  as their model, have to be `GPL-3.0-only` instead is a decision of the
  review; engineering did not change the project header on its own.
- The component inventory has no entry for ARDIA or Helium yet. Whether
  derived patch code needs one, or the notice alone suffices, is a decision of
  the `third-party-license-and-source` review.

## Fail-closed handoff

Approval must identify the exact candidate and preserve reviewer identity,
review time and stable evidence references outside generated source artifacts.
Engineering may then pin the independently controlled reviewer trust material
through a reviewed change. It must not invent an approval, copy a prior
candidate's decision, enable `releasePassEnabled`, or add a trusted reviewer key
merely because repository tests pass.

Until that handoff exists, the canonical state remains
`blocked-legal-review`, public distribution is prohibited, and Definition of
Done items 21 and 22 remain open even when local artifact generation succeeds.
