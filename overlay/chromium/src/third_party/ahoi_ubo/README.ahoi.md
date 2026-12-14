# Bundled uBlock Origin Classic

`prebuilt/ubo_classic.crx` is the pinned uBlock Origin Classic release package
from `config/third-party-pins.json` (`dependencies.uBlockOriginClassic`). It is
never committed: `scripts/fetch-ubo.sh` downloads the exact release asset,
checks its size and SHA-256 and places it here; `scripts/build-ahoi.sh` runs it
before every build.

The browser copies the file out of the app bundle at a profile's first start
and verifies it again with the same pins as a download (complete-CRX SHA-256,
CRX3 proof, signing-key hash, fixed ID and version) before Chromium installs it.
A changed file is rejected and nothing is installed (V2, ADR 0013).

License: GPL-3.0 (uBlock Origin, https://github.com/gorhill/uBlock).
