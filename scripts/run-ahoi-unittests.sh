#!/bin/bash
# Runs the Ahoi unit test targets of the standard integration test run
# (config/build/ahoi-integration-unittests.txt, issue #88) from a built output
# directory. Every target runs, a missing binary counts as a failure, and the
# exit status is non-zero when any target failed.
#
# Usage: scripts/run-ahoi-unittests.sh <out-dir> [target ...]

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
# The output directory lies outside the source tree, so test data needs its root.
# shellcheck source=scripts/lib/common.sh
source "${SCRIPT_DIR}/lib/common.sh"
export AHOI_TEST_SOURCE_ROOT="${AHOI_TEST_SOURCE_ROOT:-${AHOI_CHROMIUM_SRC}}"

if [ "$#" -lt 1 ] || [ ! -d "$1" ]; then
  echo "usage: $0 <out-dir> [target ...]" >&2
  exit 2
fi
out_dir="$1"
shift
if [ "$#" -gt 0 ]; then
  targets=("$@")
else
  targets=()
  while IFS= read -r line; do
    case "${line}" in
      ''|'#'*) ;;
      *) targets+=("${line}") ;;
    esac
  done < "${REPO_ROOT}/config/build/ahoi-integration-unittests.txt"
fi

failed=()
for target in "${targets[@]}"; do
  binary="${out_dir}/${target}"
  if [ ! -x "${binary}" ]; then
    echo "MISSING ${target}"
    failed+=("${target}")
    continue
  fi
  if "${binary}" --test-launcher-jobs=4 >"${out_dir}/${target}.log" 2>&1; then
    echo "PASS ${target}: $(grep -E 'tests? completed|tests? ran|SUCCESS|Tests took' \
      "${out_dir}/${target}.log" | tail -1)"
  else
    echo "FAIL ${target}: see ${out_dir}/${target}.log"
    failed+=("${target}")
  fi
done

echo "${#targets[@]} targets, ${#failed[@]} failed${failed[*]:+: ${failed[*]}}"
[ "${#failed[@]}" -eq 0 ]
