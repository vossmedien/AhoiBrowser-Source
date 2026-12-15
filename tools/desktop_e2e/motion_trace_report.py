#!/usr/bin/env python3
"""Summarise an --ahoi-motion-trace file per transition run (#121 M0).

Two line kinds exist (overlay/chromium/src/ahoi/browser/ui/motion/motion_trace.cc):
  progress   t_us=<n> transition=<name> token=<quick|normal|emphasized> planned_us=<n>
             progress=<0..1>
  throughput transition=<name> token=<t> planned_us=<n> start_us=<n> end_us=<n>
             expected_frames=<n> delivered_frames=<n> longest_gap_us=<n>
Opening and closing are separate transitions. planned_us is the duration the
running animation was configured with. It must be the one the specification
gives its token, read from motion_tokens.h: the full one, for "-close" the exit
share, except for the transitions in FULL_LENGTH_EXITS. The measured duration
is then judged against it. A line without planned_us comes from an older build
and fails. Record with Reduce Motion off; it replaces the token durations.
Modal overlays, the navigation row and the sidebar write throughput lines
(compositor-delivered frames). The sidebar also writes progress lines: those
are animation callbacks, so the gaps below bound the real frame gaps from below
and say nothing about dropped compositor frames. The verdict marks which kind
it saw.

usage: motion_trace_report.py <trace> [--vsync-ms 16.667] [--json]
Exit 0 when every run meets the M0 budget, 1 otherwise, 2 on unreadable input.
"""
import argparse
import json
import pathlib
import re
import statistics
import sys

RUN_BREAK_US = 500_000  # a pause this long starts a new run of the same transition
MIN_DELIVERED = 0.95
MAX_GAP_VSYNC = 2.0
DURATION_TOLERANCE = 0.10
TOKENS_HEADER = (pathlib.Path(__file__).resolve().parents[2]
                 / "overlay/chromium/src/ahoi/browser/ui/motion/motion_tokens.h")
# Exits that deliberately take as long as their entry.
FULL_LENGTH_EXITS = {
    # User decision, #123: the address bar glides in and out over 180-220 ms
    # (visual_style.h, kNavigationSurfaceHideDuration).
    "navigation-surface-close",
}
FIELD = re.compile(r"(\w+)=(\S+)")


def load_spec(header=TOKENS_HEADER):
    """Token durations in ms and the exit share, from their one definition."""
    text = header.read_text(encoding="utf-8")
    tokens = {name.lower(): int(ms) for name, ms in re.findall(
        r"TimeDelta k(Quick|Normal|Emphasized) = base::Milliseconds\((\d+)\);", text)}
    share = re.search(r"Direction::kExit \? duration \* (\d+) / (\d+) : duration", text)
    if len(tokens) != 3 or not share:
        raise ValueError(f"no token durations in {header}")
    return tokens, int(share[1]) / int(share[2])


def spec_ms(transition, token, spec):
    tokens, exit_share = spec
    shortened = transition.endswith("-close") and transition not in FULL_LENGTH_EXITS
    return tokens[token] * (exit_share if shortened else 1) if token in tokens else None


def parse(lines):
    for line in lines:
        fields = dict(FIELD.findall(line))
        if "transition" in fields and "token" in fields:
            yield fields


def runs(records):
    """Group records into per-transition runs."""
    open_runs = {}
    done = []
    for rec in records:
        name = rec["transition"]
        if "t_us" in rec:
            t = int(rec["t_us"])
            run = open_runs.get(name)
            if run is None or t - run["points"][-1][0] > RUN_BREAK_US:
                if run is not None:
                    done.append(run)
                run = open_runs[name] = {"kind": "progress", "transition": name,
                                         "token": rec["token"], "points": [],
                                         "planned_us": rec.get("planned_us")}
            run["points"].append((t, float(rec["progress"])))
        else:
            done.append({"kind": "throughput", "transition": name, "token": rec["token"],
                         "planned_us": rec.get("planned_us"),
                         "start_us": int(rec["start_us"]), "end_us": int(rec["end_us"]),
                         "expected": int(rec["expected_frames"]),
                         "delivered": int(rec["delivered_frames"]),
                         "longest_gap_us": int(rec["longest_gap_us"])})
    done.extend(open_runs.values())
    return done


