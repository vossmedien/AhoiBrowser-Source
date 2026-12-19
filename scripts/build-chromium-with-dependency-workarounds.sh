#!/bin/bash

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"

# The wrapper is the shared gn/ninja entry point: refuse a foreign host here
# too, so no caller can reach ninja by bypassing build-ahoi.sh.
ahoi_require_chromium_build_host
ahoi_require_no_advance_marker

[ "$#" -ge 3 ] || \
  ahoi_die "usage: $0 /absolute/out-dir /absolute/args.gn target [target ...]"
out_dir="$1"
args_file="$2"
shift 2
targets=("$@")
ahoi_require_command python3
if ! out_dir="$(ahoi_validate_chromium_output_dir "${out_dir}")"; then
  ahoi_die "unsafe Chromium output directory"
fi
[ -f "${args_file}" ] || ahoi_die "GN args file is missing: ${args_file}"
# Reconfiguring the warm component build as a release discards its incremental
# value. Check before touching even the last successful workaround receipt.
if [[ "${out_dir##*/}" = [Aa][Hh][Oo][Ii][Dd][Ee][Vv] ]] &&
   ! cmp -s "${args_file}" "${AHOI_REPO_ROOT}/config/build/ahoi-dev.gn"; then
  ahoi_die "AhoiDev is reserved for ahoi-dev.gn. Use a separate release output."
fi
for target in "${targets[@]}"; do
  case "${target}" in
    ""|-*|*[!A-Za-z0-9_./:+-]*)
      ahoi_die "unsafe Chromium build target: ${target}"
      ;;
  esac
done

case "${AHOI_NINJA_KEEP_GOING:-0}" in
  0) ninja_failure_limit=1 ;;
  1) ninja_failure_limit=0 ;;
  *) ahoi_die "AHOI_NINJA_KEEP_GOING must be 0 or 1" ;;
esac

# Our minimal .gclient omits the optional PGO hooks. A roll can leave both
# profiles stale, which otherwise fails at GN generation or deep in mksnapshot.
if grep -Eq '^is_official_build[[:space:]]*=[[:space:]]*true[[:space:]]*$' "${args_file}"; then
  ahoi_note "checking Chromium mac-arm and V8 builtins profiles before compilation"
  (
    cd "${AHOI_CHROMIUM_SRC}"
    python3 tools/update_pgo_profiles.py --target=mac-arm update \
      --gs-url-base=chromium-optimization-profiles/pgo_profiles
    python3 v8/tools/builtins-pgo/download_profiles.py download \
      --depot-tools "${AHOI_CHROMIUM_SRC}/third_party/depot_tools" \
      --check-v8-revision --quiet
  )
fi

config="${AHOI_REPO_ROOT}/config/dependency-build-workarounds.json"
receipt_name="$(ahoi_json_get "${config}" "chromiumRustDepfileSpacePaths.receiptName")"
[ "${receipt_name}" = "$(ahoi_json_get "${config}" "v8InspectorProtocolRelativeDepfilePaths.receiptName")" ] || \
  ahoi_die "dependency workaround receipt names do not match"
receipt="${out_dir}/${receipt_name}"
if [ -e "${receipt}" ] || [ -L "${receipt}" ]; then
  [ -f "${receipt}" ] || ahoi_die "refusing to replace non-file receipt: ${receipt}"
  unlink "${receipt}"
fi

chromium_key="chromiumRustDepfileSpacePaths"
chromium_id="$(ahoi_json_get "${config}" "${chromium_key}.id")"
chromium_mode="$(ahoi_json_get "${config}" "${chromium_key}.mode")"
chromium_commit="$(ahoi_json_get "${config}" "${chromium_key}.upstreamCommit")"
chromium_target_relative="$(ahoi_json_get "${config}" "${chromium_key}.targetPath")"
chromium_target_expected_sha="$(ahoi_json_get "${config}" "${chromium_key}.targetSha256")"
chromium_patch_relative="$(ahoi_json_get "${config}" "${chromium_key}.patchPath")"
chromium_patch_expected_sha="$(ahoi_json_get "${config}" "${chromium_key}.patchSha256")"
chromium_patch_path="${AHOI_REPO_ROOT}/${chromium_patch_relative}"
chromium_target_path="${AHOI_CHROMIUM_SRC}/${chromium_target_relative}"

v8_key="v8InspectorProtocolRelativeDepfilePaths"
v8_id="$(ahoi_json_get "${config}" "${v8_key}.id")"
v8_mode="$(ahoi_json_get "${config}" "${v8_key}.mode")"
v8_dependency_path="$(ahoi_json_get "${config}" "${v8_key}.dependencyPath")"
v8_commit="$(ahoi_json_get "${config}" "${v8_key}.upstreamCommit")"
v8_target_relative="$(ahoi_json_get "${config}" "${v8_key}.targetPath")"
v8_target_expected_sha="$(ahoi_json_get "${config}" "${v8_key}.targetSha256")"
v8_upstream_fix_commit="$(ahoi_json_get "${config}" "${v8_key}.upstreamFixCommit")"
v8_upstream_verification="$(ahoi_json_get "${config}" "${v8_key}.upstreamVerificationText")"
v8_root="${AHOI_CHROMIUM_SRC}/${v8_dependency_path}"
v8_target_path="${v8_root}/${v8_target_relative}"

