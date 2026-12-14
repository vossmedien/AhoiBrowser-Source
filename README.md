# AhoiBrowser

AhoiBrowser is an Apple-Silicon macOS browser built as a reviewable overlay on Chromium. It provides a vertical workspace tree, split views, browser-native profiles, HTTP authentication and privacy-first defaults. The mobile companion source is included under `apps/AhoiMobile`.

## Download (macOS)

Public macOS releases (built with **open-source codecs only** — `proprietary_codecs = false`, `ffmpeg_branding = "Chromium"`, no Widevine DRM, no bundled uBlock Origin — Apple Developer ID signed and notarized) are published under **[GitHub Releases](https://github.com/vossmedien/AhoiBrowser-Source/releases/latest)** as soon as each build completes its automated verification.

1. Download `AhoiBrowser-<version>-macOS-arm64.dmg` (verify with `SHA256SUMS.txt`).
2. Open the DMG and drag **AhoiBrowser.app** into **Applications**.
3. Launch AhoiBrowser. The public build starts cleanly with local defaults and no private sync identifiers or personal profiles.

## Scope

This public repository is synchronized continuously from the development repository via an allowlist and secret/privacy gate. It contains the tracked overlay, Chromium patch series, mobile source, source fixtures, schemas, open-codec public GN config (`config/build/ahoi-public-release.gn`), selected build and validation scripts, public license material and curated technical documentation.

Private Git history, internal handoffs, active checkpoints, audit evidence, browser captures, signing material and generated build outputs are excluded.

## Build from source

Read [`docs/BUILDING.md`](docs/BUILDING.md) before fetching Chromium or building. For a clean open-codec build without proprietary codecs, Widevine or bundled extensions, use [`config/build/ahoi-public-release.gn`](config/build/ahoi-public-release.gn). Replace placeholder signing and CloudKit identifiers (`ABCDE12345`, `example.ahoibrowser.*`) with your own before signing.

## Contributing & Forks

Forks, issues and pull requests are welcome under GPL-3.0-or-later. See [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

AhoiBrowser-authored code is licensed under **GPL-3.0-or-later**. See [`LICENSE`](LICENSE), [`NOTICE`](NOTICE), [`docs/LEGAL.md`](docs/LEGAL.md), and [`docs/TRADEMARKS.md`](docs/TRADEMARKS.md). Chromium and bundled third-party components retain their own licenses and notices.
