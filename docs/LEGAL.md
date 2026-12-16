# License and public distribution

AhoiBrowser-authored code is licensed under GPL-3.0-or-later. Chromium and
every bundled third-party component retain their own licenses and notices. A
binary release must provide the matching source, notices and license material
through the same public release location.

The public macOS release profile uses open codecs only. It excludes Widevine,
H.264/AAC and bundled uBlock Origin Classic. Those exclusions are release
properties, not permissions to redistribute any later proprietary feature.

## Release owner self-check

Before publishing an open-codec macOS candidate, the release owner records a
self-check tied to the exact DMG and source hashes. It verifies:

- the component inventory and SPDX-2.3 SBOM have no unresolved or
  `NOASSERTION` entries;
- third-party notices, license texts and corresponding source are accessible
  from the release page without a login;
- Chromium, Sparkle and every adopted source revision match the candidate;
- the source archive contains the preferred form needed to build and modify the
  shipped code, including patches and build scripts;
- the candidate contains neither a gated proprietary codec, Widevine nor a
  bundled extension without its own recorded distribution basis;
- the AhoiBrowser name and active artwork were checked against the relevant
  registers and every third-party visual asset is identified; and
- signing, notarization, package integrity and the separately documented
  update channel checks passed.

The evidence describes facts and known gaps. It is not a legal opinion and
does not make rights that the project does not hold available to others.

## Known adopted-source boundary

The Safe Storage guard draws on ARDIA and Helium for macOS. The combined
0.0.7 distribution uses GPL version 3. The later-version option for Ahoi's
own contributions does not extend to all inherited code. See the [pinned
evidence](THIRD_PARTY_REVIEW.md) and [notices](../NOTICE). Preserve the
Apache-2.0 terms and credit for ARDIA's own source. Record the file-level
limitation in release notes. This decision covers this packaging only.

## Product identities and services

Forks may retain the AhoiBrowser name and active project artwork under
[`docs/TRADEMARKS.md`](TRADEMARKS.md). Modified publishers still need their own
bundle identifiers, signing identity, update feed and update key where those
values differ. Chrome Web Store access, Google APIs, Apple services, App Store
distribution, proprietary media formats and third-party extensions have their
own terms. A technical switch or a successful local test is not evidence that
those terms are satisfied.
