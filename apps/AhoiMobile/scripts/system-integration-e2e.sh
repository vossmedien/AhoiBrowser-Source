#!/bin/bash
# System-integration evidence (#69, #76) on a fresh, throw-away iOS simulator.
# Run from the repository root on the build host (build-run --class apple):
#
#   apps/AhoiMobile/scripts/system-integration-e2e.sh [STEP...]
#
# Steps (default: build core journeys-de journeys-en): build, core,
# journeys-de, journeys-en, ui-<lang>:<test>. Results and exported screenshots
# land in .work/system-e2e/out; the simulator is always deleted at the end.
# DebugLocal only: no signing, no real profile, no sync zone.
# The build host's copy has no usable .git (a worktree's .git points to the
# development Mac), so the caller passes the synced, clean HEAD:
#   sh -c "AHOI_E2E_SOURCE_COMMIT=$(git rev-parse HEAD) apps/AhoiMobile/scripts/system-integration-e2e.sh"
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
WORK="$ROOT/.work/system-e2e"
DD="$WORK/dd"
OUT="$WORK/out"
SHA="${AHOI_E2E_SOURCE_COMMIT:-$(git -C "$ROOT" rev-parse HEAD 2>/dev/null)}"
if ! printf '%s' "$SHA" | grep -Eq '^[0-9a-f]{40}$'; then
  echo "system-e2e: set AHOI_E2E_SOURCE_COMMIT to the exact 40-character commit of this tree" >&2
  exit 2
fi
# Where git works, the evidence binds only to a clean tree at that commit.
if HEAD_SHA="$(git -C "$ROOT" rev-parse HEAD 2>/dev/null)"; then
  if [ "$HEAD_SHA" != "$SHA" ] || [ -n "$(git -C "$ROOT" status --porcelain --untracked-files=no)" ]; then
    echo "system-e2e: the tree is not a clean checkout of $SHA" >&2
    exit 2
  fi
fi
DEVICE_NAME="Ahoi System Integration $$"
mkdir -p "$OUT"
[ "$#" -gt 0 ] || set -- build core journeys-de journeys-en
UDID=""
CURRENT_LANG=""
STATUS=0

log() { printf '%s system-e2e: %s\n' "$(date -u +%H:%M:%S)" "$*" | tee -a "$OUT/run.log" >&2; }

cleanup() {
  if [ -n "$UDID" ]; then
    xcrun simctl shutdown "$UDID" >/dev/null 2>&1 || true
    xcrun simctl delete "$UDID" >/dev/null 2>&1 && log "simulator $UDID deleted"
  fi
}
trap cleanup EXIT

xctestrun() { ls "$DD"/Build/Products/AhoiMobile_*iphonesimulator*.xctestrun 2>/dev/null | head -1; }

build() {
  log "build-for-testing DebugLocal at $SHA"
  xcodebuild -project "$ROOT/apps/AhoiMobile/AhoiMobile.xcodeproj" -scheme AhoiMobile \
    -configuration DebugLocal -sdk iphonesimulator -destination 'generic/platform=iOS Simulator' \
    -derivedDataPath "$DD" ARCHS=arm64 ONLY_ACTIVE_ARCH=YES "AHOI_SOURCE_COMMIT=$SHA" \
    build-for-testing >"$OUT/build.log" 2>&1
  local rc=$?
  grep -E '(error|warning): ' "$OUT/build.log" | grep -v '/SourcePackages/' | sort -u | head -60 >"$OUT/build-diagnostics.txt"
  grep -E 'error: ' "$OUT/build-diagnostics.txt" | head -30 >&2
  log "build rc=$rc ($(tail -1 "$OUT/build.log"))"
  echo "$rc" >"$OUT/build-exit-code"
  return "$rc"
}