[ "${chromium_mode}" = "apply" ] || \
  ahoi_die "Chromium Rust workaround must use apply mode"
[ "${v8_mode}" = "upstream" ] || \
  ahoi_die "V8 inspector workaround must use upstream mode"

[ "$(git -C "${AHOI_CHROMIUM_SRC}" rev-parse HEAD)" = "${chromium_commit}" ] || \
  ahoi_die "Chromium Rust workaround commit mismatch"
[ -f "${chromium_target_path}" ] || ahoi_die "Chromium Rust workaround target is missing"
[ -f "${chromium_patch_path}" ] || ahoi_die "Chromium Rust workaround patch is missing"
[ "$(ahoi_sha256 "${chromium_target_path}")" = "${chromium_target_expected_sha}" ] || \
  ahoi_die "Chromium Rust workaround target SHA-256 mismatch"
[ "$(ahoi_sha256 "${chromium_patch_path}")" = "${chromium_patch_expected_sha}" ] || \
  ahoi_die "Chromium Rust workaround patch SHA-256 mismatch"
[ -z "$(git -C "${AHOI_CHROMIUM_SRC}" status --porcelain -- "${chromium_target_relative}")" ] || \
  ahoi_die "Chromium Rust workaround target is already modified"

[ -d "${v8_root}/.git" ] || ahoi_die "V8 checkout is missing"
[ -f "${v8_target_path}" ] || ahoi_die "V8 workaround target is missing"
[ "$(git -C "${v8_root}" rev-parse HEAD)" = "${v8_commit}" ] || \
  ahoi_die "V8 workaround commit mismatch"
[ "$(ahoi_sha256 "${v8_target_path}")" = "${v8_target_expected_sha}" ] || \
  ahoi_die "V8 workaround target SHA-256 mismatch"
ahoi_require_clean_git_checkout "${v8_root}"
[ -n "${v8_upstream_fix_commit}" ] || \
  ahoi_die "V8 upstream fix commit is missing"
grep -F -- "${v8_upstream_verification}" "${v8_target_path}" >/dev/null || \
  ahoi_die "V8 upstream workaround verification is missing"

chromium_backup="$(mktemp -t ahoi-chromium-rust-depfile.XXXXXX)"
cp -p -- "${chromium_target_path}" "${chromium_backup}"
chromium_original_sha="$(ahoi_sha256 "${chromium_backup}")"

preserve_original_mtime() {
  reference="$1"
  target_path="$2"
  python3 - "${reference}" "${target_path}" <<'PY'
import os
from pathlib import Path
import sys

reference = Path(sys.argv[1])
target = Path(sys.argv[2])
reference_stat = reference.lstat()
target_stat = target.lstat()
os.utime(
    target,
    ns=(target_stat.st_atime_ns, reference_stat.st_mtime_ns),
    follow_symlinks=False,
)
if target.lstat().st_mtime_ns != reference_stat.st_mtime_ns:
    raise SystemExit(f"failed to preserve original mtime for {target}")
PY
}

restore_workarounds() {
  restore_status=0
  if [ -n "${chromium_backup}" ]; then
    chromium_restore_ok=1
    cp -p -- "${chromium_backup}" "${chromium_target_path}" || chromium_restore_ok=0
    cmp -s "${chromium_backup}" "${chromium_target_path}" || {
      echo "error: failed to restore Chromium Rust workaround target byte-for-byte" >&2
      chromium_restore_ok=0
    }
    if [ -n "$(git -C "${AHOI_CHROMIUM_SRC}" status --porcelain -- "${chromium_target_relative}")" ]; then
      echo "error: Chromium Rust workaround target is not clean after restore" >&2
      chromium_restore_ok=0
    fi
    if [ "${chromium_restore_ok}" -eq 1 ]; then
      unlink "${chromium_backup}"
      chromium_backup=""
    else
      echo "error: retained Chromium recovery backup: ${chromium_backup}" >&2
      restore_status=1
    fi
  fi
  return "${restore_status}"
}

restore_on_exit() {
  status="$?"
  trap - EXIT HUP INT TERM
  restore_workarounds || status=1
  exit "${status}"
}
trap restore_on_exit EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM

git -C "${AHOI_CHROMIUM_SRC}" apply --check --whitespace=error-all "${chromium_patch_path}"
git -C "${AHOI_CHROMIUM_SRC}" apply --whitespace=error-all "${chromium_patch_path}"
chromium_expected_status=" M ${chromium_target_relative}"
[ "$(git -C "${AHOI_CHROMIUM_SRC}" status --porcelain -- "${chromium_target_relative}")" = "${chromium_expected_status}" ] || \
  ahoi_die "Chromium Rust workaround changed an unexpected path"
