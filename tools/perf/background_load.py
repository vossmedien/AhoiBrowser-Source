"""Background load of the host, recorded per item of a comparison run (#63).

A run that ends with exit 4 (too few undisturbed samples) must say what else
was using the Mac. `sample` reads one second of `top` and returns the busiest
processes by CPU share, without this harness and its own children.
"""

from __future__ import annotations

import os
import subprocess

TOP_COUNT = 5
MIN_PERCENT = 1.0  # below this a process is not background load, only noise


def parse_top(text: str, exclude: set) -> list:
    """Rows of the last `top` sample as [{pid, command, cpuPercent}], busiest first."""
    last = text.rsplit("PID", 1)[-1]
    rows = []
    for line in last.splitlines()[1:]:
        parts = line.rsplit(None, 1)
        head = parts[0].split(None, 1) if len(parts) == 2 else []
        if len(head) != 2 or not head[0].isdigit():
            continue
        try:
            percent = float(parts[1].replace(",", "."))
        except ValueError:
            continue
        if int(head[0]) not in exclude and percent >= MIN_PERCENT:
            rows.append({"pid": int(head[0]), "command": head[1].strip(), "cpuPercent": percent})
    return sorted(rows, key=lambda row: -row["cpuPercent"])


def sample(exclude: set = frozenset()) -> dict:
    """{'totalPercent', 'top': [...]} or {'unavailable': reason}."""
    skip = {os.getpid(), os.getppid(), *exclude}
    try:
        text = subprocess.run(
            ["/usr/bin/top", "-l", "2", "-s", "1", "-n", str(TOP_COUNT + 8), "-o", "cpu",
             "-stats", "pid,command,cpu"], capture_output=True, text=True, timeout=20).stdout
    except (OSError, subprocess.SubprocessError):
        return {"unavailable": "top failed"}
    rows = [row for row in parse_top(text, skip) if row["command"] != "top"]
    return {"totalPercent": round(sum(row["cpuPercent"] for row in rows), 1),
            "top": rows[:TOP_COUNT]}


def describe(load: dict) -> str:
    if not load or "unavailable" in load:
        return "background load not recorded"
    if not load["top"]:
        return "no background load"
    return ", ".join(f"{row['command']} {row['cpuPercent']:.0f} %" for row in load["top"][:3])
