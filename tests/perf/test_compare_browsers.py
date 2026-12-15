"""Self-test of the comparison run; it starts no browser.

Covers the statistics, the range comparison, both gate outcomes with their
exit codes through the real command line, and the run loop with stand-in
items. Run: python3 -m unittest discover -s tests/perf
"""

import json
import pathlib
import plistlib
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/perf"))

import compare_browsers as cb  # noqa: E402
import comparison_table as table  # noqa: E402
import perf_stats  # noqa: E402
import run_desktop_perf as runner  # noqa: E402
import runtime_guard  # noqa: E402

COMMAND = [sys.executable, str(ROOT / "tools/perf/compare_browsers.py")]
KINDS = {row: kind for row, _, _, kind in table.ROWS}


def identity(name):
    return {"path": f"/Apps/{name}.app", "binarySha256": name * 8, "chromiumVersion": "156.0.1"}


def synthetic_run(values, rounds=5, mode="measurement"):
    """A finished run. `values[browser][row]` is a list of one sample per
    round; rows not named get the same samples for every browser."""
    items = []
    for index in range(rounds):
        for kind in ("launch", "session"):
            for name in values:
                samples = {row: values[name].get(row, [100 + step for step in range(rounds)])
                           for row in KINDS if KINDS[row] == kind}
                items.append({"round": index, "kind": kind, "browser": name, "missing": {},
                              "values": {row: series[index] for row, series in samples.items()
                                         if index < len(series)}, "detail": {}})
    return {"schemaVersion": 1, "run": "synthetic", "mode": mode, "items": items,
            "browsers": [{"name": name, "app": identity(name), "identityAfter": identity(name)}
                         for name in values]}


class RangeComparison(unittest.TestCase):
    def test_only_separated_ranges_count(self):
        base = [100, 104, 101, 103, 102]
        self.assertEqual(perf_stats.compare_ranges([105, 109, 106, 108, 107], base), "WORSE")
        self.assertEqual(perf_stats.compare_ranges([90, 99, 95, 93, 91], base), "BETTER")
        # A worse median with touching or overlapping ranges is not a finding.
        self.assertEqual(perf_stats.compare_ranges([104, 109, 106, 108, 107], base), "OVERLAP")
        self.assertEqual(perf_stats.compare_ranges([103, 120, 119, 118, 117], base), "OVERLAP")

    def test_fewer_than_five_samples_give_no_verdict(self):
        base = [100, 104, 101, 103, 102]
        self.assertEqual(perf_stats.compare_ranges([200, 201, 202, 203], base), "INSUFFICIENT")
        self.assertEqual(perf_stats.compare_ranges(base, []), "INSUFFICIENT")


