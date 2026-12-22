#!/bin/bash

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"
# Before free space, Xcode selection, hooks, Sparkle or ninja: Chromium is only
# built on the build host.
ahoi_require_chromium_build_host
ahoi_require_no_advance_marker
ahoi_require_build_free_space

profile="${1:-dev}"
if [ "$#" -gt 0 ]; then
  shift
fi
case "${profile}" in
  dev)
    args_file="${AHOI_REPO_ROOT}/config/build/ahoi-dev.gn"
    out_name="AhoiDev"
    toolchain_mode="compatible-development"
    hook_xcode_option="--compatible-dev-xcode"
    ;;
  full-dev)
    args_file="${AHOI_REPO_ROOT}/config/build/ahoi-full-dev.gn"
    out_name="AhoiFullDev"
    toolchain_mode="compatible-development"
    hook_xcode_option="--compatible-dev-xcode"
    ;;
  release)
    args_file="${AHOI_REPO_ROOT}/config/build/ahoi-release.gn"
    out_name="AhoiRelease"
    toolchain_mode="pinned-reference"
    hook_xcode_option=""
    ;;
  full-release)
    args_file="${AHOI_REPO_ROOT}/config/build/ahoi-full-release.gn"
    out_name="AhoiFullRelease"
    toolchain_mode="pinned-reference"
    hook_xcode_option=""
    ;;
  *)
    ahoi_die \
      "usage: $0 [dev|full-dev|release|full-release] [additional-ninja-target ...]"
    ;;
esac
targets=("chrome" "$@")

# Stamping refuses a release without these values. Check them here,
# because it only runs after the complete compilation.
case "${profile}" in
  release|full-release)
    if [ -z "${AHOI_SPARKLE_FEED_URL:-}" ] || [ -z "${AHOI_SPARKLE_PUBLIC_ED_KEY:-}" ]; then
      ahoi_die \
        "release builds need AHOI_SPARKLE_FEED_URL and AHOI_SPARKLE_PUBLIC_ED_KEY (reviewed values: config/release-policy.json)"
    fi
    ;;
esac

ahoi_select_xcode "${toolchain_mode}"
if [ "${toolchain_mode}" = "compatible-development" ]; then
  "${SCRIPT_DIR}/check-host.sh" --compatible-dev-xcode
else
  "${SCRIPT_DIR}/check-host.sh"
fi

ahoi_require_overlay_state
"${SCRIPT_DIR}/fetch-sparkle.sh"
"${SCRIPT_DIR}/fetch-ubo.sh"
hook_args=(--allow-source-overlay)
if [ -n "${hook_xcode_option}" ]; then
  hook_args+=("${hook_xcode_option}")
fi
"${SCRIPT_DIR}/run-chromium-hooks.sh" "${hook_args[@]}"
ahoi_require_overlay_state
# Fail closed when a roll brings back AI settings, features or model components.
python3 "${AHOI_REPO_ROOT}/tools/check_ai_debloat.py" \
  --chromium-src "${AHOI_CHROMIUM_SRC}"
ahoi_enable_depot_tools
ahoi_require_command gn
ahoi_require_command autoninja

out_dir="$(ahoi_chromium_output_dir "${out_name}")"

# Ninja never removes files that left bundle_data, and only a stamp tracks the
# framework symlinks. Assemble release bundles afresh so none ships leftovers.
case "${profile}" in
  release|full-release)
    rm -rf -- "${out_dir:?}/AhoiBrowser.app" \
      "${out_dir:?}/AhoiBrowser Framework.framework"
    rm -f -- "${out_dir:?}/obj/chrome/run_chrome_framework_package.stamp"
    ;;
esac

ahoi_note "generating Ahoi ${profile} build"
"${SCRIPT_DIR}/build-chromium-with-dependency-workarounds.sh" \
  "${out_dir}" "${args_file}" "${targets[@]}"

ahoi_require_overlay_state

app_path="${out_dir}/AhoiBrowser.app"
[ -d "${app_path}" ] || \
  ahoi_die "branded AhoiBrowser.app was not produced in ${out_dir}"
"${SCRIPT_DIR}/stage-component-runtime.sh" "${out_dir}" "${app_path}"
"${SCRIPT_DIR}/stamp-built-app.sh" "${app_path}" "${args_file}"
case "${profile}" in
  dev|full-dev) "${SCRIPT_DIR}/sign-development-app.sh" "${app_path}" ;;
esac
"${SCRIPT_DIR}/verify-built-app.sh" "${app_path}"
# A bundle that verifies can still carry a broken engine; prove it renders
# before the build is called complete.
"${SCRIPT_DIR}/engine-smoke.sh" "${app_path}"
python3 "${AHOI_REPO_ROOT}/tools/build_provenance.py" \
  --kind "${profile}" \
  --app "${app_path}" \
  --out-dir "${out_dir}" \
  --gn-args "${args_file}" \
  --output "${AHOI_REPO_ROOT}/artifacts/build/ahoi-${profile}-build.json"
ahoi_note "Ahoi ${profile} build complete: ${app_path}"
