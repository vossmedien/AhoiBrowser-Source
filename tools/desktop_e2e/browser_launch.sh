# Sourced by journeys. ahoi_launch_browser <log> <args...> starts
# $APP and sets PID to the browser's main process.
# With AHOI_E2E_GUI_LAUNCH=1 the browser starts through LaunchServices
# (`open -n`) in the user's GUI session while the journey itself, and its
# Accessibility driver, stay in the calling (SSH) session. Over SSH a
# directly spawned browser cannot reach the login keychain
# (errSecInteractionNotAllowed: no saved passwords, no encrypted cookies),
# while a journey run as a GUI LaunchAgent loses the Accessibility grant.
# The args must contain --user-data-dir=<dir>; it identifies the process.
ahoi_launch_browser() {
  local log=$1; shift
  # Use Chromium's native fullscreen startup when a desktop Space's Dock
  # occludes the browser. Point-owner and receiver guards remain unchanged.
  if [ "${AHOI_E2E_START_FULLSCREEN:-0}" = 1 ]; then
    set -- --start-fullscreen "$@"
  fi
  if [ "${AHOI_E2E_GUI_LAUNCH:-0}" != 1 ]; then
    "$APP/Contents/MacOS/AhoiBrowser" "$@" >> "$log" 2>&1 &
    PID=$!
    return
  fi
  local profile="" arg
  for arg in "$@"; do
    case $arg in --user-data-dir=*) profile=${arg#--user-data-dir=} ;; esac
  done
  [ -n "$profile" ] || { echo "ahoi_launch_browser: --user-data-dir missing" >&2; PID=; return 1; }
  # Native file logging survives the calling shell. A FIFO with a background
  # reader can block the browser/GPU when that reader ends with the launcher.
  # macOS 27 open appends both streams to this file (including across launches);
  # the bounded lifetime check is recorded in the UIFIX integration handoff.
  case $log in /*) ;; *) log="$PWD/$log" ;; esac
  if [ -e "$log" ] && [ ! -f "$log" ]; then
    echo "ahoi_launch_browser: log must be a regular file" >&2; PID=; return 1
  fi
  : >> "$log" || { PID=; return 1; }
  open -n -a "$APP" --stdout "$log" --stderr "$log" --args "$@" || {
    local launch_status=$?; PID=; return "$launch_status"
  }
  PID=
  local i p
  for i in $(seq 1 60); do
    for p in $(pgrep -f -- "--user-data-dir=$profile"); do
      ps -o command= -p "$p" | grep -q -- '--type=' && continue
      PID=$p; return 0
    done
    sleep 0.5
  done
  echo "ahoi_launch_browser: no browser process for $profile" >&2
  return 1
}
