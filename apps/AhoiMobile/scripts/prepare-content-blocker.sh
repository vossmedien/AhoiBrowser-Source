#!/bin/bash
set -euo pipefail

root="$(cd "${SRCROOT:?}/../.." && pwd)"
out="${TARGET_BUILD_DIR:?}/${UNLOCALIZED_RESOURCES_FOLDER_PATH:?}/AhoiContentBlocker"
case "${CONFIGURATION:?}:${AHOI_BUILD_MODE:?}" in
  DebugLocal:DebugLocal|PerformanceDevelopment:PerformanceDevelopment|CloudKitDevelopment:CloudKitDevelopment)
    package="${AHOI_UBO_CRX:-}"
    if [[ -z "$package" ]]; then
      cache="${DERIVED_FILE_DIR:?}/AhoiContentBlocker"
      AHOI_WORK_ROOT="$cache" bash "$root/scripts/fetch-ubo.sh"
      package="$cache/chromium/src/third_party/ahoi_ubo/prebuilt/ubo_classic.crx"
    fi
    python3 "$SRCROOT/scripts/build-content-rules.py" "$package" "$out.json"
    cp "$root/LICENSE" "$out.gpl.txt"
    cp "$SRCROOT/ContentBlocker.md" "$out.md"
    ;;
  *)
    # Switching configurations must never carry development lists into a distribution build.
    rm -f "$out.json" "$out.cc0.txt" "$out.gpl.txt" "$out.md"
    ;;
esac
