# AhoiBrowser

AhoiBrowser is an Apple-Silicon macOS browser built as a reviewable overlay on Chromium. It provides a vertical workspace tree, split views, browser-native profiles, HTTP authentication and privacy-first defaults. The mobile companion source is included under `apps/AhoiMobile`.

[Explore AhoiBrowser](https://ahoibrowser.vossmedien.de/?lang=en) · [Try split view](https://ahoibrowser.vossmedien.de/?lang=en#demo) · [Deutsch](https://ahoibrowser.vossmedien.de/)

## macOS availability

[**Download AhoiBrowser 0.0.7 for Mac**](https://github.com/vossmedien/AhoiBrowser-Source/releases/download/v0.0.7/AhoiBrowser-0.0.7-macOS-arm64.dmg) · [SHA-256](https://github.com/vossmedien/AhoiBrowser-Source/releases/download/v0.0.7/SHA256SUMS.txt) · [Release notes and sources](https://github.com/vossmedien/AhoiBrowser-Source/releases/tag/v0.0.7)

Requires macOS 26 or later on Apple Silicon. Open the notarized DMG and drag AhoiBrowser to Applications. Public preview. Using the public 0.0.6 release? Choose “Check for Updates…” in the AhoiBrowser menu and click “Install”. Starting with 0.0.7, Ahoi checks for updates automatically by default. You choose whether to download and install them automatically.

The public build uses open codecs only. It ships without Widevine DRM or bundled uBlock Origin.

## Scope

This public repository is synchronized continuously from the development repository via an allowlist and secret/privacy gate. It contains the tracked overlay, Chromium patch series, mobile source, source fixtures, schemas, open-codec public GN config (`config/build/ahoi-public-release.gn`), selected build and validation scripts, public license material and curated technical documentation.

Private Git history, internal handoffs, active checkpoints, audit evidence, browser captures, signing material and generated build outputs are excluded.

## Build from source

Read [`docs/BUILDING.md`](docs/BUILDING.md) before fetching Chromium or building. For a clean open-codec build without proprietary codecs, Widevine or bundled extensions, use [`config/build/ahoi-public-release.gn`](config/build/ahoi-public-release.gn). Replace placeholder signing and CloudKit identifiers (`ABCDE12345`, `example.ahoibrowser.*`) with your own before signing.

## Contributing & Forks

Forks may keep the project name and artwork. Identify your own build and use separate signing, bundle and update identities. The listed [Ahoi artwork](assets/branding/README.md) is also licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). See [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

AhoiBrowser-authored code is licensed under **GPL-3.0-or-later**. See [`LICENSE`](LICENSE), [`NOTICE`](NOTICE), [`docs/LEGAL.md`](docs/LEGAL.md), and [`docs/TRADEMARKS.md`](docs/TRADEMARKS.md). Chromium and bundled third-party components retain their own licenses and notices.