def judge(run, vsync_ms, spec):
    planned_ms = int(run["planned_us"]) / 1000.0 if run["planned_us"] else None
    if run["kind"] == "throughput":
        duration_ms = (run["end_us"] - run["start_us"]) / 1000.0
        gap_ms = run["longest_gap_us"] / 1000.0
        delivered = run["delivered"] / run["expected"] if run["expected"] > 0 else None
        frame_ms = duration_ms / run["expected"] if run["expected"] > 0 else 0.0
    else:
        pts = run["points"]
        duration_ms = (pts[-1][0] - pts[0][0]) / 1000.0
        gaps = [b[0] - a[0] for a, b in zip(pts, pts[1:])]
        gap_ms = max(gaps, default=0) / 1000.0
        frame_ms = statistics.median(gaps) / 1000.0 if gaps else 0.0
        delivered = None  # callbacks only: no compositor frame count
    # An animation ends on the first frame after its planned time. That rounding
    # is at most one frame of the rate this run really had, never more than one
    # of the display, and only ever makes it longer.
    frame_ms = min(frame_ms, vsync_ms)
    problems = []
    if run["kind"] == "throughput":
        if delivered is None:
            problems.append("no expected compositor frames, delivery unmeasurable")
        elif not 0 <= run["delivered"] <= run["expected"]:
            problems.append("invalid compositor frame counts")
    if delivered is not None and delivered < MIN_DELIVERED:
        problems.append(f"delivered {delivered:.0%} < {MIN_DELIVERED:.0%}")
    if gap_ms > MAX_GAP_VSYNC * vsync_ms:
        problems.append(f"longest gap {gap_ms:.1f} ms > {MAX_GAP_VSYNC:g} vsync")
    if planned_ms is None:
        problems.append("no planned_us, duration not judged (older build)")
    else:
        expected_ms = spec_ms(run["transition"], run["token"], spec)
        if planned_ms != expected_ms:
            problems.append(f"planned {planned_ms:g} ms, specified {expected_ms} ms")
        tolerance_ms = DURATION_TOLERANCE * planned_ms
        if not -tolerance_ms <= duration_ms - planned_ms <= tolerance_ms + frame_ms:
            problems.append(f"duration {duration_ms:.0f} ms outside {planned_ms:.0f} ms "
                            f"+-10% and one frame ({frame_ms:.1f} ms)")
    return {"transition": run["transition"], "token": run["token"], "kind": run["kind"],
            "planned_ms": planned_ms,
            "duration_ms": round(duration_ms, 1), "frame_ms": round(frame_ms, 1),
            "longest_gap_ms": round(gap_ms, 1),
            "delivered": None if delivered is None else round(delivered, 3),
            "ok": not problems, "problems": problems}


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("--vsync-ms", type=float, default=1000.0 / 60.0)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    try:
        spec = load_spec()
        with open(args.trace, encoding="utf-8") as f:
            results = [judge(r, args.vsync_ms, spec) for r in runs(parse(f))]
    except (OSError, ValueError) as exc:
        print(f"unreadable: {exc}", file=sys.stderr)
        return 2
    if not results:
        print("no transition lines in the trace", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(results, indent=1))
    else:
        for r in results:
            if r["kind"] == "progress":
                frames = "callbacks only"
            elif r["delivered"] is None:
                frames = "delivery unavailable"
            else:
                frames = f"delivered {r['delivered']:.0%}"
            print(f"{'ok  ' if r['ok'] else 'FAIL'} {r['transition']:<22} {r['token']:<10} "
                  f"{r['duration_ms']:>6.1f} ms  gap {r['longest_gap_ms']:>5.1f} ms  {frames}"
                  + ("  " + "; ".join(r["problems"]) if r["problems"] else ""))
    return 0 if all(r["ok"] for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
