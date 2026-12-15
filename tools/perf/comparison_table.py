"""Evaluation of a comparison run: rows, median and range, gate, table.

Pure functions over the raw data in comparison-run.json; nothing here starts
or inspects a browser. Method: docs/PERFORMANCE_METHODOLOGY.md, "Comparison
run".
"""

from __future__ import annotations

from typing import Optional

import background_load
import many_tabs
import perf_stats

SCHEMA_VERSION = 1
UNSUPPORTED = "unsupported: "
EXIT_OK, EXIT_REGRESSION, EXIT_NO_VERDICT = 0, 3, 4

# (id, label, unit, item kind). Lower is better in every row.
ROWS = (
    ("launch_page_painted_ms", "Launch, empty data directory → page painted", "ms", "launch"),
    ("launch_window_ms", "Launch → window on screen", "ms", "launch"),
    ("launch_restored_painted_ms", "Launch → restored tab painted", "ms", "launch"),
    ("new_tab_painted_ms", "New tab → first paint", "ms", "session"),
    ("tab_switch_ms", "Tab switch → shown", "ms", "session"),
    ("new_window_painted_ms", "New window → first paint", "ms", "session"),
    ("memory_1_tab_mb", "Memory, 1 tab", "MB", "session"),
    ("memory_10_tabs_mb", "Memory, 10 tabs", "MB", "session"),
    ("memory_20_tabs_mb", "Memory, 20 tabs", "MB", "session"),
    ("memory_back_to_1_tab_mb", "Memory, back to 1 tab after 20", "MB", "session"),
    ("idle_cpu_1_tab_percent", "Idle CPU, 1 tab", "%", "session"),
    ("idle_cpu_20_tabs_percent", "Idle CPU, 20 tabs", "%", "session"),
    ("idle_wakeups_1_tab_per_s", "Idle wakeups, 1 tab", "/s", "session"),
    ("idle_wakeups_20_tabs_per_s", "Idle wakeups, 20 tabs", "/s", "session"),
)


def rows_of(run: dict) -> tuple:
    """The 14 rows, plus the 1,000-tab rows when the run included that scenario."""
    return ROWS + (many_tabs.ROWS if run.get("settings", {}).get("manyTabs") else ())


def round_samples(run: dict, row: str, name: str) -> dict:
    """Round number -> sample of the counted items of one browser."""
    return {item["round"]: item["values"][row] for item in run["items"]
            if item["browser"] == name and not item.get("failed")
            and not item.get("ownerInput") and item["values"].get(row) is not None}


def row_samples(run: dict, row: str, name: str) -> list:
    return list(round_samples(run, row, name).values())


def background_note(run: dict, name: str) -> str:
    """The heaviest background load recorded around the items of one browser."""
    loads = [item["host"]["background"] for item in run["items"]
             if item["browser"] == name and "totalPercent" in item.get("host", {}).get("background", {})]
    return background_load.describe(max(loads, key=lambda load: load["totalPercent"])) if loads else ""


def shortfall(run: dict, row: str, kind: str, name: str) -> tuple:
    """(unsupported reason or None, {reason: count}) for the samples a row lacks."""
    reasons: dict = {}
    items = [item for item in run["items"] if item["browser"] == name and item["kind"] == kind]
    for item in items:
        reason = ("item failed (" + item["failed"] + ")" if item.get("failed")
                  else "owner input" if item.get("ownerInput") else item["missing"].get(row))
        if reason:
            reasons[reason] = reasons.get(reason, 0) + 1
    only = next(iter(reasons)) if len(reasons) == 1 else ""
    unsupported = only.startswith(UNSUPPORTED) and reasons[only] == len(items)
    return (only[len(UNSUPPORTED):] if unsupported else None), reasons


