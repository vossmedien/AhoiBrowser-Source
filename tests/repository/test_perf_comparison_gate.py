"""#63: second regression condition, background load per round, 1,000-tab rows.

Pure functions over synthetic run data; no browser is started.
Run: python3 -m unittest discover tests/repository
"""

import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/perf"))

import background_load  # noqa: E402
import comparison_table as table  # noqa: E402
import many_tabs  # noqa: E402
import perf_stats  # noqa: E402

TOP = """Processes: 400 total
PID    COMMAND          %CPU
1      kernel_task      3.0
2      launchd          0.1
PID    COMMAND          %CPU
4242   mds_stores       41.5
77     WindowServer     12.0
99     top              6.0
5      python3          30.0
"""
IDENTITY = {"path": "/A.app", "binarySha256": "a", "chromiumVersion": "160"}


def run_of(values, rounds=5, many=False, background=None):
    """values[browser][row] = one sample per round, for tab_switch_ms only."""
    items = []
    for index in range(rounds):
        for name, series in values.items():
            items.append({"round": index, "kind": "session", "browser": name, "missing": {},
                          "values": {"tab_switch_ms": series[index]}, "detail": {},
                          "host": {"background": (background or {}).get(name, {})}})
    return {"schemaVersion": 1, "run": "t", "mode": "measurement", "items": items,
            "settings": {"manyTabs": many},
            "browsers": [{"name": n, "app": IDENTITY, "identityAfter": IDENTITY} for n in values]}


class SteadyWorse(unittest.TestCase):
    def rounds(self, values):
        return dict(enumerate(values))

    def test_steady_small_loss_with_overlapping_ranges(self):
        old = [100, 102, 101, 103, 100]
        new = [value + 2 for value in old]  # spread (stdev) of old is 1.3, shift is 2
        self.assertEqual(perf_stats.compare_ranges(new, old), "OVERLAP")
        self.assertTrue(perf_stats.steady_worse(self.rounds(new), self.rounds(old)))

    def test_one_better_round_or_small_shift_is_not_a_finding(self):
        old = [100, 102, 101, 103, 100]
        self.assertFalse(perf_stats.steady_worse(
            self.rounds([105, 107, 106, 100, 105]), self.rounds(old)))
        self.assertFalse(perf_stats.steady_worse(
            self.rounds([value + 1 for value in old]), self.rounds(old)))  # within the spread

    def test_needs_five_common_rounds(self):
        old = [100, 102, 101, 103]
        self.assertFalse(perf_stats.steady_worse(
            self.rounds([value + 50 for value in old]), self.rounds(old)))

    def test_gate_reports_regression_through_the_table(self):
        old = [100, 102, 101, 103, 100]
        result = table.evaluate(run_of({"new": [v + 2 for v in old], "old": old}), "new", "old")
        gate = result["gate"]
        self.assertEqual(gate["rows"]["tab_switch_ms"], "WORSE")
        self.assertEqual(gate["steadyRegressions"], ["tab_switch_ms"])
        self.assertIn("pooled median beyond the spread", table.markdown(result))

    def test_separated_ranges_stay_the_first_condition(self):
        old = [100, 101, 100, 101, 100]
        result = table.evaluate(run_of({"new": [120] * 5, "old": old}), "new", "old")
        self.assertEqual(result["gate"]["regressions"], ["tab_switch_ms"])
        self.assertEqual(result["gate"]["steadyRegressions"], [])


class BackgroundLoad(unittest.TestCase):
    def test_last_sample_without_own_and_top_processes(self):
        rows = background_load.parse_top(TOP, {5})
        self.assertEqual([row["command"] for row in rows], ["mds_stores", "WindowServer", "top"])
        self.assertEqual(rows[0], {"pid": 4242, "command": "mds_stores", "cpuPercent": 41.5})

    def test_describe_names_the_busiest(self):
        load = {"totalPercent": 53.5, "top": background_load.parse_top(TOP, {5})}
        self.assertEqual(background_load.describe(load)[:20], "mds_stores 42 %, Win")
        self.assertEqual(background_load.describe({}), "background load not recorded")

    def test_exit_4_names_the_load(self):
        old = [100, 102, 101, 103]  # one round short: no verdict
        load = {"totalPercent": 41.5, "top": [{"pid": 1, "command": "mds_stores", "cpuPercent": 41.5}]}
        result = table.evaluate(run_of({"new": old, "old": old}, rounds=4,
                                       background={"new": load}), "new", "old")
        self.assertEqual(result["exitCode"], 4)
        self.assertTrue(any("background load: mds_stores 42 %" in p for p in result["problems"]))
        self.assertEqual(result["background"][0]["browser"], "new")
        self.assertIn("## Background load per round", table.markdown(result))


class ManyTabsRows(unittest.TestCase):
    def test_rows_only_when_the_scenario_ran(self):
        self.assertEqual(len(table.rows_of(run_of({"a": [1] * 5}))), 14)
        self.assertEqual(len(table.rows_of(run_of({"a": [1] * 5}, many=True))), 14 + 5)

    def test_scroll_row_is_unsupported_with_a_reason(self):
        self.assertTrue(many_tabs.SCROLL_REASON.startswith(table.UNSUPPORTED))
        self.assertEqual(sum(1 for r in many_tabs.ROWS if r[3] == "tabs"), 5)

    def test_missing_scenario_samples_invalidate_the_run(self):
        result = table.evaluate(run_of({"a": [1] * 5}, many=True))
        self.assertFalse(result["valid"])
        self.assertTrue(any("1,000 tabs" in p for p in result["problems"]))


if __name__ == "__main__":
    unittest.main()
