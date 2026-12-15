#!/bin/bash

# Self-test for the Chromium build-host guard (vossmedien/AhoiBrowser#49).
# The host name is faked through a `scutil` shim on PATH, so the test runs on
# either Mac and never starts gn, ninja, hooks or a Sparkle download.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
GUARD_VARIABLE="AHOI_CHROMIUM_BUILD_HOST_EXCEPTION"
REFUSAL="refusing to start a Chromium build"

failures=0
fail() {
  echo "FAIL: $*" >&2
  failures=$((failures + 1))
}

scenario() {
  echo "=== $*"
}

# A PATH shim that answers like scutil on one chosen machine.
make_shim_dir() {
  local directory="$1"
  mkdir -p "${directory}"
  cat > "${directory}/scutil" <<'SHIM'
#!/bin/bash
if [ "$#" = 2 ] && [ "$1" = --get ] && [ "$2" = LocalHostName ] && \
   [ -n "${AHOI_TEST_LOCAL_HOSTNAME:-}" ]; then
  printf '%s\n' "${AHOI_TEST_LOCAL_HOSTNAME}"
  exit 0
fi
printf 'scutil shim: unset AHOI_TEST_LOCAL_HOSTNAME\n' >&2
exit 1
SHIM
  chmod +x "${directory}/scutil"
}

run_guard() {
  local shim_dir="$1"
  local host="$2"
  local exception="$3"
  local work_root="$4"
  PATH="${shim_dir}:${PATH}" \
    AHOI_TEST_LOCAL_HOSTNAME="${host}" \
    AHOI_WORK_ROOT="${work_root}" \
    AHOI_CHROMIUM_BUILD_HOST_EXCEPTION="${exception}" \
    bash "${SCRIPT_DIR}/build-ahoi.sh" dev
}

temporary="$(mktemp -d "${TMPDIR:-/tmp}/ahoi-build-host-guard.XXXXXX")"
trap 'rm -rf "${temporary}"' EXIT
shim_dir="${temporary}/bin"
work_root="${temporary}/work"
mkdir -p "${work_root}"
make_shim_dir "${shim_dir}"

scenario "allowed host passes without a note"
if output="$(run_guard "${shim_dir}" build-host "" "${work_root}" 2>&1)"; then
  status=0
else
  status=$?
fi
case "${output}" in
  *"${REFUSAL}"*) fail "allowed host was refused" ;;
esac
case "${output}" in
  *"one-off Chromium build host exception"*) fail "allowed host logged an exception" ;;
esac
[ "${status}" -ne 0 ] || fail "allowed host reached a full build instead of an earlier precondition"
echo "next gate after the guard: $(printf '%s\n' "${output}" | grep -m1 '^error:' || echo none)"

scenario "foreign host is refused before any build step"
if output="$(run_guard "${shim_dir}" Vossmedien "" "${work_root}" 2>&1)"; then
  status=0
  fail "foreign host was not refused"
else
  status=$?
fi
[ "${status}" -ne 0 ] || true
case "${output}" in
  *"${REFUSAL}"*) ;;
  *) fail "refusal message is missing" ;;
esac
for expected in "'Vossmedien'" "2026-11-04" build-host.local "${GUARD_VARIABLE}"; do
  case "${output}" in
    *"${expected}"*) ;;
    *) fail "refusal message does not name ${expected}" ;;
  esac
done
[ ! -e "${work_root}/chromium" ] || fail "refused run created the Chromium work tree"
[ -z "$(find "${work_root}" -name out -maxdepth 4 -print -quit)" ] || \
  fail "refused run created an out directory"

scenario "a malformed exception stays refused"
for exception in "Board-5 Sonderfall" "2026-11-09" "2026-11-09 " "2026-02-31 Board-5" ""; do
  if output="$(run_guard "${shim_dir}" Vossmedien "${exception}" "${work_root}" 2>&1)"; then
    status=0
    fail "malformed exception accepted: '${exception}'"
  else
    status=$?
  fi
  [ "${status}" -ne 0 ] || true
  case "${output}" in
    *"${REFUSAL}"*|*"${GUARD_VARIABLE}"*) ;;
    *) fail "malformed exception '${exception}' produced an unclear message" ;;
  esac
