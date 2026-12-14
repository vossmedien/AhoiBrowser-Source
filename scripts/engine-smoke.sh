#!/bin/bash

# Prove that the built engine actually renders before anything is installed.
# A broken engine must fail here, not in the user's profile: the smoke renders a
# data URL in a throwaway profile, requires the marker in the dumped DOM and
# requires the bundle's reported version to match the pin. It never opens the
# real profile and never talks to the network.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"

MARKER="AHOI-ENGINE-SMOKE-OK"
usage() {
  cat <<'EOF'
Usage: ./scripts/engine-smoke.sh <AhoiBrowser.app> [--output <receipt.json>]

Renders a data URL with --headless --dump-dom in a throwaway profile, requires
the marker and the pinned version, and writes a receipt under artifacts/build/.
Exit 0 on success, 1 on any deviation.
EOF
}

app=""
output=""
while [ "$#" -gt 0 ]; do
  case "$1" in
    -h|--help) usage; exit 0 ;;
    --output)
      [ "$#" -ge 2 ] || ahoi_die "--output needs a path"
      output="$2"
      shift 2
      ;;
    -*)
      ahoi_die "unsupported option: $1"
      ;;
    *)
      [ -z "${app}" ] || ahoi_die "exactly one app bundle is accepted"
      app="$1"
      shift
      ;;
  esac
done
[ -n "${app}" ] || { usage >&2; ahoi_die "missing app bundle"; }
[ -d "${app}" ] || ahoi_die "app bundle does not exist: ${app}"

plist="${app}/Contents/Info.plist"
[ -f "${plist}" ] || ahoi_die "app bundle has no Info.plist: ${plist}"
executable_name="$(
  /usr/libexec/PlistBuddy -c "Print :CFBundleExecutable" "${plist}" 2>/dev/null || true
)"
[ -n "${executable_name}" ] || ahoi_die "Info.plist names no CFBundleExecutable"
executable="${app}/Contents/MacOS/${executable_name}"
[ -x "${executable}" ] || ahoi_die "app executable is missing or not executable: ${executable}"

# The product version in Info.plist is the app's own marketing version; the
# engine version the bundle reports is what has to equal the pin.
bundle_version="$(
  /usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "${plist}" 2>/dev/null || true
)"
pin_version="$(ahoi_json_get "${AHOI_REPO_ROOT}/config/chromium.json" version)"
reported_version="$(
  "${executable}" --version 2>/dev/null |
    grep -oE '[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+' | head -1 || true
)"

stamp="$(date -u +%Y%m%dT%H%M%SZ)"
if [ -z "${output}" ]; then
  output="${AHOI_REPO_ROOT}/artifacts/build/engine-smoke-${stamp}.json"
fi
mkdir -p "$(dirname "${output}")"

profile="$(mktemp -d "${TMPDIR:-/tmp}/ahoi-engine-smoke.XXXXXX")"
cleanup() { rm -rf "${profile}"; }
trap cleanup EXIT

dom_file="${profile}/dom.html"
dom_error="${profile}/dom.err"
set +e
"${executable}" \
  --headless \
  --disable-gpu \
  --no-first-run \
  --no-default-browser-check \
  --disable-background-networking \
  --disable-component-update \
  --user-data-dir="${profile}/data" \
  --dump-dom \
  "data:text/html,<title>ahoi-engine-smoke</title><p id=marker>${MARKER}</p>" \
  >"${dom_file}" 2>"${dom_error}"
engine_status=$?
set -e

marker_present=0
if grep -q "${MARKER}" "${dom_file}"; then
  marker_present=1
fi
dom_sha256="$(ahoi_sha256 "${dom_file}")"
version_matches=0
if [ "${reported_version}" = "${pin_version}" ]; then
  version_matches=1
fi

result="failed"
failure=""
if [ "${engine_status}" -ne 0 ]; then
  failure="engine exited with ${engine_status}"
elif [ "${marker_present}" -ne 1 ]; then
  failure="marker ${MARKER} missing from the dumped DOM"
elif [ "${version_matches}" -ne 1 ]; then
  failure="reported engine version '${reported_version}' does not match pin ${pin_version}"
else
  result="passed"
fi

python3 - "${output}" "${result}" "${failure}" "${stamp}" "${app}" \
  "${bundle_version}" "${pin_version}" "${MARKER}" "${dom_sha256}" \
  "${engine_status}" "${reported_version}" <<'PY'
import json
import sys

(
    path,
    result,
    failure,
    stamp,
    app,
    bundle_version,
    pin_version,
    marker,
    dom_sha256,
    engine_status,
    reported_version,
) = sys.argv[1:]
receipt = {
    "schemaVersion": 1,
    "kind": "engine-smoke",
    "stamp": stamp,
    "result": result,
    "failure": failure or None,
    "app": app,
    "bundleVersion": bundle_version,
    "reportedVersion": reported_version,
    "pinVersion": pin_version,
    "marker": marker,
    "markerPresent": result == "passed",
    "domSha256": dom_sha256,
    "engineExitCode": int(engine_status),
    "profile": "throwaway",
    "network": "disabled",
}
with open(path, "w", encoding="utf-8") as handle:
    json.dump(receipt, handle, indent=2, sort_keys=True)
    handle.write("\n")
print(path)
PY

if [ "${result}" != "passed" ]; then
  printf 'engine smoke failed: %s\n' "${failure}" >&2
  if [ -s "${dom_error}" ]; then
    tail -5 "${dom_error}" >&2
  fi
  exit 1
fi
ahoi_note "engine smoke passed: ${MARKER} in the dumped DOM, engine ${reported_version}"
