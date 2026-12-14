# Argument and bundle setup for profile-adoption-smoke.sh.
#
# Kept separate from the embedded browser driver so the executable roll gate
# remains small enough to audit as an entry point.

DEFAULT_PREDECESSOR="/Applications/AhoiBrowser.app"

usage() {
  cat <<'EOF'
Usage: ./scripts/profile-adoption-smoke.sh --candidate <AhoiBrowser.app>
         [--predecessor <AhoiBrowser.app>] [--output <dir>]
         [--candidate-test-item <suffix>]

Creates a profile with the predecessor (default: /Applications/AhoiBrowser.app,
the last installed build) in an isolated home, then opens that profile with the
candidate and requires the tab, the cookie, the saved password and the enabled
extension. --candidate-test-item gives the candidate a different test keychain
item (counter-check: must end with "Cookies nicht lesbar" and exit 1).

Exit 0: all four adopted. 1: the candidate did not adopt the profile (reason
printed). 2: precondition, isolation, predecessor or gate failure, or an
interrupted run; nothing was judged. 3: incomplete, a step was skipped (e.g. a
build without patch 0117); never counts as passed.
EOF
}

# Prints the executable path of a bundle, or fails with exit 2.
bundle_executable() {
  local app="$1" plist name
  plist="${app}/Contents/Info.plist"
  [ -f "${plist}" ] || { echo "error: no app bundle at ${app}" >&2; return 2; }
  name="$(/usr/libexec/PlistBuddy -c "Print :CFBundleExecutable" "${plist}" 2>/dev/null || true)"
  [ -n "${name}" ] && [ -x "${app}/Contents/MacOS/${name}" ] ||
    { echo "error: ${app} has no executable" >&2; return 2; }
  printf '%s\n' "${app}/Contents/MacOS/${name}"
}

# 1 when the build carries the test keychain switch of patch 0117.
has_test_item_switch() {
  if LC_ALL=C grep -r -l -a -F -q 'ahoi-safe-storage-test-item' "$1/Contents/Frameworks" 2>/dev/null; then
    echo 1
  else
    echo 0
  fi
}

prepare_profile_adoption_smoke() {
  predecessor="${DEFAULT_PREDECESSOR}"
  candidate=""
  output=""
  candidate_item=""
  while [ "$#" -gt 0 ]; do
    case "$1" in
      -h|--help) usage; exit 0 ;;
      --candidate|--predecessor|--output|--candidate-test-item)
        [ "$#" -ge 2 ] || { echo "error: $1 needs a value" >&2; exit 2; }
        case "$1" in
          --candidate) candidate="$2" ;;
          --predecessor) predecessor="$2" ;;
          --output) output="$2" ;;
          --candidate-test-item) candidate_item="$2" ;;
        esac
        shift 2
        ;;
      *) echo "error: unsupported argument: $1" >&2; usage >&2; exit 2 ;;
    esac
  done
  [ -n "${candidate}" ] || { usage >&2; echo "error: --candidate is required" >&2; exit 2; }
  if [ -n "${candidate_item}" ] && ! [[ "${candidate_item}" =~ ^[A-Za-z0-9-]{1,32}$ ]]; then
    echo "error: --candidate-test-item must match [A-Za-z0-9-]{1,32}" >&2; exit 2
  fi
  [ "$(id -u)" != 0 ] || { echo "error: refusing to run as root" >&2; exit 2; }
  [ "$(uname -s)" = Darwin ] || { echo "error: macOS only" >&2; exit 2; }

  pred_exe="$(bundle_executable "${predecessor}")" || exit 2
  cand_exe="$(bundle_executable "${candidate}")" || exit 2
  stamp="$(date -u +%Y%m%dT%H%M%SZ)"
  [ -n "${output}" ] || output="${AHOI_REPO_ROOT}/artifacts/e2e/profile-adoption/${stamp}"
  mkdir -p "${output}"
  output="$(cd "${output}" && pwd)"
  run_dir="$(mktemp -d "${TMPDIR:-/tmp}/ahoi-profile-adoption.XXXXXX")"
  run_dir="$(cd "${run_dir}" && pwd -P)"

  ahoi_note "predecessor: ${predecessor}"
  ahoi_note "candidate:   ${candidate}"
  ahoi_note "throwaway home (kept): ${run_dir}/home"
}
