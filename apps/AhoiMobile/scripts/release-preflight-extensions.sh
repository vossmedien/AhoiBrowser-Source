#!/bin/bash
# App Group and extension checks of release-preflight.sh (#69, #76), split
# out for the source line budget. Sourced by release-preflight.sh only; it
# relies on that script's ahoi_* helpers and defines functions, nothing else.

# The plist (XML on stdin) has exactly these top-level keys, no others.
ahoi_require_xml_only_keys() {
  local xml_value="$1"
  shift
  printf '%s\n' "$xml_value" | python3 -c '
import plistlib, sys
payload = plistlib.loads(sys.stdin.buffer.read())
raise SystemExit(0 if sorted(payload.keys()) == sorted(sys.argv[1:]) else 1)
' "$@" || ahoi_die "entitlements must contain exactly: $*"
}

ahoi_profile_authorizes_app_group() {
  local profile_entitlements="$1"
  local expected_group="$2"
  printf '%s\n' "$profile_entitlements" | python3 -c '
import plistlib, sys
payload = plistlib.loads(sys.stdin.buffer.read())
groups = payload.get("com.apple.security.application-groups", [])
raise SystemExit(0 if sys.argv[1] in groups else 1)
' "$expected_group" || ahoi_die "profile does not authorize App Group $expected_group"
}

# DebugLocal's app template and the extensions' template: the App Group and
# nothing else (no Keychain group, CloudKit container, Push or browser right).
ahoi_check_app_group_only_template() {
  local path="$1"
  local xml
  ahoi_require_file "$path"
  plutil -lint "$path" >/dev/null
  xml="$(plutil -convert xml1 -o - "$path")"
  ahoi_require_xml_only_keys "$xml" com.apple.security.application-groups
  ahoi_require_xml_array_exact "$xml" com.apple.security.application-groups \
    "\$(AHOI_APP_GROUP_ID)"
}

# The build's App Group, when the build defines one, is the public one.
ahoi_check_app_group_setting() {
  local source_root="$1"
  local expected
  expected="$(ahoi_public_value "$source_root" AHOI_APP_GROUP_ID)"
  printf '%s' "$expected" | grep -Eq '^group\.[A-Za-z0-9.-]+$' ||
    ahoi_die "public AHOI_APP_GROUP_ID is not an App Group identifier"
  if [ -n "${AHOI_APP_GROUP_ID:-}" ]; then
    ahoi_require_exact_setting AHOI_APP_GROUP_ID "$expected"
  fi
}

ahoi_extension_bundle_key() {
  case "$1" in
    share) printf '%s\n' AHOI_SHARE_EXTENSION_BUNDLE_ID ;;
    widgets) printf '%s\n' AHOI_WIDGETS_BUNDLE_ID ;;
    *) ahoi_die "unknown extension kind: $1" ;;
  esac
}

