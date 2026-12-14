#!/bin/bash
# Regression cases of the App Group and extension preflight (#69, #76). Runs
# release-preflight.sh against temporary copies of the signing sources; no
# build, no signing, no network. Prints one line per case and exits non-zero
# when any accepted case fails or any rejected case passes.
set -uo pipefail
SOURCE="$(cd "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/ahoi-extension-preflight.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
FAILURES=0

# set_plist_key FILE KEY JSON: key names contain dots, so no plutil key paths.
set_plist_key() {
  python3 -c '
import json, plistlib, sys
path, key, value = sys.argv[1], sys.argv[2], json.loads(sys.argv[3])
with open(path, "rb") as handle:
    payload = plistlib.load(handle)
payload[key] = value
with open(path, "wb") as handle:
    plistlib.dump(payload, handle)
' "$@"
}

copy_sources() {
  local dest="$1"
  mkdir -p "$dest/scripts" "$dest/Sources/AhoiMobileApp/Assets.xcassets/AppIcon.appiconset"
  cp "$SOURCE"/Info.plist "$SOURCE"/*.template "$dest/"
  cp -R "$SOURCE/Configurations" "$SOURCE/Extensions" "$dest/"
  cp "$SOURCE"/scripts/release-preflight.sh "$SOURCE"/scripts/release-preflight-extensions.sh "$dest/scripts/"
  cp "$SOURCE/Sources/AhoiMobileApp/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png" \
    "$dest/Sources/AhoiMobileApp/Assets.xcassets/AppIcon.appiconset/"
}

# expect accept|reject NAME ROOT ARGS... -- ENV...
expect() {
  local want="$1" name="$2" root="$3" output rc
  shift 3
  local args=()
  while [ "$#" -gt 0 ] && [ "$1" != "--" ]; do args+=("$1"); shift; done
  shift
  output="$(env -i PATH=/usr/bin:/bin:/usr/sbin SRCROOT="$root" CODE_SIGN_STYLE=Automatic "$@" \
    "$root/scripts/release-preflight.sh" "${args[@]}" 2>&1)"
  rc=$?
  if { [ "$want" = accept ] && [ "$rc" -eq 0 ]; } || { [ "$want" = reject ] && [ "$rc" -ne 0 ]; }; then
    printf 'ok    %-7s %s: %s\n' "$want" "$name" "$(printf '%s' "$output" | tail -1)"
  else
    printf 'FAIL  %-7s %s (rc=%s): %s\n' "$want" "$name" "$rc" "$(printf '%s' "$output" | tail -1)"
    FAILURES=$((FAILURES + 1))
  fi
}

GROUP=group.example.ahoibrowser.AhoiBrowser
APP_ENV=(CONFIGURATION=DebugLocal AHOI_BUILD_MODE=DebugLocal
  AHOI_MOBILE_BUNDLE_ID=example.ahoibrowser.AhoiBrowser AHOI_MOBILE_CORE_BUNDLE_ID=example.ahoibrowser.AhoiBrowser.core
  AHOI_MOBILE_TEST_BUNDLE_ID=example.ahoibrowser.AhoiBrowser.tests
  AHOI_MOBILE_UI_TEST_BUNDLE_ID=example.ahoibrowser.AhoiBrowser.uitests
  AHOI_MOBILE_MARKETING_VERSION=0.1 AHOI_MOBILE_BUILD_NUMBER=1
  AHOI_APP_USES_NON_EXEMPT_ENCRYPTION=NO AHOI_SOURCE_COMMIT=NOT_AVAILABLE)
SHARE=(CONFIGURATION=DebugLocal AHOI_BUILD_MODE=DebugLocal
  PRODUCT_BUNDLE_IDENTIFIER=example.ahoibrowser.AhoiBrowser.share INFOPLIST_FILE=Extensions/AhoiShareExtension-Info.plist)
WIDGETS=(CONFIGURATION=DebugLocal AHOI_BUILD_MODE=DebugLocal
  PRODUCT_BUNDLE_IDENTIFIER=example.ahoibrowser.AhoiBrowser.widgets INFOPLIST_FILE=Extensions/AhoiWidgets-Info.plist)
PERF_SHARE=(CONFIGURATION=PerformanceDevelopment AHOI_BUILD_MODE=PerformanceDevelopment
  PRODUCT_BUNDLE_IDENTIFIER=example.ahoibrowser.AhoiBrowser.share INFOPLIST_FILE=Extensions/AhoiShareExtension-Info.plist)

clean="$TMP/clean"; copy_sources "$clean"
LOCAL=CODE_SIGN_ENTITLEMENTS=AhoiMobile.Local.entitlements.template
EXT=CODE_SIGN_ENTITLEMENTS=AhoiMobileExtension.entitlements.template

echo "App target"
expect accept "DebugLocal app with the App-Group-only template" "$clean" --build-settings -- \
  "${APP_ENV[@]}" "$LOCAL" AHOI_APP_GROUP_ID=$GROUP
expect accept "DebugLocal app without entitlements (provider-free)" "$clean" --build-settings -- \
  "${APP_ENV[@]}" CODE_SIGN_ENTITLEMENTS=
expect reject "DebugLocal app with the signed template (Keychain, CloudKit)" "$clean" --build-settings -- \
  "${APP_ENV[@]}" CODE_SIGN_ENTITLEMENTS=AhoiMobile.entitlements.template AHOI_APP_GROUP_ID=$GROUP
expect reject "DebugLocal app with a foreign App Group" "$clean" --build-settings -- \
  "${APP_ENV[@]}" "$LOCAL" AHOI_APP_GROUP_ID=group.com.example.foreign

echo "Extensions"
expect accept "share extension, App Group only" "$clean" --extension-build-settings share -- \
  "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP
expect accept "widget extension, App Group only" "$clean" --extension-build-settings widgets -- \
  "${WIDGETS[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP
expect accept "share extension in PerformanceDevelopment, no entitlements" "$clean" \
  --extension-build-settings share -- "${PERF_SHARE[@]}" CODE_SIGN_ENTITLEMENTS= AHOI_APP_GROUP_ID=
expect reject "share extension signed with the app template (sync Keychain group)" "$clean" \
  --extension-build-settings share -- "${SHARE[@]}" CODE_SIGN_ENTITLEMENTS=AhoiMobile.entitlements.template \
  AHOI_APP_GROUP_ID=$GROUP
expect reject "share extension with a foreign App Group" "$clean" --extension-build-settings share -- \
  "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=group.com.example.foreign
expect reject "share extension under a foreign bundle identifier" "$clean" --extension-build-settings share -- \
  CONFIGURATION=DebugLocal AHOI_BUILD_MODE=DebugLocal PRODUCT_BUNDLE_IDENTIFIER=com.example.share \
  INFOPLIST_FILE=Extensions/AhoiShareExtension-Info.plist "$EXT" AHOI_APP_GROUP_ID=$GROUP
expect reject "share extension without App Group in DebugLocal" "$clean" --extension-build-settings share -- \
  "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=
expect reject "unknown extension kind" "$clean" --extension-build-settings keyboard -- \
  "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP

echo "Tampered sources"
keychain="$TMP/keychain"; copy_sources "$keychain"
set_plist_key "$keychain/AhoiMobileExtension.entitlements.template" keychain-access-groups '["$(AppIdentifierPrefix)example.ahoibrowser.sync"]'
expect reject "extension template with a Keychain group" "$keychain" --extension-build-settings share -- \
  "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP
container="$TMP/container"; copy_sources "$container"
set_plist_key "$container/AhoiMobileExtension.entitlements.template" com.apple.developer.icloud-container-identifiers '["iCloud.com.example.foreign"]'
expect reject "extension template with a CloudKit container" "$container" --extension-build-settings widgets -- \
  "${WIDGETS[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP
foreign="$TMP/foreign"; copy_sources "$foreign"
set_plist_key "$foreign/AhoiMobileExtension.entitlements.template" com.apple.security.application-groups '["group.com.example.foreign"]'
expect reject "extension template with a hard-coded foreign App Group" "$foreign" \
  --extension-build-settings share -- "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP
appgroup="$TMP/appgroup"; copy_sources "$appgroup"
set_plist_key "$appgroup/AhoiMobile.entitlements.template" com.apple.security.application-groups '["$(AHOI_APP_GROUP_ID)", "group.com.example.second"]'
expect reject "app template with a second App Group" "$appgroup" --build-settings -- \
  "${APP_ENV[@]}" "$LOCAL" AHOI_APP_GROUP_ID=$GROUP
infoplist="$TMP/infoplist"; copy_sources "$infoplist"
set_plist_key "$infoplist/Extensions/AhoiShareExtension-Info.plist" AHOI_SYNC_KEYCHAIN_ACCESS_GROUP '"$(AHOI_SYNC_KEYCHAIN_ACCESS_GROUP)"'
expect reject "extension Info.plist naming the sync Keychain group" "$infoplist" \
  --extension-build-settings share -- "${SHARE[@]}" "$EXT" AHOI_APP_GROUP_ID=$GROUP

echo "Archived extensions (--archive part, codesign and profile decoding stubbed)"
TEAM=AHOITEAM01
PREFIX="$TEAM"
# make_appex APP NAME BUNDLE [EXTRA_ENTITLEMENT_JSON] [GROUPS_JSON] [EXTRA_INFO_KEY]
make_appex() {
  local appex="$1/PlugIns/$2.appex" bundle="$3" extra="${4:-}" groups="${5:-}" info_key="${6:-}"
  [ -n "$extra" ] || extra='{}'
  [ -n "$groups" ] || groups="[\"$GROUP\"]"
  mkdir -p "$appex"
  python3 - "$appex" "$bundle" "$extra" "$groups" "$info_key" "$PREFIX" "$TEAM" "$GROUP" <<'PYFIXTURE'
import json, plistlib, sys
appex, bundle, extra, groups, info_key, prefix, team, group = sys.argv[1:]
info = {"CFBundleIdentifier": bundle, "AhoiAppGroupIdentifier": group}
if info_key:
    info[info_key] = "x"
entitlements = {"application-identifier": f"{prefix}.{bundle}", "com.apple.developer.team-identifier": team,
                "com.apple.security.application-groups": json.loads(groups), "get-task-allow": False}
entitlements.update(json.loads(extra))
profile = {"TeamIdentifier": [team], "Entitlements": {"com.apple.security.application-groups": [group]}}
for name, payload in (("Info.plist", info), ("fixture-entitlements.plist", entitlements),
                      ("fixture-profile.plist", profile)):
    with open(f"{appex}/{name}", "wb") as handle:
        plistlib.dump(payload, handle)
open(f"{appex}/embedded.mobileprovision", "w").close()
PYFIXTURE
}
# expect_archive accept|reject NAME APP
expect_archive() {
  local want="$1" name="$2" app="$3" output rc
  output="$( (
    # shellcheck source=release-preflight.sh
    source "$clean/scripts/release-preflight.sh"
    codesign() { cat "$4/fixture-entitlements.plist"; }
    security() { cat "$(dirname "$4")/fixture-profile.plist"; }
    ahoi_check_archive_extensions "$app" "$PREFIX" "$TEAM" "$GROUP" "$clean" && echo "archive extensions accepted"
  ) 2>&1)"
  rc=$?
  if { [ "$want" = accept ] && [ "$rc" -eq 0 ]; } || { [ "$want" = reject ] && [ "$rc" -ne 0 ]; }; then
    printf 'ok    %-7s %s: %s\n' "$want" "$name" "$(printf '%s' "$output" | tail -1)"
  else
    printf 'FAIL  %-7s %s (rc=%s): %s\n' "$want" "$name" "$rc" "$(printf '%s' "$output" | tail -1)"
    FAILURES=$((FAILURES + 1))
  fi
}
SHARE_ID=example.ahoibrowser.AhoiBrowser.share
WIDGETS_ID=example.ahoibrowser.AhoiBrowser.widgets
archive_case() { # NAME -> fresh app directory with both valid extensions
  local app="$TMP/archive-$1/AhoiMobile.app"
  make_appex "$app" Share "$SHARE_ID"
  make_appex "$app" Widgets "$WIDGETS_ID"
  printf '%s\n' "$app"
}
app="$(archive_case valid)"
expect_archive accept "share and widgets, App Group only" "$app"
app="$(archive_case keychain)"
make_appex "$app" Share "$SHARE_ID" '{"keychain-access-groups": ["AHOITEAM01.example.ahoibrowser.sync"]}'
expect_archive reject "extension signed with the sync Keychain group" "$app"
app="$(archive_case cloudkit)"
make_appex "$app" Widgets "$WIDGETS_ID" '{"com.apple.developer.icloud-container-identifiers": ["iCloud.com.example"]}'
expect_archive reject "extension signed with a CloudKit container" "$app"
app="$(archive_case kvstore)"
make_appex "$app" Widgets "$WIDGETS_ID" '{"com.apple.developer.ubiquity-kvstore-identifier": "AHOITEAM01.x"}'
expect_archive reject "extension signed with an iCloud key-value store" "$app"
app="$(archive_case debuggable)"
make_appex "$app" Share "$SHARE_ID" '{"get-task-allow": true}'
expect_archive reject "extension signed debuggable (get-task-allow)" "$app"
app="$(archive_case second-group)"
make_appex "$app" Share "$SHARE_ID" '{}' "[\"$GROUP\", \"group.com.example.second\"]"
expect_archive reject "extension with a second App Group" "$app"
app="$(archive_case info-key)"
make_appex "$app" Share "$SHARE_ID" '{}' "[\"$GROUP\"]" AHOI_SYNC_KEYCHAIN_ACCESS_GROUP
expect_archive reject "built extension Info.plist naming the sync Keychain group" "$app"
app="$(archive_case third)"
make_appex "$app" Keyboard example.ahoibrowser.AhoiBrowser.keyboard
expect_archive reject "a third, unexpected extension" "$app"
app="$TMP/archive-missing/AhoiMobile.app"
make_appex "$app" Share "$SHARE_ID"
expect_archive reject "widget extension missing" "$app"
app="$(archive_case outside)"
mkdir -p "$app/Extensions/Hidden.appex"
expect_archive reject "extension outside PlugIns" "$app"

echo
if [ "$FAILURES" -eq 0 ]; then echo "all extension preflight cases behave as expected"; else echo "$FAILURES case(s) failed"; fi
exit "$FAILURES"