preserve_original_mtime "${chromium_backup}" "${chromium_target_path}"
chromium_patched_sha="$(ahoi_sha256 "${chromium_target_path}")"

args="$(<"${args_file}")"

# Inspect the warm output before gn gen replaces its arguments. The public
# and internal release profiles share a directory but not compiler flags.
python3 "${AHOI_REPO_ROOT}/tools/gn_profile_warning.py" "${out_dir}/args.gn" "${args_file}"
ahoi_note "applying ${chromium_id}; ${v8_id} is verified upstream for gn gen and autoninja"
(
  cd "${AHOI_CHROMIUM_SRC}"
  gn_threads=()
  if [ -n "${AHOI_JOBS:-}" ]; then
    gn_threads=("--threads=${AHOI_JOBS}")
  fi
  # macOS bash 3.2 treats an empty array expansion as unbound under `set -u`.
  gn gen "${out_dir}" --args="${args}" ${gn_threads[@]+"${gn_threads[@]}"}
  if [ -n "${AHOI_JOBS:-}" ]; then
    python3 "${AHOI_REPO_ROOT}/tools/run_with_disk_reserve.py" \
      --work-root "${AHOI_WORK_ROOT}" --policy "${AHOI_REPO_ROOT}/config/toolchain.json" \
      --disk-root "${out_dir}" \
      -- autoninja -C "${out_dir}" -k "${ninja_failure_limit}" -j "${AHOI_JOBS}" "${targets[@]}"
  else
    python3 "${AHOI_REPO_ROOT}/tools/run_with_disk_reserve.py" \
      --work-root "${AHOI_WORK_ROOT}" --policy "${AHOI_REPO_ROOT}/config/toolchain.json" \
      --disk-root "${out_dir}" \
      -- autoninja -C "${out_dir}" -k "${ninja_failure_limit}" "${targets[@]}"
  fi
)

restore_workarounds
trap - EXIT HUP INT TERM
mkdir -p "${out_dir}"
python3 - "${receipt}" \
  "${chromium_id}" "${chromium_mode}" "${chromium_commit}" "${chromium_patch_relative}" \
  "${chromium_patch_expected_sha}" "${chromium_target_relative}" \
  "${chromium_original_sha}" "${chromium_patched_sha}" \
  "${v8_id}" "${v8_mode}" "${v8_commit}" "${v8_upstream_fix_commit}" \
  "${v8_upstream_verification}" "${v8_target_relative}" \
  "${v8_target_expected_sha}" <<'PY'
import json
import os
from pathlib import Path
import sys
import tempfile

(
    output,
    chromium_id,
    chromium_mode,
    chromium_commit,
    chromium_patch_path,
    chromium_patch_sha256,
    chromium_target_path,
    chromium_original_sha256,
    chromium_patched_sha256,
    v8_id,
    v8_mode,
    v8_commit,
    v8_upstream_fix_commit,
    v8_upstream_verification,
    v8_target_path,
    v8_target_sha256,
) = sys.argv[1:]
payload = {
    "schemaVersion": 3,
    "phases": ["gn gen", "autoninja"],
    "workarounds": [
        {
            "workaroundId": chromium_id,
            "mode": chromium_mode,
            "dependency": "chromium",
            "upstreamCommit": chromium_commit,
            "upstreamFixCommit": None,
            "patchPath": chromium_patch_path,
            "patchSha256": chromium_patch_sha256,
            "targetPath": chromium_target_path,
            "originalTargetSha256": chromium_original_sha256,
            "patchedTargetSha256": chromium_patched_sha256,
            "restoredByteForByte": True,
            "sourceMtimePreserved": True,
        },
        {
            "workaroundId": v8_id,
            "mode": v8_mode,
            "dependency": "v8",
            "upstreamCommit": v8_commit,
            "upstreamFixCommit": v8_upstream_fix_commit,
            "targetPath": v8_target_path,
            "targetSha256": v8_target_sha256,
            "upstreamVerificationText": v8_upstream_verification,
            "upstreamVerified": True,
        },
    ],
}
destination = Path(output)
fd, temporary = tempfile.mkstemp(prefix=f".{destination.name}.", dir=destination.parent)
try:
    with os.fdopen(fd, "w", encoding="utf-8") as handle:
        json.dump(payload, handle, ensure_ascii=False, indent=2, sort_keys=True)
        handle.write("\n")
        handle.flush()
        os.fsync(handle.fileno())
    os.replace(temporary, destination)
except BaseException:
    try:
        os.unlink(temporary)
    except FileNotFoundError:
        pass
    raise
PY

ahoi_note "restored the temporary Chromium workaround; the V8 fix was verified upstream"
