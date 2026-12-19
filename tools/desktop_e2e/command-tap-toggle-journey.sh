#!/bin/bash
# usage: command-tap-toggle-journey.sh <App.app> <outdir>
# A lone tap of Command+Shift toggles the floating navigation; a hold reveals
# it only while held; lone Command never reveals it; and shortcuts with Command
# or Command+Shift never toggle it. HID modifier events, PID-scoped AX reads of
# the address field, window captures as visible evidence.
# Exits 0 only when every input arrived and every state matches.
# A foreign system alert closes the HID admission, and such a dialog is not ours
# to touch. AHOI_E2E_PID_INPUT=1 then posts the tap events to the PID; the verdict
# names which path ran, because that is no HID proof. `axtool key` sends no
# Command flagsChanged, so the shortcut step proves nothing on that path and
# the verdict leaves it out.
set -u
TAP=hidtap; [ "${AHOI_E2E_PID_INPUT:-0}" = 1 ] && TAP=tap
APP=$1; OUT=$2; S=$(cd "$(dirname "$0")" && pwd); AX=${AHOI_AXTOOL:-/private/tmp/ahoi-axtool}; PORT=9348
[ -x "$AX" ] && [ "$AX" -nt "$S/axtool.swift" ] || xcrun swiftc -O -o "$AX" "$S/axtool.swift" || exit 5
idle_seconds() { ioreg -c IOHIDSystem | awk '/HIDIdleTime/ {print int($NF/1000000000); exit}'; }
if [ "$(idle_seconds)" -lt "${AHOI_E2E_MIN_IDLE:-300}" ]; then
  echo "owner active (idle $(idle_seconds)s); refusing to drive the desktop" >&2; exit 7
fi
if lsof -nP -iTCP:$PORT -sTCP:LISTEN >/dev/null 2>&1; then echo "DevTools port $PORT busy" >&2; exit 6; fi
mkdir -p "$OUT"; P=$(mktemp -d /private/tmp/ahoi-commandtap-profile.XXXXXX)
SITE_PORT=${AHOI_E2E_SITE_PORT:-8795}
mkdir -p "$P-site"; printf '<title>alpha</title><body style="background:#fff">alpha' > "$P-site/alpha.html"
python3 -m http.server "$SITE_PORT" --bind 127.0.0.1 --directory "$P-site" > "$OUT/site.log" 2>&1 &
SITE_PID=$!
. "$S/browser_launch.sh"
trap 'kill $SITE_PID 2>/dev/null; [ -n "${PID:-}" ] && kill -0 $PID 2>/dev/null && kill $PID' EXIT
ahoi_launch_browser "$OUT/browser.log" --user-data-dir="$P" --no-first-run \
  --no-default-browser-check --remote-debugging-port=$PORT \
  --window-position="${AHOI_E2E_WINDOW_POSITION:-40,60}" \
  --window-size="${AHOI_E2E_WINDOW_SIZE:-1100,800}" "http://127.0.0.1:$SITE_PORT/alpha.html"
for i in $(seq 1 60); do curl -s http://127.0.0.1:$PORT/json/version >/dev/null && break; sleep 2; done
sleep 8; "$AX" activate "$PID" >> "$OUT/steps.txt"; "$AX" enable "$PID" >> "$OUT/steps.txt"; sleep 1

field_shown() { AHOI_AX_VALUE_MAX=200 "$AX" dump "$PID" 45 > "$OUT/ax-$1.txt"; grep -c "AXTextField.*127.0.0.1\|AXTextField.*alpha" "$OUT/ax-$1.txt"; }
capture() { screencapture -x -o -l"$("$AX" windowid "$PID")" "$OUT/$1.png" 2>> "$OUT/steps.txt"; }
tap() {
  for attempt in 1 2 3 4 5; do
    "$AX" activate "$PID" > /dev/null; sleep 0.3
    "$AX" "$TAP" "$PID" "${1:-60}" ${2:+"$2"} >> "$OUT/steps.txt" && return 0
    sleep 1
  done
  echo "hidtap gave up" >> "$OUT/steps.txt"; return 1
}
DELIVERED=1

START=$(field_shown start); capture start
# Command alone must never reveal the address bar.
tap 60 cmd || DELIVERED=0; sleep 1; LONE_CMD=$(field_shown lone-cmd); capture lone-cmd
tap || DELIVERED=0; sleep 1; OPENED=$(field_shown opened); capture opened
sleep 4; STAYED=$(field_shown stayed); capture stayed
tap || DELIVERED=0; sleep 1; CLOSED=$(field_shown closed); capture closed
# A press too long to be a tap reveals the surface while held and must not leave
# it pinned open.
tap 2500 & TAP_JOB=$!; sleep 1.6; DURING_HOLD=$(field_shown during-hold); capture during-hold
wait "$TAP_JOB" || DELIVERED=0; sleep 1; AFTER_HOLD=$(field_shown after-hold); capture after-hold
# ⌘L is a shortcut, not a tap. It opens the command bar, whose own field holds
# the URL, so the check runs after Escape closed that bar again.
SHORTCUT=n/a
if [ "$TAP" = hidtap ]; then
  "$AX" activate "$PID" > /dev/null
  "$AX" hidkey "$PID" 37 cmd >> "$OUT/steps.txt" || DELIVERED=0; sleep 1; capture shortcut-bar
  "$AX" hidkey "$PID" 53 >> "$OUT/steps.txt" || DELIVERED=0; sleep 1
  SHORTCUT=$(field_shown shortcut); capture shortcut
fi
RESULT=fail
if [ "$DELIVERED" = 1 ] && [ "$START" = 0 ] && [ "$LONE_CMD" = 0 ] && [ "$OPENED" -ge 1 ] && [ "$STAYED" -ge 1 ] &&
   [ "$CLOSED" = 0 ] && [ "$DURING_HOLD" -ge 1 ] && [ "$AFTER_HOLD" = 0 ] &&
   { [ "$SHORTCUT" = n/a ] || [ "$SHORTCUT" = 0 ]; }; then
  RESULT=pass
fi
echo "result=$RESULT input=$TAP delivered=$DELIVERED start=$START loneCmd=$LONE_CMD opened=$OPENED stayed=$STAYED closed=$CLOSED duringHold=$DURING_HOLD afterHold=$AFTER_HOLD shortcut=$SHORTCUT" | tee "$OUT/verdict.txt"
kill "$PID" 2>/dev/null
[ "$RESULT" = pass ]