class Evaluation(unittest.TestCase):
    def test_table_has_fourteen_rows_with_median_and_range(self):
        run = synthetic_run({"ahoi": {"memory_1_tab_mb": [410, 400, 405, 420, 415]},
                             "chrome": {"memory_1_tab_mb": [300, 310, 305, 320, 290]}})
        result = table.evaluate(run)
        self.assertEqual(len(result["rows"]), 14)
        self.assertEqual(len({row["id"] for row in result["rows"]}), 14)
        row = next(row for row in result["rows"] if row["id"] == "memory_1_tab_mb")
        self.assertEqual(row["browsers"]["ahoi"], {"n": 5, "median": 410, "min": 400, "max": 420})
        self.assertEqual(row["browsers"]["chrome"]["median"], 305)
        self.assertEqual((row["best"], row["subjectWorseThan"]), ("chrome", ["chrome"]))
        self.assertTrue(result["valid"])
        self.assertEqual(result["exitCode"], 0)
        text = table.markdown(result)
        self.assertIn("| Memory, 1 tab | 410 MB (400–420, n=5) | **305 MB** (290–320, n=5) |", text)
        self.assertIn("- Memory, 1 tab: worse than chrome", text)

    def test_gate_passes_on_overlap_and_fails_on_separation(self):
        old = {"tab_switch_ms": [20, 22, 21, 23, 24]}
        passing = table.evaluate(synthetic_run({"new": {"tab_switch_ms": [23, 25, 24, 26, 22]},
                                                "old": old}), "new", "old")
        self.assertEqual((passing["gate"]["verdict"], passing["exitCode"]), ("PASS", 0))
        failing = table.evaluate(synthetic_run({"new": {"tab_switch_ms": [25, 27, 26, 28, 29]},
                                                "old": old}), "new", "old")
        self.assertEqual((failing["gate"]["verdict"], failing["exitCode"]), ("REGRESSION", 3))
        self.assertEqual(failing["gate"]["regressions"], ["tab_switch_ms"])
        self.assertIn("regression (ranges separated): Tab switch → shown", table.markdown(failing))
        # An improvement with separated ranges is not a failure.
        better = table.evaluate(synthetic_run({"new": {"tab_switch_ms": [10, 12, 11, 13, 14]},
                                               "old": old}), "new", "old")
        self.assertEqual((better["gate"]["rows"]["tab_switch_ms"], better["exitCode"]),
                         ("BETTER", 0))

    def test_missing_samples_give_no_verdict_instead_of_a_pass(self):
        run = synthetic_run({"new": {"tab_switch_ms": [90, 91, 92, 93]},
                             "old": {"tab_switch_ms": [20, 22, 21, 23, 24]}})
        result = table.evaluate(run, "new", "old")
        self.assertFalse(result["valid"])
        self.assertEqual((result["gate"]["verdict"], result["exitCode"]), ("NO_VERDICT", 4))
        self.assertEqual(table.evaluate(run)["exitCode"], 4)

    def test_function_test_is_never_a_measurement(self):
        run = synthetic_run({"new": {"tab_switch_ms": [25, 27, 26, 28, 29]},
                             "old": {"tab_switch_ms": [20, 22, 21, 23, 24]}}, mode="function-test")
        result = table.evaluate(run, "new", "old")
        self.assertFalse(result["valid"])
        self.assertEqual((result["gate"]["verdict"], result["exitCode"]), ("NO_VERDICT", 4))
        self.assertEqual(table.evaluate(run)["exitCode"], 0)  # the harness worked, no verdict asked

    def test_a_function_test_passes_only_if_every_row_was_delivered(self):
        run = synthetic_run({"chrome": {}}, rounds=1, mode="function-test")
        self.assertEqual(table.evaluate(run)["exitCode"], 0)
        run["items"][1]["ownerInput"] = True  # an attended Mac does not undo delivery
        self.assertEqual(table.evaluate(run)["exitCode"], 0)
        del run["items"][1]["values"]["tab_switch_ms"]
        run["items"][1]["missing"]["tab_switch_ms"] = "too few samples with display frames (0 of 16)"
        self.assertEqual(table.evaluate(run)["exitCode"], 4)
        failed = synthetic_run({"chrome": {}}, rounds=1, mode="function-test")
        for item in failed["items"]:
            item["failed"], item["values"] = "CDPError", {}
        self.assertEqual(table.evaluate(failed)["exitCode"], 4)

    def test_disturbed_and_failed_items_are_not_counted(self):
        run = synthetic_run({"ahoi": {}, "chrome": {}}, rounds=6)
        sessions = [item for item in run["items"]
                    if item["browser"] == "ahoi" and item["kind"] == "session"]
        sessions[0]["ownerInput"] = True
        self.assertTrue(table.evaluate(run)["valid"])  # five undisturbed samples remain
        sessions[1]["failed"], sessions[1]["values"] = "CDPError", {}
        result = table.evaluate(run)
        self.assertFalse(result["valid"])
        self.assertTrue(any("item failed (CDPError) ×1, owner input ×1" in problem
                            for problem in result["problems"]))

    def test_an_unsupported_row_is_reported_but_does_not_void_the_run(self):
        reason = table.UNSUPPORTED + "the browser opened no page for the URL in its arguments"
        run = synthetic_run({"ahoi": {}, "ardia": {"launch_page_painted_ms": []}})
        for item in run["items"]:
            if item["browser"] == "ardia" and item["kind"] == "launch":
                item["missing"]["launch_page_painted_ms"] = reason
        result = table.evaluate(run)
        self.assertTrue(result["valid"])
        cell = result["rows"][0]["browsers"]["ardia"]
        self.assertEqual((cell["n"], cell["unsupported"]),
                         (0, "the browser opened no page for the URL in its arguments"))
        self.assertIn("– (the browser opened no page", table.markdown(result))
        # Against a package that supports the row there is no verdict ...
        self.assertEqual(table.evaluate(run, "ardia", "ahoi")["exitCode"], 4)
        # ... but a row neither package supports is no change between them.
        for item in run["items"]:
            if item["browser"] == "ahoi" and item["kind"] == "launch":
                del item["values"]["launch_page_painted_ms"]
                item["missing"]["launch_page_painted_ms"] = reason
        both = table.evaluate(run, "ardia", "ahoi")
        self.assertEqual((both["gate"]["rows"]["launch_page_painted_ms"], both["exitCode"]),
                         ("UNSUPPORTED", 0))

    def test_an_app_that_updated_itself_voids_the_run(self):
        run = synthetic_run({"ahoi": {}, "chrome": {}})
        run["browsers"][1]["identityAfter"]["chromiumVersion"] = "157.0.0"
        result = table.evaluate(run)
        self.assertEqual(result["problems"], ["chrome: the app changed during the run"])
        self.assertEqual(result["exitCode"], 4)


