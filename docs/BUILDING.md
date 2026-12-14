# Building from this source export

This repository contains AhoiBrowser source overlay and patch material, not a
complete Chromium checkout or a distributable application. To build it, obtain
the Chromium revision and toolchain pinned in `config/`, then use the scripts
under `scripts/` from a local work directory outside the checkout.

For the mobile companion, open `apps/AhoiMobile/AhoiMobile.xcodeproj` in a
current Xcode and supply your own Apple Developer Team, bundle identifiers,
CloudKit container and provisioning profiles. The identifiers in this export
are deliberately non-production placeholders and cannot sign a release.

No release binary is provided or implied. Review `LICENSE`, `NOTICE`,
`docs/LEGAL.md` and `docs/THIRD_PARTY_REVIEW.md` before any distribution.
