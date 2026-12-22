#!/bin/bash
# usage: ambient-motion-cpu-journey.sh <App.app> <outdir>
# #120 / #94: CPU of the sail scene in the empty window per "Bewegung des
# Hintergrunds" level, against the still picture (Aus). Per level a fresh
# profile with the level preset, the last tab closed so the scene shows, SETTLE (default 120 s)
# settle, then RUNS (default 3) windows of WINDOW (default 30) seconds. CPU is
# the browser's process tree plus WindowServer, in percent of one core.
# Verdict, not a matrix: Ausgewogen minus Aus must stay <= 5 points (#120) and
# Ausgewogen alone <= 5 % of a core (#94). Voll and Ruhig are reported only.
# Limits: reduced motion and low power mode must be off (they pin the still
# picture); the host must be quiet (no build, owner idle), light appearance.
# Exit 0 pass, 1 over budget, 5-7 setup (as the other journeys).
set -u; export LC_ALL=C
APP=$1; OUT=$2; PORT=${AHOI_E2E_CDP_PORT:-9351}; RUNS=${RUNS:-3}; WINDOW=${WINDOW:-30}
# Settle: the start tail (restore, first component and sync work) lasts ~90 s and
# shows at every level incl. Aus (15-18 % in the first 30 s window on 160, 15 Dec
# 2026); it is not the scene. Measure only after it.
SETTLE=${SETTLE:-120}
S=$(cd "$(dirname "$0")" && pwd); . "$S/browser_launch.sh"
idle_seconds() { ioreg -c IOHIDSystem | awk '/HIDIdleTime/ {print int($NF/1000000000); exit}'; }
[ "$(idle_seconds)" -ge "${AHOI_E2E_MIN_IDLE:-300}" ] || { echo "owner active; refusing" >&2; exit 7; }
lsof -nP -iTCP:$PORT -sTCP:LISTEN >/dev/null 2>&1 && { echo "DevTools port $PORT busy" >&2; exit 6; }
[ "$(defaults read com.apple.universalaccess reduceMotion 2>/dev/null || echo 0)" = 0 ] \
  || { echo "reduce motion is on: still picture for every level" >&2; exit 5; }
[ "$(pmset -g | awk '/lowpowermode/ {print $2}')" != 1 ] || { echo "low power mode on" >&2; exit 5; }
mkdir -p "$OUT"
# Cumulative CPU seconds of a process list (ps time is [h:]m:ss.cc).
tree_pids() { local p=$1; echo "$p"; for c in $(pgrep -P "$p"); do tree_pids "$c"; done; }
sample_cpu() {
  local ids server front
  front=$(lsappinfo info "$(lsappinfo front)" | awk '/^ *pid = /{print $3; exit}')
  [ "$front" = "$PID" ] || { echo "scene not foreground" >&2; return 1; }
  kill -0 "$PID" 2>/dev/null || return 1
  server=$(pgrep -x WindowServer) || return 1
  ids=$( (tree_pids "$PID"; echo "$server") | sort -nu | paste -sd, -)
  # A helper can exit between enumeration and ps. Reject incomplete snapshots.
  ps -o time= -p "$ids" 2>/dev/null | awk -v ids="$ids" -F: '
    NF < 2 || NF > 3 || /[^0-9:. ]/ {bad=1}
    {s=0; for(i=1;i<=NF;i++) s=s*60+$i; t+=s}
    END{if(bad || NR!=split(ids,p,",") || !NR) exit 1; printf "%s %.2f",ids,t}'
}
window_cpu() {
  # Never subtract totals for different process sets. A vanished process
  # would otherwise subtract all its prior CPU time from this window.
  LC_ALL=C awk -v w="$WINDOW" -v start="$1" -v end="$2" 'BEGIN{
    if(split(start,a)!=2 || split(end,b)!=2 || a[1]!=b[1] ||
       b[2]+0<a[2]+0 || w<=0) exit 1
    printf "%.1f",100*(b[2]-a[2])/w
  }'
}
measure() { # <level 0..3> -> prints "<label> <cpu% run1> ..." into $OUT/cpu.txt
  local level=$1 P; P=$(mktemp -d /private/tmp/ahoi-ambient-profile.XXXXXX) || return 1
  mkdir -p "$P/Default"
  # Chromium 160 BrowserColorScheme::kLight. Keep the system setting intact.
  printf '{"browser":{"theme":{"color_scheme2":1}},"ahoi":{"appearance":{"background_motion":%s}}}' "$level" > "$P/Default/Preferences"
  ahoi_launch_browser "$OUT/browser-$level.log" --user-data-dir="$P" --no-first-run \
    --no-default-browser-check --remote-debugging-port=$PORT about:blank || return 1
  for i in $(seq 1 60); do curl -s http://127.0.0.1:$PORT/json/version >/dev/null && break; sleep 1; done
  curl -s http://127.0.0.1:$PORT/json | python3 -c 'import json,sys;[print(t["id"]) for t in json.load(sys.stdin) if t["type"]=="page"]' \
    | while read -r id; do curl -s "http://127.0.0.1:$PORT/json/close/$id" >/dev/null; done
  sleep "$SETTLE"
  local line="level$level" a b value valid=1
  for r in $(seq 1 "$RUNS"); do
    # The scene pauses when covered. An open page measures a different surface.
    curl -fsS --max-time 3 "http://127.0.0.1:$PORT/json" | python3 -c '
import json,sys
tabs = json.load(sys.stdin)
sys.exit(not isinstance(tabs, list) or any(t["type"]=="page" for t in tabs))' || { valid=0; break; }
    a=$(sample_cpu) || { valid=0; break; }
    sleep "$WINDOW" || { valid=0; break; }
    b=$(sample_cpu) || { valid=0; break; }
    value=$(window_cpu "$a" "$b") || { valid=0; break; }
    line="$line $value"
  done
  if ps -ww -p "$PID" -o command= | grep -Fq -- "--user-data-dir=$P"; then
    kill "$PID" 2>/dev/null
    wait "$PID" 2>/dev/null
  fi
  sleep 3
  if pgrep -f -- "--user-data-dir=$P" >/dev/null; then
    echo "test profile still in use, retained: $P" >&2
    return 1
  fi
  rm -rf "$P"
  [ "$valid" = 1 ] || { echo "invalid CPU sample at level $level window $r" >&2; return 1; }
  echo "$line" >> "$OUT/cpu.txt"
}
: > "$OUT/cpu.txt"
for level in 0 2 1 3; do measure "$level" || exit 5; done   # Aus, Ausgewogen, Ruhig, Voll
cat "$OUT/cpu.txt"
python3 - "$OUT/cpu.txt" <<'PY'
import sys
rows = {l.split()[0]: [float(x) for x in l.split()[1:]] for l in open(sys.argv[1])}
mean = lambda k: sum(rows[k]) / len(rows[k])
extra = mean("level2") - mean("level0")
ok = extra <= 5.0 and mean("level2") <= 5.0
print("#120 incremental:", "PASS" if extra <= 5.0 else "FAIL")
print("#94 absolute:", "PASS" if mean("level2") <= 5.0 else "FAIL")
print(f"Ausgewogen {mean('level2'):.1f} %, Aus {mean('level0'):.1f} %, extra {extra:.1f} points -> {'PASS' if ok else 'FAIL'}")
sys.exit(0 if ok else 1)
PY