class CommandLine(unittest.TestCase):
    """The exit codes a release script sees, through the real command."""

    def evaluate(self, run, *extra):
        with tempfile.TemporaryDirectory() as directory:
            (pathlib.Path(directory) / cb.RUN_FILE).write_text(json.dumps(run))
            return subprocess.run([*COMMAND, "--evaluate", directory, *extra],
                                  capture_output=True, text=True, timeout=60)

    def test_exit_codes_of_both_gate_outcomes(self):
        old = {"idle_wakeups_20_tabs_per_s": [50, 52, 51, 53, 54]}
        gate = ("--candidate", "new", "--predecessor", "old")
        passed = self.evaluate(synthetic_run(
            {"new": {"idle_wakeups_20_tabs_per_s": [49, 55, 51, 53, 54]}, "old": old}), *gate)
        self.assertEqual(passed.returncode, 0, passed.stderr)
        self.assertIn("Verdict: **PASS**", passed.stdout)
        failed = self.evaluate(synthetic_run(
            {"new": {"idle_wakeups_20_tabs_per_s": [60, 62, 61, 63, 64]}, "old": old}), *gate)
        self.assertEqual(failed.returncode, 3, failed.stderr)
        self.assertIn("Verdict: **REGRESSION**", failed.stdout)
        self.assertIn("Idle wakeups, 20 tabs", failed.stdout)
        short = self.evaluate(synthetic_run(
            {"new": {"idle_wakeups_20_tabs_per_s": [60, 62]}, "old": old}), *gate)
        self.assertEqual(short.returncode, 4, short.stderr)

    def test_usage_errors(self):
        run = synthetic_run({"new": {}, "old": {}})
        self.assertEqual(self.evaluate(run, "--candidate", "new").returncode, 2)
        self.assertEqual(self.evaluate(run, "--candidate", "new", "--predecessor",
                                       "other").returncode, 2)
        self.assertEqual(self.evaluate(run, "--candidate", "new", "--predecessor",
                                       "new").returncode, 2)
        with tempfile.TemporaryDirectory() as empty:
            self.assertEqual(subprocess.run([*COMMAND, "--evaluate", empty], capture_output=True,
                                            timeout=60).returncode, 2)


def fake_app(directory: pathlib.Path, name: str) -> pathlib.Path:
    app = directory / f"{name}.app"
    (app / "Contents/MacOS").mkdir(parents=True)
    (app / "Contents/MacOS/browser").write_text(name)
    with (app / "Contents/Info.plist").open("wb") as handle:
        plistlib.dump({"CFBundleExecutable": "browser", "CFBundleShortVersionString": "1.2.3",
                       "CFBundleIdentifier": f"test.{name}"}, handle)
    return app


