# AhoiBrowser

AhoiBrowser is an Apple-Silicon macOS browser built as a reviewable overlay on Chromium. It provides a vertical workspace tree, split views, browser-native profiles, HTTP authentication and privacy-first defaults. The mobile companion source is included under `apps/AhoiMobile`.

[Explore AhoiBrowser](https://ahoibrowser.vossmedien.de/?lang=en) · [Try split view](https://ahoibrowser.vossmedien.de/?lang=en#demo) · [Deutsch](https://ahoibrowser.vossmedien.de/)

## macOS availability

The first public Mac installer is still in preparation. You can try the workspace and split-view demos in your browser or build from source below. Verified installers will appear on the [releases page](https://github.com/vossmedien/AhoiBrowser-Source/releases).

The public build uses open codecs only. It ships without Widevine DRM or bundled uBlock Origin.

## Scope

This public repository is synchronized continuously from the development repository via an allowlist and secret/privacy gate. It contains the tracked overlay, Chromium patch series, mobile source, source fixtures, schemas, open-codec public GN config (`config/build/ahoi-public-release.gn`), selected build and validation scripts, public license material and curated technical documentation.

Private Git history, internal handoffs, active checkpoints, audit evidence, browser captures, signing material and generated build outputs are excluded.

## Build from source

Read [`docs/BUILDING.md`](docs/BUILDING.md) before fetching Chromium or building. For a clean open-codec build without proprietary codecs, Widevine or bundled extensions, use [`config/build/ahoi-public-release.gn`](config/build/ahoi-public-release.gn). Replace placeholder signing and CloudKit identifiers (`ABCDE12345`, `example.ahoibrowser.*`) with your own before signing.

## Contributing & Forks

Forks, issues and pull requests are welcome under GPL-3.0-or-later. See [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

AhoiBrowser-authored code is licensed under **GPL-3.0-or-later**. See [`LICENSE`](LICENSE), [`NOTICE`](NOTICE), [`docs/LEGAL.md`](docs/LEGAL.md), and [`docs/TRADEMARKS.md`](docs/TRADEMARKS.md). Chromium and bundled third-party components retain their own licenses and notices.
