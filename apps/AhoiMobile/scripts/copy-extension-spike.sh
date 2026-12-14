#!/bin/bash
#
# MOB-EXT-01 (ADR 0012 §4) is a DEBUG-only diagnostic. The unpacked MV3 test
# extension therefore never belongs to the release bundle: this phase copies it
# into the framework bundle for debug configurations only. Removing the folder
# reference from project.yml resources means ReleasePostGrant/TestFlightBootstrap
# never receive it in the first place.

set -euo pipefail

readonly spike_source="$SRCROOT/Sources/AhoiMobileCore/WebExtensionSpike"
readonly spike_destination="$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH/WebExtensionSpike"

case "${AHOI_BUILD_MODE:-}" in
  DebugLocal|PerformanceDevelopment|CloudKitDevelopment|DefaultBrowserDevelopment)
    if [ ! -d "$spike_source" ]; then
      printf 'Ahoi Mobile spike resource: ERROR: missing %s\n' "$spike_source" >&2
      exit 1
    fi
    rm -rf "$spike_destination"
    ditto "$spike_source" "$spike_destination"
    ;;
  TestFlightBootstrap|ReleasePostGrant)
    rm -rf "$spike_destination"
    ;;
  *)
    printf 'Ahoi Mobile spike resource: ERROR: unsupported AHOI_BUILD_MODE %s\n' \
      "${AHOI_BUILD_MODE:-<unset>}" >&2
    exit 1
    ;;
esac