# Share extension and widgets (#69, #76): their own bundle identifiers below
# the app's, exactly the App Group as entitlement (none in
# PerformanceDevelopment), and no sync, command or CloudKit configuration in
# their Info.plist, so they can neither find nor open the sync keys.
ahoi_check_extension_build_settings() {
  local kind="$1"
  local source_root mode app_bundle expected_bundle info_source
  case "$kind" in
    share|widgets) ;;
    *) ahoi_die "unknown extension kind: $kind" ;;
  esac
  source_root="$(ahoi_source_root)"
  mode="${AHOI_BUILD_MODE:-}"
  ahoi_check_source_contract "$source_root"
  case "$mode" in
    DebugLocal|PerformanceDevelopment|CloudKitDevelopment|TestFlightBootstrap|DefaultBrowserDevelopment|ReleasePostGrant) ;;
    *) ahoi_die "AHOI_BUILD_MODE is missing or unsupported: $mode" ;;
  esac
  [ "${CONFIGURATION:-$mode}" = "$mode" ] ||
    ahoi_die "CONFIGURATION must match AHOI_BUILD_MODE ($mode)"
  app_bundle="$(ahoi_public_value "$source_root" AHOI_MOBILE_BUNDLE_ID)"
  expected_bundle="$(ahoi_public_value "$source_root" "$(ahoi_extension_bundle_key "$kind")")"
  case "$expected_bundle" in
    "$app_bundle".*) ;;
    *) ahoi_die "the $kind extension bundle identifier must extend $app_bundle" ;;
  esac
  ahoi_require_exact_setting PRODUCT_BUNDLE_IDENTIFIER "$expected_bundle"
  if [ "$mode" = "PerformanceDevelopment" ]; then
    ahoi_require_empty CODE_SIGN_ENTITLEMENTS
    ahoi_require_empty AHOI_APP_GROUP_ID
  else
    ahoi_require_exact_setting CODE_SIGN_ENTITLEMENTS 'AhoiMobileExtension.entitlements.template'
    ahoi_require_resolved_setting AHOI_APP_GROUP_ID
    ahoi_check_app_group_setting "$source_root"
  fi
  info_source="${INFOPLIST_FILE:-}"
  [ -n "$info_source" ] || ahoi_die "INFOPLIST_FILE is empty for the $kind extension"
  case "$info_source" in /*) ;; *) info_source="$source_root/$info_source" ;; esac
  ahoi_require_file "$info_source"
  ahoi_require_extension_info "$info_source" '$(AHOI_APP_GROUP_ID)' "$kind extension"
  ahoi_check_signing_style "$mode"
  ahoi_note "$mode $kind extension: own bundle identifier, App Group only, no Keychain group"
}

# Signed extension entitlements: an allowlist, not a blocklist. Exactly the
# App Group plus Apple's identity keys; get-task-allow, when present, false.
ahoi_require_extension_entitlements() {
  local xml_value="$1" bundle="$2"
  printf '%s\n' "$xml_value" | python3 -c '
import plistlib, sys
payload = plistlib.loads(sys.stdin.buffer.read())
allowed = {"application-identifier", "com.apple.developer.team-identifier",
           "com.apple.security.application-groups", "get-task-allow", "beta-reports-active"}
extra = sorted(set(payload) - allowed)
if extra or payload.get("get-task-allow", False) is not False:
    print(", ".join(extra) or "get-task-allow", file=sys.stderr)
    raise SystemExit(1)
' || ahoi_die "extension $bundle is signed with entitlements beyond the App Group"
}

# The built extension Info.plist: no sync, command or CloudKit configuration
# and exactly the expected App Group.
ahoi_require_extension_info() {
  local info="$1" expected_group="$2" label="$3"
  plutil -convert xml1 -o - "$info" | python3 -c '
import plistlib, re, sys
payload = plistlib.loads(sys.stdin.buffer.read())
forbidden = [k for k in payload if re.match(r"(?i)^AHOI_|KEYCHAIN|CLOUDKIT", k)]
raise SystemExit(1 if forbidden or payload.get("AhoiAppGroupIdentifier") != sys.argv[1] else 0)
' "$expected_group" || ahoi_die "the $label Info.plist must name only the App Group, no sync/command/CloudKit keys"
}

# The archived app's embedded extensions: exactly share and widgets in
# PlugIns, each signed with exactly the App Group (plus Apple's identity
# keys), never a Keychain group, CloudKit container, Push or browser right.
ahoi_check_archive_extensions() {
  local app="$1" expected_prefix="$2" expected_team="$3" app_group="$4" source_root="$5"
  local plugins="$app/PlugIns" appex bundle seen="" entitlements profile_xml profile_entitlements
  local share_bundle widgets_bundle
  share_bundle="$(ahoi_public_value "$source_root" AHOI_SHARE_EXTENSION_BUNDLE_ID)"
  widgets_bundle="$(ahoi_public_value "$source_root" AHOI_WIDGETS_BUNDLE_ID)"
  ahoi_require_directory "$plugins"
  [ -z "$(find "$app" -name '*.appex' -not -path "$plugins/*" -print -quit)" ] ||
    ahoi_die "archive embeds an extension outside PlugIns"
  while IFS= read -r appex; do
    bundle="$(ahoi_plist_raw "$appex/Info.plist" CFBundleIdentifier)"
    case "$bundle" in
      "$share_bundle"|"$widgets_bundle") ;;
      *) ahoi_die "archive embeds an unexpected extension: $bundle" ;;
    esac
    seen="$seen $bundle"
    entitlements="$(codesign -d --entitlements :- "$appex" 2>/dev/null || true)"
    [ -n "$entitlements" ] || ahoi_die "extension $bundle has no readable signed entitlements"
    ahoi_require_xml_string "$entitlements" application-identifier "$expected_prefix.$bundle"
    ahoi_require_xml_array_exact "$entitlements" com.apple.security.application-groups "$app_group"
    ahoi_require_extension_entitlements "$entitlements" "$bundle"
    ahoi_require_extension_info "$appex/Info.plist" "$app_group" "$bundle extension"
    profile_xml="$(security cms -D -i "$appex/embedded.mobileprovision" 2>/dev/null || true)"
    [ -n "$profile_xml" ] || ahoi_die "extension $bundle profile cannot be decoded"
    profile_entitlements="$(printf '%s\n' "$profile_xml" |
      plutil -extract Entitlements xml1 -o - - 2>/dev/null || true)"
    [ "$(printf '%s\n' "$profile_xml" |
      plutil -extract TeamIdentifier.0 raw -o - - 2>/dev/null || true)" = "$expected_team" ] ||
      ahoi_die "extension $bundle profile Team ID differs from the expected Ahoi Team"
    ahoi_profile_authorizes_app_group "$profile_entitlements" "$app_group"
  done < <(find "$plugins" -maxdepth 1 -type d -name '*.appex' -print)
  case "$seen" in
    *" $share_bundle"*) ;;
    *) ahoi_die "archive is missing the share extension" ;;
  esac
  case "$seen" in
    *" $widgets_bundle"*) ;;
    *) ahoi_die "archive is missing the widget extension" ;;
  esac
  [ "$(printf '%s\n' $seen | wc -l | tr -d ' ')" = "2" ] ||
    ahoi_die "archive must embed exactly the share and widget extensions"
}
