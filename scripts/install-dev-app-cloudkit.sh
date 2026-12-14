#!/bin/bash
# Installs an AhoiDev candidate that can sync. The ordinary development bundle
# is provider-free, so installing it directly silently stops Ahoi Sync in every
# profile that has it enabled. This prepares a copy for CloudKit Development,
# signs and verifies it, and hands it to the canonical install transaction.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"

app=""
output=""
while [ "$#" -gt 0 ]; do
  case "$1" in
    --app) app="${2:-}"; shift 2 ;;
    --output) output="${2:-}"; shift 2 ;;
    *) ahoi_die "unknown argument: $1" ;;
  esac
done
case "${app}" in /*) ;; *) ahoi_die "--app must be absolute" ;; esac
case "${output}" in /*.json) ;; *) ahoi_die "--output must be an absolute .json path" ;; esac
[ -d "${app}" ] || ahoi_die "app bundle not found: ${app}"
[ ! -e "${output}" ] || ahoi_die "receipt already exists: ${output}"

ahoi_require_command codesign
ahoi_require_command security

export AHOI_TEAM_ID="${AHOI_TEAM_ID:-ABCDE12345}"
# Xcode-managed "Mac Team Provisioning Profile: app.ahoibrowser.AhoiBrowser"
# with the iCloud.app.ahoibrowser.AhoiBrowser container (expires 2027-11-07).
default_profile="${HOME}/Library/Developer/Xcode/UserData/Provisioning Profiles/0faa0217-19ab-4a02-8952-8aee9c626b5d.provisionprofile"
profile="${AHOI_CLOUDKIT_PROVISIONING_PROFILE:-${default_profile}}"
[ -f "${profile}" ] || ahoi_die "CloudKit Development profile missing: ${profile} (set AHOI_CLOUDKIT_PROVISIONING_PROFILE to an existing .provisionprofile)"
if [ -z "${AHOI_CODESIGN_IDENTITY:-}" ]; then
  AHOI_CODESIGN_IDENTITY="$(security find-identity -v -p codesigning |
    sed -n 's/.*"\(Apple Development: .*\)"$/\1/p' | head -n 1)"
fi
[ -n "${AHOI_CODESIGN_IDENTITY}" ] || ahoi_die "no Apple Development identity"
export AHOI_CODESIGN_IDENTITY

staging="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf -- "${staging}"' EXIT
staged_app="${staging}/AhoiBrowser.app"
evidence="${output%.json}"
release_tool="${AHOI_REPO_ROOT}/scripts/release/ahoi-release.py"

# Clones on APFS: the built bundle itself stays provider-free.
cp -cRp "${app}" "${staged_app}"
python3 "${release_tool}" prepare-macos-cloudkit \
  --app "${staged_app}" \
  --signing-profile cloudkit-development \
  --provisioning-profile "${profile}" \
  --entitlements-output "${evidence}.entitlements" \
  --output "${evidence}-cloudkit-preparation.json"
codesign --force --sign "${AHOI_CODESIGN_IDENTITY}" --timestamp=none \
  --entitlements "${evidence}.entitlements" "${staged_app}"
python3 "${release_tool}" verify-macos-cloudkit \
  --app "${staged_app}" \
  --signing-profile cloudkit-development \
  --output "${evidence}-cloudkit-verification.json"
python3 "${AHOI_REPO_ROOT}/scripts/install-dev-app.py" \
  --app "${staged_app}" --output "${output}"