done

scenario "a dated exception passes the guard once and is logged"
if output="$(run_guard "${shim_dir}" Vossmedien "2026-11-09 Board 5 candidate" "${work_root}" 2>&1)"; then
  status=0
else
  status=$?
fi
case "${output}" in
  *"${REFUSAL}"*) fail "dated exception was still refused" ;;
esac
case "${output}" in
  *"one-off Chromium build host exception on Vossmedien: 2026-11-09 Board 5 candidate"*) ;;
  *) fail "dated exception was not logged with host, date and reason" ;;
esac
case "${output}" in
  *"run-chromium-hooks"*) fail "exception run reached the Chromium hooks" ;;
esac
echo "next gate after the exception: $(printf '%s\n' "${output}" | grep -m1 '^error:' || echo none)"

scenario "an undetectable host fails closed"
if output="$(PATH="${shim_dir}:${PATH}" AHOI_WORK_ROOT="${work_root}" \
  bash -c 'source "$1"; ahoi_require_chromium_build_host' guard-test \
  "${SCRIPT_DIR}/lib/common.sh" 2>&1)"; then
  fail "missing host name was accepted"
else
  :
fi
case "${output}" in
  *"could not determine the local host name"*) ;;
  *) fail "missing host name produced an unclear message: ${output}" ;;
esac

scenario "release arguments cannot repurpose the live incremental development output"
for name in AhoiDev ahoidev; do
  cache="${work_root}/chromium/src/out/${name}"
  mkdir -p "${cache}"
  printf 'retained\n' > "${cache}/.ninja_log"
  if output="$(PATH="${shim_dir}:${PATH}" AHOI_TEST_LOCAL_HOSTNAME=build-host \
    AHOI_WORK_ROOT="${work_root}" AHOI_CHROMIUM_OUT_ROOT="$(cd "${cache}/.." && pwd -P)" \
    bash "${SCRIPT_DIR}/build-chromium-with-dependency-workarounds.sh" \
      "$(cd "${cache}" && pwd -P)" "${SCRIPT_DIR}/../config/build/ahoi-release.gn" chrome 2>&1)"; then
    fail "release allowed to replace development output"
  fi
  case "${output}" in
    *"AhoiDev is reserved for ahoi-dev.gn"*) ;;
    *) fail "unexpected output protection result: ${output}" ;;
  esac
  [ "$(cat "${cache}/.ninja_log")" = retained ] || fail "build history changed"
done

scenario "every gn/ninja entry point calls the guard first"
for entry in build-ahoi.sh build-upstream.sh build-chromium-with-dependency-workarounds.sh; do
  file="${SCRIPT_DIR}/${entry}"
  grep -q 'ahoi_require_chromium_build_host' "${file}" || \
    fail "${entry} does not call ahoi_require_chromium_build_host"
  guard_line="$(grep -n 'ahoi_require_chromium_build_host' "${file}" | head -1 | cut -d: -f1 || true)"
  for step in ahoi_require_build_free_space check-host.sh fetch-sparkle.sh \
    fetch-ubo.sh run-chromium-hooks.sh ahoi_enable_depot_tools 'gn gen' autoninja; do
    step_line="$(grep -n -- "${step}" "${file}" | head -1 | cut -d: -f1 || true)"
    if [ -z "${step_line}" ]; then
      continue
    fi
    [ "${guard_line}" -lt "${step_line}" ] || \
      fail "${entry}: guard (${guard_line}) must run before ${step} (${step_line})"
  done
done

if [ "${failures}" -ne 0 ]; then
  echo "${failures} check(s) failed" >&2
  exit 1
fi
echo "build-host guard self-test passed"
