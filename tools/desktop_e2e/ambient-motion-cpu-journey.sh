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
cpu_seconds() { ps -o time= -p "$1" 2>/dev/null | awk -F'[:]' '{s=0; for(i=1;i<=NF;i++) s=s*60+$i; t+=s} END{printf "%.2f", t}'; }
tree_pids() { local p=$1; echo "$p"; for c in $(pgrep -P "$p"); do tree_pids "$c"; done; }
total_cpu() { local ids; ids=$( (tree_pids "$1"; pgrep -x WindowServer) | paste -sd, -); cpu_seconds "$ids"; }
measure() { # <level 0..3> -> prints "<label> <cpu% run1> ..." into $OUT/cpu.txt
  local level=$1 P; P=$(mktemp -d /private/tmp/ahoi-ambient-profile.XXXXXX)
  mkdir -p "$P/Default"
  printf '{"ahoi":{"appearance":{"background_motion":%s}}}' "$level" > "$P/Default/Preferences"
  ahoi_launch_browser "$OUT/browser-$level.log" --user-data-dir="$P" --no-first-run \
    --no-default-browser-check --remote-debugging-port=$PORT about:blank || return 1
  for i in $(seq 1 60); do curl -s http://127.0.0.1:$PORT/json/version >/dev/null && break; sleep 1; done
  curl -s http://127.0.0.1:$PORT/json | python3 -c 'import json,sys;[print(t["id"]) for t in json.load(sys.stdin) if t["type"]=="page"]' \
    | while read -r id; do curl -s "http://127.0.0.1:$PORT/json/close/$id" >/dev/null; done
  sleep "$SETTLE"
  local line="level$level" a b
  for r in $(seq 1 "$RUNS"); do
    a=$(total_cpu "$PID"); sleep "$WINDOW"; b=$(total_cpu "$PID")
    line="$line $(awk -v a="$a" -v b="$b" -v w="$WINDOW" 'BEGIN{printf "%.1f", 100*(b-a)/w}')"
  done
  echo "$line" >> "$OUT/cpu.txt"
  kill "$PID" 2>/dev/null; wait "$PID" 2>/dev/null; rm -rf "$P"; sleep 3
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
print(f"Ausgewogen {mean('level2'):.1f} %, Aus {mean('level0'):.1f} %, extra {extra:.1f} points -> {'PASS' if ok else 'FAIL'}")
sys.exit(0 if ok else 1)
PY