class RunLoop(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name).resolve()
        self.apps = {name: fake_app(self.directory, name) for name in ("ahoi", "chrome", "ardia")}

    def arguments(self, *extra):
        return [*(f"--browser={name}={path}" for name, path in self.apps.items()),
                "--output", str(self.directory / "run"), *extra]

    def run_loop(self, *extra, launch=None, busy=()):
        """main() with stand-in items: no browser, a sleeping stand-in for caffeinate."""
        calls, spawned = [], []

        def stand_in(kind):
            def item(browser, fixtures, port, workdir, idle, settle, label):
                calls.append((label, browser["name"]))
                return ({row: 100.0 + len(calls) for row in KINDS if KINDS[row] == kind}, {}, {})
            return item

        spawn = runtime_guard.ProcessScope.spawn

        def recording_spawn(scope, *args, **kwargs):
            spawned.append(spawn(scope, *args, **kwargs))
            return spawned[-1]

        state = {"hidIdleSeconds": 900.0, "busyProcesses": list(busy), "powerSource": "ac"}
        items = {"launch": launch or stand_in("launch"), "session": stand_in("session")}
        with mock.patch.dict(cb.ITEMS, items), \
                mock.patch.object(cb, "KEEP_AWAKE", ("/bin/sleep", "600")), \
                mock.patch.object(runtime_guard.ProcessScope, "spawn", recording_spawn), \
                mock.patch.object(runner, "measurement_sleep"), \
                mock.patch.object(runner, "preflight", return_value={"powerSource": "ac"}), \
                mock.patch.object(runner, "runtime_host_state", return_value=state), \
                mock.patch.object(runner, "host_conditions", return_value={}), \
                mock.patch.object(cb.host_probe, "display_state",
                                  return_value={"screenLocked": False, "displayAsleep": False}), \
                mock.patch("sys.stderr"), mock.patch("builtins.print"):
            code = cb.main(self.arguments(*extra))
        return code, calls, spawned

    def test_browsers_alternate_and_rotate_and_the_run_is_written(self):
        code, calls, spawned = self.run_loop()
        self.assertEqual(code, 0)
        run = json.loads((self.directory / "run" / cb.RUN_FILE).read_text())
        self.assertEqual(run["rounds"][:4], [["ahoi", "chrome", "ardia"], ["chrome", "ardia", "ahoi"],
                                             ["ardia", "ahoi", "chrome"], ["ahoi", "chrome", "ardia"]])
        self.assertEqual(len(run["rounds"]), 5)
        # Within a round: every browser's launch item, then every session item.
        self.assertEqual([name for _, name in calls[:6]],
                         ["ahoi", "chrome", "ardia", "ahoi", "chrome", "ardia"])
        self.assertEqual([item["kind"] for item in run["items"][:6]],
                         ["launch"] * 3 + ["session"] * 3)
        self.assertEqual((run["mode"], len(run["items"])), ("measurement", 30))
        result = json.loads((self.directory / "run" / cb.EVALUATION_FILE).read_text())
        self.assertTrue(result["valid"])
        self.assertTrue(all(row["browsers"]["ardia"]["n"] == 5 for row in result["rows"]))
        self.assertIn("| Row | ahoi 1.2.3 | chrome 1.2.3 | ardia 1.2.3 |",
                      (self.directory / "run" / cb.TABLE_FILE).read_text())
        # The only process the run started is stopped again; nothing else is touched.
        self.assertEqual(len(spawned), 1)
        self.assertIsNotNone(spawned[0].poll())

    def test_a_failed_item_is_recorded_and_the_run_has_no_valid_result(self):
        def broken(browser, *rest):
            if browser["name"] == "chrome":
                raise cb.cdp.CDPError("secret page text")
            return ({row: 1.0 for row in KINDS if KINDS[row] == "launch"}, {}, {})

        code, _, spawned = self.run_loop(launch=broken)
        self.assertEqual(code, 4)
        text = (self.directory / "run" / cb.RUN_FILE).read_text()
        self.assertEqual(sum(item.get("failed") == "CDPError"
                             for item in json.loads(text)["items"]), 5)
        self.assertNotIn("secret page text", text)  # the class name only
        self.assertIsNotNone(spawned[0].poll())

    def test_host_timeout_drops_function_sample_and_aborts_measurement(self):
        error = subprocess.TimeoutExpired("private arguments", 10)
        values = {"tab_switch_ms": 14.0}
        with mock.patch.object(runner, "runtime_host_state", side_effect=error), \
                mock.patch.dict(cb.ITEMS, {"session": lambda *_: (values, {}, {})}):
            record = cb.run_item("session", {"name": "ahoi"}, 2, False)
            self.assertEqual(record["failed"], "HostProbeTimeout")
            self.assertNotIn("private arguments", json.dumps(record))
            self.assertEqual(table.row_samples({"items": [record]}, "tab_switch_ms", "ahoi"), [])
            with self.assertRaisesRegex(cb.Disturbed, "host probe timed out"):
                cb.run_item("session", {"name": "ahoi"}, 2, True)

    def test_build_activity_aborts_a_measurement_without_a_result(self):
        state = {"hidIdleSeconds": 900.0, "busyProcesses": ["ninja"], "powerSource": "ac"}
        awake = {"screenLocked": False, "displayAsleep": False}
        with mock.patch.object(runner, "runtime_host_state", return_value=state), \
                mock.patch.object(cb.host_probe, "display_state", return_value=awake), \
                mock.patch.dict(cb.ITEMS, {"launch": lambda browser, label: ({}, {}, {})}):
            record = cb.run_item("launch", {"name": "x"}, 0, False)  # a function test goes on
            with self.assertRaises(cb.Disturbed):
                cb.run_item("launch", {"name": "x"}, 0, True)
        self.assertEqual(record["host"]["busyProcesses"], ["ninja"])
        # A screen that locks during the run ends a measurement the same way.
        quiet = {**state, "busyProcesses": []}
        locked = {"screenLocked": True, "displayAsleep": False}
        with mock.patch.object(runner, "runtime_host_state", return_value=quiet), \
                mock.patch.object(cb.host_probe, "display_state", return_value=locked), \
                mock.patch.dict(cb.ITEMS, {"launch": lambda browser, label: ({}, {}, {})}):
            self.assertTrue(cb.run_item("launch", {"name": "x"}, 0, False)["host"]["screenLocked"])
            with self.assertRaises(cb.Disturbed):
                cb.run_item("launch", {"name": "x"}, 0, True)
        # The same through the command: no result files, only the abort record.
        code, _, spawned = self.run_loop(busy=["ninja"])
        self.assertEqual(code, 1)
        self.assertEqual([path.name for path in (self.directory / "run").iterdir()],
                         ["aborted-run.json"])
        self.assertIsNotNone(spawned[0].poll())

    def test_an_interrupt_while_a_browser_quits_is_an_interrupt(self):
        def interrupted(browser, *rest):
            try:
                raise KeyboardInterrupt
            except KeyboardInterrupt as error:  # what owned_process.stop does
                raise cb.owned_process.CleanupError("cannot stop owned process") from error

        code, _, spawned = self.run_loop(launch=interrupted)
        self.assertEqual(code, 130)
        aborted = json.loads((self.directory / "run" / "aborted-run.json").read_text())
        self.assertNotIn("retainedProfileDirectory", aborted)
        self.assertIsNotNone(spawned[0].poll())

    def test_a_measurement_keeps_the_standard_protocol(self):
        for extra in (["--runs", "4"], ["--idle", "5"], ["--settle", "1"]):
            with self.assertRaises(SystemExit) as refusal, mock.patch("sys.stderr"):
                cb.main(self.arguments(*extra))
            self.assertEqual(refusal.exception.code, 2)

    def test_an_unfit_host_is_refused_before_anything_starts(self):
        with mock.patch.object(runner, "preflight", side_effect=runner.Refused("refusing")), \
                mock.patch.object(runtime_guard.ProcessScope, "spawn") as spawn, \
                mock.patch("sys.stderr"):
            self.assertEqual(cb.main(self.arguments()), 7)
        spawn.assert_not_called()
        self.assertFalse((self.directory / "run").exists())
        locked = {"screenLocked": True, "displayAsleep": False}
        with mock.patch.object(runner, "preflight", return_value={}), \
                mock.patch.object(cb.host_probe, "display_state", return_value=locked), \
                mock.patch.object(runtime_guard.ProcessScope, "spawn") as spawn, \
                mock.patch("sys.stderr"):
            self.assertEqual(cb.main(self.arguments()), 7)
        spawn.assert_not_called()

    def test_the_installed_working_browser_is_never_a_subject(self):
        with self.assertRaises(runner.Refused):
            runner.preflight([runner.INSTALLED_APP], 1, 0, False, True)

    def test_per_browser_adaptation(self):
        parser_error = mock.Mock(side_effect=SystemExit(2))
        namespace = mock.Mock(
            browser=[f"ardia={self.apps['ardia']}", f"chrome={self.apps['chrome']}"],
            browser_flag=["ardia=-NSAppSleepDisabled", "chrome=--lang=en"],
            browser_env=["ardia=ARDIA_DATA_DIR={profile}", "ardia=ARDIA_PORT={port}"],
            browser_seed=['ardia=onboarding.json={"version":1,"completedAt":1}'],
            no_chromium_switches=["ardia"])
        ardia, chrome = cb.configure(namespace, parser_error)
        self.assertEqual((ardia["chromiumSwitches"], chrome["chromiumSwitches"]), (False, True))
        self.assertEqual(ardia["app"]["chromiumVersion"], "1.2.3")
        profile = cb.new_profile(ardia, self.directory)
        self.assertEqual(json.loads((profile / "onboarding.json").read_text())["version"], 1)
        self.assertEqual([path.name for path in cb.new_profile(chrome, self.directory).iterdir()],
                         [])  # an empty data directory
        with mock.patch.object(runner, "Browser") as browser:
            cb.start(ardia, profile, 9400, None, ("--restore-last-session",))
        args, kwargs = browser.call_args
        self.assertEqual(args[1:4], (profile, 9400, None))
        self.assertEqual(args[4], (*cb.COMPARISON_FLAGS, "-NSAppSleepDisabled",
                                   "--restore-last-session"))
        self.assertEqual((kwargs["env"]["ARDIA_DATA_DIR"], kwargs["env"]["ARDIA_PORT"]),
                         (str(profile), "9400"))
        self.assertFalse(kwargs["chromium_switches"])
        for bad in ("ardia=/etc/passwd=x", "ardia=../outside=x", "helium=a=b"):
            namespace.browser_seed = [bad]
            with self.assertRaises(SystemExit):
                cb.configure(namespace, parser_error)


