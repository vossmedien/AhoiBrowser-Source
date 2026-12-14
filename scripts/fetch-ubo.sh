#!/bin/bash

# Fetches the pinned uBlock Origin Classic CRX that AhoiBrowser ships inside
# its app bundle (V2, ADR 0013). The package is never committed: this script
# downloads the exact Official GitHub release asset named in
# config/third-party-pins.json, checks its size and SHA-256 and places it at
# third_party/ahoi_ubo/prebuilt/ in the Chromium checkout, hidden by the
# overlay's own .gitignore. The browser verifies the bundled bytes again
# (complete-CRX SHA-256, CRX3 proof, signing-key hash and fixed ID) before it
# installs anything; this check only keeps a wrong file out of the build.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"

ahoi_require_command curl
ahoi_require_command install
ahoi_require_command python3
ahoi_require_command shasum
ahoi_require_command wc

pin_file="${AHOI_REPO_ROOT}/config/third-party-pins.json"
read_pin() {
  python3 - "$pin_file" "$1" <<'PY'
import json
import pathlib
import sys

value = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
for component in sys.argv[2].split("."):
    value = value[component]
if not isinstance(value, (str, int)):
    raise SystemExit("uBO pin field is not scalar")
print(value)
PY
}

version="$(read_pin dependencies.uBlockOriginClassic.version)"
package_url="$(read_pin dependencies.uBlockOriginClassic.archive.url)"
package_sha256="$(read_pin dependencies.uBlockOriginClassic.archive.sha256)"
package_size="$(read_pin dependencies.uBlockOriginClassic.archive.size)"
destination_root="${AHOI_CHROMIUM_SRC}/third_party/ahoi_ubo/prebuilt"
# The name is fixed: //third_party/ahoi_ubo:ubo_package_bundle_data and the
# browser's bundled-package lookup both use it.
package="${destination_root}/ubo_classic.crx"

package_matches() {
  [ -f "$1" ] || return 1
  [ "$(wc -c < "$1" | tr -d '[:space:]')" = "${package_size}" ] || return 1
  [ "$(shasum -a 256 "$1" | awk '{print $1}')" = "${package_sha256}" ]
}

if package_matches "${package}"; then
  ahoi_note "uBlock Origin ${version} package verified (${package_sha256})"
  exit 0
fi

mkdir -p "${AHOI_STATE_DIR}"
work_dir="$(mktemp -d "${AHOI_STATE_DIR}/ubo-fetch.XXXXXX")"
cleanup() {
  rm -rf -- "${work_dir}"
}
trap cleanup EXIT
download="${work_dir}/ubo_classic.crx"

curl --fail --location --proto '=https' --tlsv1.2 \
  --max-filesize "${package_size}" --output "${download}" "${package_url}"
package_matches "${download}" || \
  ahoi_die "uBlock Origin package size or SHA-256 does not match the pin"

mkdir -p "${destination_root}"
install -m 0644 "${download}" "${package}"
package_matches "${package}" || \
  ahoi_die "installed uBlock Origin package does not match the pin"
ahoi_note "installed uBlock Origin ${version} package (${package_sha256})"
