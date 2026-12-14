# AhoiBrowser

AhoiBrowser is an Apple-Silicon macOS browser built as a reviewable overlay on
Chromium. It provides a vertical workspace tree, split views, browser-native
profiles, HTTP authentication and privacy-first defaults. The mobile companion
source is included under `apps/AhoiMobile`.

## Scope

The export contains the tracked overlay, Chromium patch series, mobile source,
source fixtures, schemas, selected build and validation scripts, public
license material and curated technical documentation.

It deliberately excludes the private repository's Git history, internal task
handoffs, active checkpoints, audit evidence, browser and device captures,
release receipts, signing material and generated build outputs.

No binary release is provided by this export. Public binary distribution
remains subject to the legal and release gates in
[`docs/LEGAL.md`](docs/LEGAL.md) and
[`docs/THIRD_PARTY_REVIEW.md`](docs/THIRD_PARTY_REVIEW.md).

## Build orientation

Read [`docs/BUILDING.md`](docs/BUILDING.md) before fetching Chromium or
building. A Chromium checkout, the pinned toolchain and your own Apple
Developer configuration are required. The included CloudKit and signing
identifiers are intentionally non-production placeholders.

## License

AhoiBrowser-authored code is GPL-3.0-or-later. See [`LICENSE`](LICENSE),
[`NOTICE`](NOTICE), [`docs/LEGAL.md`](docs/LEGAL.md), and
[`docs/TRADEMARKS.md`](docs/TRADEMARKS.md). Chromium and other bundled
components retain their own licenses and notices.

See the [Chromium license](LICENSES/Chromium.txt), [Apache 2.0](LICENSES/Apache-2.0.txt) for the ARDIA contributions, [MPL 2.0](LICENSES/MPL-2.0.txt) for the Public Suffix List, and [Sparkle license](overlay/chromium/src/third_party/sparkle/LICENSE).

## Checks you can run without Chromium

From the repository root, run the macOS entitlement policy tests with Python 3.

```sh
python3 -m unittest discover -s tests/repository -p 'test_macos_entitlements.py'
```

These tests use a synthetic development scope. They do not contact CloudKit or prove that signing works. Some engineering checks depend on private release records or a full Chromium environment and cannot run from this snapshot alone.