def evaluate(run: dict, candidate: Optional[str] = None,
             predecessor: Optional[str] = None) -> dict:
    names = [browser["name"] for browser in run["browsers"]]
    measurement, problems, delivered = run.get("mode") == "measurement", [], True
    if not measurement:
        problems.append("function test, not a measurement")
    for browser in run["browsers"]:
        after = browser.get("identityAfter") or {}
        if any(after.get(key) != browser["app"].get(key)
               for key in ("binarySha256", "chromiumVersion")):
            problems.append(f"{browser['name']}: the app changed during the run")
            delivered = False
    rows = []
    for row, label, unit, kind in rows_of(run):
        cells, samples = {}, {name: row_samples(run, row, name) for name in names}
        for name in names:
            summary = perf_stats.summarize(samples[name])
            cells[name] = {key: summary.get(key) for key in ("n", "median", "min", "max")}
            if summary["n"] >= perf_stats.MIN_SAMPLES:
                continue
            unsupported, reasons = shortfall(run, row, kind, name)
            if unsupported:
                cells[name]["unsupported"] = unsupported
            else:
                # Delivery is about the harness: owner input does not undo it.
                delivered = delivered and any(
                    item["browser"] == name and not item.get("failed")
                    and item["values"].get(row) is not None for item in run["items"])
                why = ", ".join(f"{reason} ×{count}" for reason, count in sorted(reasons.items()))
                note = background_note(run, name)
                problems.append(f"{label}, {name}: {summary['n']} samples (minimum "
                                f"{perf_stats.MIN_SAMPLES})" + (f"; {why}" if why else "")
                                + (f"; background load: {note}" if note else ""))
        measured = [name for name in names if cells[name]["n"] >= perf_stats.MIN_SAMPLES]
        rows.append({
            "id": row, "label": label, "unit": unit, "browsers": cells,
            "best": (min(measured, key=lambda name: cells[name]["median"])
                     if len(measured) > 1 else None),
            # The first browser is the subject of the comparison.
            "subjectWorseThan": [name for name in names[1:] if perf_stats.compare_ranges(
                samples[names[0]], samples[name]) == "WORSE"],
            "samples": samples,
            "rounds": {name: round_samples(run, row, name) for name in names}})
    evaluation = {"schemaVersion": SCHEMA_VERSION, "kind": "ahoi-perf-comparison",
                  "run": run.get("run"), "mode": run.get("mode"),
                  "browsers": [{"name": browser["name"],
                                "version": browser["app"].get("chromiumVersion"),
                                "path": browser["app"].get("path")} for browser in run["browsers"]],
                  "valid": not problems, "problems": problems, "rows": rows, "gate": None,
                  "background": [{"round": item["round"], "browser": item["browser"],
                                  "kind": item["kind"], "background": item["host"]["background"]}
                                 for item in run["items"]
                                 if item.get("host", {}).get("background")]}
    # A function test passes when the harness delivered every row at least
    # once for every browser; it proves the harness, never a result.
    code = EXIT_OK if (not problems if measurement else delivered) else EXIT_NO_VERDICT
    if candidate:
        # A row neither package supports is no change between them; a row only
        # one of them supports stays INSUFFICIENT and blocks the verdict.
        verdicts = {row["id"]: "UNSUPPORTED" if all(
            "unsupported" in row["browsers"][name] for name in (candidate, predecessor))
            else perf_stats.compare_ranges(row["samples"][candidate], row["samples"][predecessor])
            for row in rows}
        # Second condition: worse in every round, and the pooled median is off
        # by more than the predecessor's own spread (catches a steady small loss).
        steady = [row["id"] for row in rows if verdicts[row["id"]] == "OVERLAP"
                  and perf_stats.steady_worse(row["rounds"][candidate], row["rounds"][predecessor])]
        for row in steady:
            verdicts[row] = "WORSE"
        worse = [row for row, verdict in verdicts.items() if verdict == "WORSE"]
        open_rows = [row for row, verdict in verdicts.items() if verdict == "INSUFFICIENT"]
        verdict = ("NO_VERDICT" if problems or open_rows else
                   "REGRESSION" if worse else "PASS")
        evaluation["gate"] = {"candidate": candidate, "predecessor": predecessor,
                              "rows": verdicts, "regressions": worse, "steadyRegressions": steady,
                              "insufficient": open_rows, "verdict": verdict}
        code = {"PASS": EXIT_OK, "REGRESSION": EXIT_REGRESSION}.get(verdict, EXIT_NO_VERDICT)
    evaluation["exitCode"] = code
    return evaluation


def formatted(value: float, unit: str) -> str:
    digits = {"MB": 0, "%": 2, "/s": 1}.get(unit, 0 if value >= 100 else 1)
    return f"{value:.{digits}f}"


def markdown(evaluation: dict) -> str:
    names = [browser["name"] for browser in evaluation["browsers"]]
    labels = {row["id"]: row["label"] for row in evaluation["rows"]}
    lines = [f"# Comparison run {evaluation['run']}", "",
             "Valid measurement: " + ("yes" if evaluation["valid"] else "**no**")]
    lines += [f"- {problem}" for problem in evaluation["problems"]]
    lines += ["", "Median (min–max, n) per row; lower is better; bold is the best median.", "",
              "| Row | " + " | ".join(f"{browser['name']} {browser['version'] or ''}".strip()
                                       for browser in evaluation["browsers"]) + " |",
              "|---|" + "---|" * len(names)]
    for row in evaluation["rows"]:
        cells = []
        for name in names:
            cell = row["browsers"][name]
            if not cell["n"]:
                cells.append("– (" + cell.get("unsupported", "not measured") + ")")
                continue
            unit = row["unit"]
            median = f"{formatted(cell['median'], unit)} {unit}"
            cells.append(("**" + median + "**" if row["best"] == name else median)
                         + f" ({formatted(cell['min'], unit)}–{formatted(cell['max'], unit)},"
                           f" n={cell['n']})")
        lines.append(f"| {row['label']} | " + " | ".join(cells) + " |")
    behind = [row for row in evaluation["rows"] if row["subjectWorseThan"]]
    if len(names) > 1:
        lines += ["", f"## Rows in which {names[0]} is worse with separated ranges", ""]
        lines += [f"- {row['label']}: worse than {', '.join(row['subjectWorseThan'])}"
                  for row in behind] or ["None."]
    gate = evaluation["gate"]
    if gate:
        lines += ["", f"## {gate['candidate']} against its predecessor {gate['predecessor']}", "",
                  f"Verdict: **{gate['verdict']}**"]
        steady = "worse in every round, pooled median beyond the spread"
        lines += [f"- regression ({steady if row in gate['steadyRegressions'] else 'ranges separated'})"
                  f": {labels[row]}" for row in gate["regressions"]]
        lines += [f"- too few samples: {labels[row]}" for row in gate["insufficient"]]
    lines += background_table(evaluation)
    return "\n".join(lines) + "\n"


def background_table(evaluation: dict) -> list:
    """Per round and browser, what else used the CPU around the item."""
    rows = [f"| {item['round'] + 1} | {item['browser']} | {item['kind']} | "
            f"{background_load.describe(item['background'])} |"
            for item in evaluation.get("background", [])]
    return (["", "## Background load per round", "",
             "| Round | Browser | Item | Busiest other processes |", "|---|---|---|---|"] + rows
            if rows else [])