class ProcessAccounting(unittest.TestCase):
    def test_process_kinds(self):
        self.assertEqual(cb.process_kind("/A/Chrome --user-data-dir=/x", True), "browser")
        self.assertEqual(cb.process_kind("/A/Helper --type=renderer --lang=en", False), "renderer")
        self.assertEqual(cb.process_kind(
            "/A/Helper --type=utility --utility-sub-type=network.mojom.NetworkService", False),
            "utility:network")
        self.assertEqual(cb.process_kind("/A/chrome_crashpad_handler --database=/x", False),
                         "crashpad")

    def test_idle_delta_counts_only_processes_alive_in_both_snapshots(self):
        def process(kind, cpu, wakeups, footprint=2**20):
            return {"kind": kind, "cpuSeconds": cpu, "wakeups": wakeups,
                    "footprintBytes": footprint}

        before = {"at": 100.0, "processes": {1: process("browser", 10.0, 1000),
                                             2: process("renderer", 5.0, 500),
                                             3: process("renderer", 9.0, 900)}}
        after = {"at": 160.0, "processes": {1: process("browser", 10.6, 1600),
                                            2: process("renderer", 5.3, 560),
                                            4: process("gpu-process", 50.0, 9000)}}
        delta = cb.usage_delta(before, after)
        self.assertAlmostEqual(delta["cpuPercent"], 1.5)  # 0.9 CPU seconds in 60 s
        self.assertAlmostEqual(delta["wakeupsPerSecond"], 11.0)
        self.assertEqual(sorted(delta["kinds"]), ["browser", "renderer"])
        memory = cb.footprint(after)
        self.assertEqual((memory["totalMb"], memory["processes"]), (3.0, 3))

    def test_a_launch_paint_without_display_frames_is_no_sample(self):
        browser = mock.Mock(spawn_epoch_ms=cb.time.time() * 1000 - 800)
        pages = mock.Mock()
        pages.painted.return_value = browser.spawn_epoch_ms + 500
        pages.frames_flow.return_value = True
        self.assertEqual(cb.launch_paint(pages, "t", browser), (500, ""))
        pages.frames_flow.return_value = False
        self.assertEqual(cb.launch_paint(pages, "t", browser), (None, cb.NO_FRAMES))
        pages.painted.return_value = None
        self.assertEqual(cb.launch_paint(pages, "t", browser), (None, "the page never painted"))

    def test_the_window_poller_ends_with_its_browser(self):
        process = subprocess.Popen(["/bin/sleep", "30"])
        watch = cb.WindowWatch()
        with mock.patch.object(cb.host_probe, "window_on_screen", return_value=False):
            watch.start(process)
            process.kill()
            process.wait()
            watch._thread.join(5)
        self.assertFalse(watch._thread.is_alive())
        self.assertIsNone(watch.epoch_ms)

    def test_a_row_needs_frames_in_at_least_half_of_its_attempts(self):
        self.assertEqual(cb.median_of([10, 30, 20], 5), 20)
        self.assertIsNone(cb.median_of([10, 30], 5))

    def test_the_bench_page_reports_paint_and_runs_no_timer(self):
        page = cb.bench_page("/bench/7?run=r0-ahoi")
        self.assertIn("<h1>page 7</h1>", page)
        self.assertIn("first-contentful-paint", page)
        self.assertNotIn("setInterval", page)
        self.assertNotIn("setTimeout", page)


if __name__ == "__main__":
    unittest.main()
