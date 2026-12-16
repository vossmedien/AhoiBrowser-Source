# Third-party and release self-check

Every public candidate receives a documented, release-owner self-check of its
exact component set, source offer and visible identity. Automation proves the
candidate's contents and records. It cannot grant rights owned by third parties
or turn an unresolved source question into a conclusion.

The machine-readable release policy is an implementation of this checklist. A
release passes only when its facts, hashes and known limitations are recorded
for the exact candidate. A review result must never be invented or copied from
another version.

## Candidate evidence

The release record contains one immutable directory with:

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

## Required self-check decisions

`third-party-license-and-source` records license compatibility, attribution,
notices, source availability, Sparkle and Chromium obligations, plus any
separately distributed extension, filter list, codec or CDM. A candidate with a
proprietary codec, Widevine, bundled uBlock Origin or another gated component
must identify its distribution basis. Omitting a component is recorded as an
exclusion, not as permission for a future build to include it.

`trademark-and-branding` records the AhoiBrowser name and active-artwork policy,
Chrome/Google branding checks, Chromium attribution, the publisher shown to a
user and every intended distribution channel. The normative project rules are
in `docs/TRADEMARKS.md`. It does not require a fork to rebrand.

## Adopted third-party source

Source taken from another project into Ahoi's own patches or overlay is
recorded here with origin, revision, license and extent. The release owner
checks that attribution and compatibility against the exact candidate. An entry
records engineering evidence, not a conclusion beyond that evidence.

### Safe Storage key guard (issue #61)

Ahoi files: `patches/chromium/0117-ahoi-safe-storage-key-guard.patch` and
`overlay/chromium/src/ahoi/browser/os_crypt/`. Patch 0117 is listed in
`patches/chromium/series`; any candidate that includes that series must carry
the provenance and limitation below.

| Origin | Revision | License | What Ahoi took |
| --- | --- | --- | --- |
| ARDIA, <https://github.com/mantrakp04/ardia>, "Copyright 2026 Mantra Patel" (`NOTICE`) | `c3878ecda687f64ca08dcd02049f2793c62fe09b` | Apache-2.0 for ARDIA's own source files (`NOTICE`, `LICENSE.Apache-2.0`, `docs/engine-build.md`); ARDIA as distributed is GPL-3.0 | From `engine/patches/chromium-safe-storage-no-silent-reset.patch`: the add-only Keychain write that reads back an existing item on `errSecDuplicateItem`, and the hook that lets the embedder decide whether a missing key may be created. From `engine/patches/chromium-pref-hash-safe-storage-key-change.patch`: accepting a tracked preference by its HMAC when the encrypted hash does not verify. From `engine/ardiacore/src/ardia/core/ac_safe_storage.mm`: the idea of probing the data directory for profile files before a key may be created. |
| Helium for macOS, <https://github.com/imputnet/helium-macos>, The Helium Authors | `37efe2c65dccc21aaf1d8ea66fd35d1348c386a8` (`patches/helium/macos/prevent-reset-on-keychain-unavailability.patch`) | GPL-3.0 | The fail-closed start that ARDIA's patch builds on: reading the key with its Keychain status, a bounded number of retries one second apart, keeping the key callback pending instead of reporting a missing key, and a dialog that ends the process without an orderly shutdown. |

**Status: kept with notices and a documented open boundary**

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

Self-check findings:

- Issue #61 assumed that ARDIA's patches are BSD-3-Clause like Chromium. The
  patch files carry no license header; ARDIA's `NOTICE` places its own work
  under Apache-2.0, and the Safe Storage patch itself builds on Helium's
  GPL-3.0 patch. The effective terms for the adopted parts are therefore
  Apache-2.0 and GPL-3.0, not BSD-3-Clause.
- Apache-2.0 requires the attribution above and a statement of changes.
  ARDIA's `NOTICE` text belongs in the generated Third-Party Notices of every
  candidate that ships this patch. A GPL-3.0 distribution is consistent with
  the cited ARDIA notice, subject to the remaining file-level question below.
- At the pinned revision Helium's [LICENSE](https://github.com/imputnet/helium-macos/blob/37efe2c65dccc21aaf1d8ea66fd35d1348c386a8/LICENSE#L634-L639)
  names The Helium Authors and includes the version 3 or later option.
  The referenced Helium patch has no separate SPDX header. Retain the
  personalized license text and do not infer a broader grant for other code.
- ARDIA's [engine notes](https://github.com/mantrakp04/ardia/blob/c3878ecda687f64ca08dcd02049f2793c62fe09b/docs/engine-build.md#L669-L675)
  describe GPL-3.0-only for patches changing Helium. The two patches above
  carry no individual SPDX declaration. The [NOTICE](https://github.com/mantrakp04/ardia/blob/c3878ecda687f64ca08dcd02049f2793c62fe09b/NOTICE)
  distinguishes ARDIA's own Apache-2.0 contributions from the GPLv3 build.
  For the combined 0.0.7 package use GPL version 3. Preserve upstream notices
  and Apache-2.0 terms. Ahoi's GPL-3.0-or-later headers cover its own work.
  Do not extend the later-version option to the combined package.
- The component inventory must include ARDIA and Helium, or the release owner
  must record a source-backed reason why their notices alone are sufficient.

## Release record and limits

The self-check identifies the release owner, time, immutable candidate hashes,
evidence locations, source and notice URLs, searched name and artwork terms,
and every known limitation. It must be regenerated for a changed candidate.
Engineering must not claim a legal clearance, a trademark registration or a
third-party permission that the record does not establish.

The remaining file-level limitation concerns permission to redistribute
all inherited parts under a future GPL version. No such permission is
asserted for 0.0.7. Retain this limitation in the release record.

## 0.0.7 Chromium attribution

The 482 credits were compared with the build's generated credits and
dependency list. One ambiguous jsoncpp entry reduced to one source. The
other 23 shared notices cover 52 matches in 47 source directories. Preserve
all matching declarations with their versions, paths and license hashes in
`licenses/Shared-Notices.json` in the notices archive. The hash comparison
normalizes whitespace and joins multi-file terms in declared order. These
are attribution records. They do not prove which objects the linker used.

## Name search record, 16 December 2026

DPMAregister, basic search, DE, EM and IR collections selected. Neither
`AhoiBrowser` nor the conjunction `Ahoi` and `Browser` returned a result.
`Ahoi` in Nice class 9 or 42 returned 26 records including Hamburg Ahoi and
ahoi.digital. This was a word search only. TMview did not finish loading.
No conclusion on similarity, artwork, territorial reach or validity follows.
Keep the full AhoiBrowser identifier on downloads. Do not present this as
trademark clearance.