ensure_device() {
  local lang="$1"
  if [ -z "$UDID" ]; then
    local runtime type
    runtime="$(xcrun simctl list runtimes -j | python3 -c '
import json, sys
rs = [r for r in json.load(sys.stdin)["runtimes"] if r["platform"] == "iOS" and r["isAvailable"]]
print(sorted(rs, key=lambda r: [int(x) for x in r["version"].split(".")])[-1]["identifier"])')"
    type="$(xcrun simctl list devicetypes -j | python3 -c '
import json, sys
names = [d for d in json.load(sys.stdin)["devicetypes"] if d.get("productFamily") == "iPhone"]
pro = [d for d in names if d["name"].endswith(" Pro")]
print((pro or names)[-1]["identifier"])')"
    UDID="$(xcrun simctl create "$DEVICE_NAME" "$type" "$runtime")" || return 1
    log "created simulator $UDID ($type, $runtime)"
    echo "$UDID $type $runtime" >"$OUT/simulator.txt"
  fi
  [ "$CURRENT_LANG" = "$lang" ] && return 0
  xcrun simctl shutdown "$UDID" >/dev/null 2>&1 || true
  # A fresh device per language: no widget, Spotlight index or app data of
  # the previous language can satisfy this language's journeys.
  if [ -n "$CURRENT_LANG" ]; then
    xcrun simctl erase "$UDID" || return 1
    log "simulator $UDID erased before $lang"
  fi
  xcrun simctl boot "$UDID" && xcrun simctl bootstatus "$UDID" -b >/dev/null || return 1
  local locale="de_DE"
  [ "$lang" = "en" ] && locale="en_US"
  xcrun simctl spawn "$UDID" defaults write "Apple Global Domain" AppleLanguages -array "$lang"
  xcrun simctl spawn "$UDID" defaults write "Apple Global Domain" AppleLocale -string "$locale"
  xcrun simctl shutdown "$UDID"
  xcrun simctl boot "$UDID" && xcrun simctl bootstatus "$UDID" -b >/dev/null || return 1
  # Face ID enrolled, so the private lock can be switched on (no real face).
  xcrun simctl spawn "$UDID" notifyutil -s com.apple.BiometricKit.enrollmentChanged 1
  xcrun simctl spawn "$UDID" notifyutil -p com.apple.BiometricKit.enrollmentChanged
  CURRENT_LANG="$lang"
  log "simulator $UDID booted in $lang"
}

run_tests() {
  local name="$1" lang="$2"
  shift 2
  ensure_device "$lang" || { log "simulator setup failed"; return 1; }
  local bundle="$OUT/$name.xcresult"
  rm -rf "$bundle"
  TEST_RUNNER_AHOI_SYSTEM_INTEGRATION_E2E=1 xcodebuild test-without-building \
    -xctestrun "$(xctestrun)" -destination "platform=iOS Simulator,id=$UDID" \
    -resultBundlePath "$bundle" -parallel-testing-enabled NO -collect-test-diagnostics never \
    "$@" >"$OUT/$name.log" 2>&1
  local rc=$?
  grep -E "Test Case .* (passed|failed|skipped)|error: |Executed [0-9]+ test" "$OUT/$name.log" | tail -40 >&2
  mkdir -p "$OUT/$name-attachments"
  xcrun xcresulttool export attachments --path "$bundle" --output-path "$OUT/$name-attachments" >/dev/null 2>&1 || true
  log "$name rc=$rc"
  echo "$rc" >"$OUT/$name-exit-code"
  return "$rc"
}

JOURNEYS=(
  testSafariShareSheetHandsTheLinkToAhoiAsANewNormalTab
  testSharedLinkOpensANormalTabWhileThePrivateSessionIsLocked
  testFavoritesWidgetOnTheHomeScreenOpensTheFavorite
  testSearchInAhoiShortcutOpensTheSearchInANormalTab
  testSpotlightFindsTheBookmarkAndNeverAPrivateTab
)

for step in "$@"; do
  case "$step" in
    build) build || { STATUS=1; break; } ;;
    core) run_tests core de -only-testing:AhoiMobileCoreTests || STATUS=1 ;;
    journeys-de | journeys-en)
      lang="${step#journeys-}"; args=()
      for t in "${JOURNEYS[@]}"; do args+=("-only-testing:AhoiMobileUITests/AhoiMobileUITests/$t"); done
      run_tests "$step" "$lang" "${args[@]}" || STATUS=1 ;;
    ui-*:*)
      spec="${step#ui-}"; lang="${spec%%:*}"; tests="${spec#*:}"; args=()
      IFS=, read -ra names <<<"$tests"
      for t in "${names[@]}"; do args+=("-only-testing:$t"); done
      run_tests "ui-$lang-$(date +%H%M%S)" "$lang" "${args[@]}" || STATUS=1 ;;
    *) log "unknown step $step"; STATUS=2 ;;
  esac
done
log "done status=$STATUS source=$SHA"
exit "$STATUS"
