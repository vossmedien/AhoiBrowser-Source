#!/usr/bin/env python3
"""Comparison run: the same 14 rows for several Chromium browsers, from outside.

Method: docs/PERFORMANCE_METHODOLOGY.md, "Comparison run". Each browser is an
app bundle launched by this harness on an empty data directory per item and
driven over CDP with local pages. Browsers are interleaved item by item and
rotated every round; a row is the median with its min–max range over the
rounds. With --candidate and --predecessor the same run is the regression
check of one package against the previous one: exit 3 when a row is worse with
separated ranges.

    compare_browsers.py --browser ahoi=/path/AhoiBrowser.app \\
        --browser chrome="/path/Google Chrome.app" --output artifacts/perf/<run>
    compare_browsers.py --browser new=/a/AhoiBrowser.app --browser old=/b/AhoiBrowser.app \\
        --candidate new --predecessor old --output artifacts/perf/<run>
    compare_browsers.py --evaluate artifacts/perf/<run> [--candidate .. --predecessor ..]

Exit codes: 0 completed (no separated regression), 1 aborted, 3 separated
regression, 4 no valid verdict (missing samples, a gate on a function test),
7 refused, 130 interrupted.
It only stops processes it started itself.
"""

from __future__ import annotations

import argparse
import contextlib
import datetime as dt
import json
import math
import os
import pathlib
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
from typing import Optional

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import cdp  # noqa: E402
import host_probe  # noqa: E402
import owned_process  # noqa: E402
import perf_stats  # noqa: E402
import run_desktop_perf as runner  # noqa: E402
import runtime_guard  # noqa: E402
from comparison_table import SCHEMA_VERSION, UNSUPPORTED, evaluate, markdown  # noqa: E402

RUN_FILE, EVALUATION_FILE, TABLE_FILE = "comparison-run.json", "comparison.json", "comparison.md"
IDLE_SECONDS, SETTLE_SECONDS = 60.0, 30.0
SWITCHES, NEW_TABS, NEW_WINDOWS = 16, 5, 3
MIN_FRAMES = 5  # animation frames in 250 ms below which the display is not delivering
COMPARISON_FLAGS = ("--use-mock-keychain", "--disable-backgrounding-occluded-windows",
                    "--mute-audio")
EXIT_ABORTED, EXIT_REFUSED = 1, 7
KEEP_AWAKE = ("/usr/bin/caffeinate", "-d", "-i")
NO_FRAMES = "the display delivered no frames"

# The page reports its own paint and visibility times; it runs no timer, so
# an idle window measures the browser and not the page.
PAGE_SCRIPT = """<script>
window.__ahoiPerf = {fcp: null, shown: []};
new PerformanceObserver(list => {
  for (const entry of list.getEntries())
    if (entry.name === 'first-contentful-paint')
      __ahoiPerf.fcp = performance.timeOrigin + entry.startTime;
}).observe({type: 'paint', buffered: true});
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState !== 'visible') return;
  requestAnimationFrame(() => requestAnimationFrame(() => __ahoiPerf.shown.push(Date.now())));
});
</script>"""
FRAME_PROBE = ("document.visibilityState !== 'visible' ? -1 : new Promise(done => {"
               " let frames = 0; const start = performance.now();"
               " setTimeout(() => done(frames), 1500);"
               " (function count() { frames++; performance.now() - start < 250"
               " ? requestAnimationFrame(count) : done(frames); })(); })")


class Disturbed(RuntimeError):
    """The host stopped being fit for a measurement; the message is our own text."""


def bench_page(path: str) -> str:
    name = urllib.parse.urlparse(path).path.rsplit("/", 1)[-1]
    return runner.content_page(int(name) if name.isdigit() else 0) + PAGE_SCRIPT


# --------------------------------------------------------------------------- pages

class Pages:
    """The bench pages of one browser, driven through its browser-level CDP session."""

    def __init__(self, session: cdp.CDPSession, fixtures: runner.FixtureServer):
        self.session, self.fixtures, self.attached = session, fixtures, {}

    def find(self, index: int, timeout: float) -> Optional[str]:
        deadline = time.monotonic() + timeout
        while True:
            for info in self.session.send("Target.getTargets")["targetInfos"]:
                if (info["type"] == "page"
                        and urllib.parse.urlparse(info["url"]).path == f"/bench/{index}"):
                    return info["targetId"]
            if time.monotonic() >= deadline:
                return None
            runner.measurement_sleep(0.05)

    def evaluate(self, target: str, expression: str):
        try:
            if target not in self.attached:
                self.attached[target] = self.session.send(
                    "Target.attachToTarget", {"targetId": target, "flatten": True})["sessionId"]
            return self.session.evaluate(expression, self.attached[target])
        except cdp.CDPError:
            return None  # still loading, or the target is gone

    def wait(self, target: str, expression: str, timeout: float):
        """Poll a page expression until it is truthy; its value, else None."""
        deadline = time.monotonic() + timeout
        while True:
            value = self.evaluate(target, expression)
            if value or time.monotonic() >= deadline:
                return value or None
            runner.measurement_sleep(0.02)

    def painted(self, target: str, timeout: float = 30.0) -> Optional[float]:
        """Epoch ms of the page's first contentful paint."""
        return self.wait(target, "window.__ahoiPerf && __ahoiPerf.fcp", timeout)

    def open(self, index: int, **params) -> tuple:
        at = time.time() * 1000
        target = self.session.send("Target.createTarget", {
            "url": self.fixtures.url(f"/bench/{index}"), **params})["targetId"]
        return target, at

    def activate(self, target: str) -> None:
        self.session.send("Target.activateTarget", {"targetId": target})

    def close(self, target: str) -> None:
        self.attached.pop(target, None)
        self.session.send("Target.closeTarget", {"targetId": target})

    def window_of(self, target: str) -> Optional[int]:
        try:
            return self.session.send("Browser.getWindowForTarget", {"targetId": target})["windowId"]
        except cdp.CDPError:
            return None

    def frames_flow(self, target: str) -> bool:
        """False when the visible page gets no display frames (locked screen,
        sleeping display, covered window): a paint time taken then is void."""
        frames = self.evaluate(target, FRAME_PROBE)
        return isinstance(frames, (int, float)) and frames >= MIN_FRAMES


# --------------------------------------------------------------------------- processes

def process_kind(command: str, root: bool) -> str:
    switches = dict(part[2:].split("=", 1) for part in command.split()
                    if part.startswith("--") and "=" in part)
    kind = switches.get("type")
    if kind is None:
        return "browser" if root else "crashpad" if "crashpad" in command else "other"
    if kind == "utility":
        return "utility:" + (switches.get("utility-sub-type", "").split(".")[0] or "?")
    return kind


def snapshot(root: int) -> dict:
    """Counters of every process the spawned browser owns: its process tree
    plus its process group (the harness starts each browser in its own)."""
    table = {}
    for line in runner.run("ps", "-axww", "-o", "pid=,ppid=,pgid=,command=").splitlines():
        parts = line.split(None, 3)
        if len(parts) == 4 and parts[0].isdigit():
            table[int(parts[0])] = {"ppid": int(parts[1]), "pgid": int(parts[2]),
                                    "command": parts[3]}
    owned = set(runner.tree(root, table)) | {pid for pid, row in table.items()
                                             if row["pgid"] == root}
    at, processes = time.monotonic(), {}
    for pid in sorted(owned):
        usage = host_probe.usage(pid)
        if usage:
            processes[pid] = {"kind": process_kind(table[pid]["command"], pid == root), **usage}
    if root not in processes:
        raise cdp.CDPError("usage counters of the browser process are unavailable")
    return {"at": at, "processes": processes}


def footprint(shot: dict) -> dict:
    kinds: dict = {}
    for process in shot["processes"].values():
        kinds[process["kind"]] = kinds.get(process["kind"], 0) + process["footprintBytes"] / 2**20
    return {"totalMb": sum(kinds.values()), "processes": len(shot["processes"]),
            "kindsMb": {kind: round(value, 1) for kind, value in sorted(kinds.items())}}


def usage_delta(before: dict, after: dict) -> dict:
    """CPU (% of one core) and wakeups/s between two snapshots, over the
    processes present in both."""
    seconds = after["at"] - before["at"]
    total = {"cpuPercent": 0.0, "wakeupsPerSecond": 0.0}
    kinds: dict = {}
    for pid, now in after["processes"].items():
        then = before["processes"].get(pid)
        if not then:
            continue
        delta = {"cpuPercent": 100 * (now["cpuSeconds"] - then["cpuSeconds"]) / seconds,
                 "wakeupsPerSecond": (now["wakeups"] - then["wakeups"]) / seconds}
        bucket = kinds.setdefault(now["kind"], dict.fromkeys(total, 0.0))
        for key, value in delta.items():
            total[key] += value
            bucket[key] += value
    return {**total, "seconds": seconds, "kinds": kinds}


def idle_window(root: int, seconds: float) -> dict:
    before = snapshot(root)
    runner.measurement_sleep(seconds)
    return usage_delta(before, snapshot(root))


class WindowWatch:
    """Epoch ms at which a spawned browser first has a window on screen."""

    def __init__(self):
        self.epoch_ms, self.available = None, True
        self._stop, self._thread = threading.Event(), None

    def start(self, process) -> None:
        self._thread = threading.Thread(target=self._poll, args=(process,), daemon=True)
        self._thread.start()

    def _poll(self, process) -> None:
        deadline = time.monotonic() + 60
        # Ends with the browser, so a failed launch leaves no poller behind
        # that would run into the next browser's item.
        while (not self._stop.is_set() and time.monotonic() < deadline
               and process.poll() is None):
            seen = host_probe.window_on_screen(process.pid)
            if seen is None:
                self.available = False
                return
            if seen:
                self.epoch_ms = time.time() * 1000
                return
            time.sleep(0.01)

    def result(self, patience: float = 10) -> Optional[float]:
        if self._thread:
            self._thread.join(patience)
            self._stop.set()
            self._thread.join(5)
        return self.epoch_ms


# --------------------------------------------------------------------------- items

def substituted(text: str, profile: pathlib.Path, port: int) -> str:
    return text.replace("{profile}", str(profile)).replace("{port}", str(port))


def new_profile(browser: dict, workdir: pathlib.Path) -> pathlib.Path:
    profile = pathlib.Path(tempfile.mkdtemp(prefix="profile-", dir=workdir))
    for relative, text in browser["seeds"].items():
        target = profile / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text)
    return profile


def start(browser: dict, profile: pathlib.Path, port: int, url: Optional[str],
          extra: tuple = (), on_spawn=None) -> runner.Browser:
    flags = (*COMPARISON_FLAGS, *(substituted(flag, profile, port) for flag in browser["flags"]),
             *extra)
    env = None
    if browser["env"]:
        env = {**os.environ, **{key: substituted(value, profile, port)
                                for key, value in browser["env"].items()}}
    return runner.Browser(browser["app"], profile, port, url, flags, env=env,
                          chromium_switches=browser["chromiumSwitches"], on_spawn=on_spawn)


def since_spawn(epoch_ms: Optional[float], browser: runner.Browser) -> Optional[float]:
    if epoch_ms is None or not browser.spawn_epoch_ms <= epoch_ms <= time.time() * 1000:
        return None
    return epoch_ms - browser.spawn_epoch_ms


def recorder(values: dict, missing: dict):
    def put(row, value, reason):
        if value is None:
            missing[row] = reason
        else:
            values[row] = value
    return put


def launch_paint(pages: Pages, target: str, browser: runner.Browser) -> tuple:
    """(ms from spawn to first contentful paint or None, reason for None)."""
    painted = since_spawn(pages.painted(target), browser)
    if painted is None:
        return None, "the page never painted"
    # The page did not exist before the launch, so the frame check follows the
    # paint: without display frames the paint came late and the time is void.
    return (painted, "") if pages.frames_flow(target) else (None, NO_FRAMES)


def launch_item(browser, fixtures, port, workdir, idle, settle, label) -> tuple:
    """Launch on an empty data directory, quit, then launch again on its session."""
    profile = new_profile(browser, workdir)
    values, missing, detail = {}, {}, {}
    put = recorder(values, missing)

    watch = WindowWatch()
    url = fixtures.url(f"/bench/0?run={label}")
    with start(browser, profile, port, url, on_spawn=watch.start) as first:
        with contextlib.closing(first.session()) as session:
            pages = Pages(session, fixtures)
            target = pages.find(0, 20)
            if target:
                put("launch_page_painted_ms", *launch_paint(pages, target, first))
            else:
                missing["launch_page_painted_ms"] = (
                    UNSUPPORTED + "the browser opened no page for the URL in its arguments")
                target, _ = pages.open(0)  # a session to restore below
                pages.painted(target)
            detail["firstLaunchWindowMs"] = since_spawn(watch.result(), first)
            runner.measurement_sleep(3)
        first.quit(grace=15)  # a clean exit, so the session is written
    runner.measurement_sleep(2)

    watch = WindowWatch()
    with start(browser, profile, port, None, ("--restore-last-session",), watch.start) as second:
        with contextlib.closing(second.session()) as session:
            pages = Pages(session, fixtures)
            target = pages.find(0, 20)
            if target:
                put("launch_restored_painted_ms", *launch_paint(pages, target, second))
            else:
                missing["launch_restored_painted_ms"] = (
                    UNSUPPORTED + "the browser did not restore the tab of its last session")
            put("launch_window_ms", since_spawn(watch.result(), second),
                "no window appeared" if watch.available else "the window server is unreachable")
            detail["devtoolsReadyMs"] = second.devtools_ready_ms
            runner.measurement_sleep(1.5)
    shutil.rmtree(profile, ignore_errors=True)
    return values, missing, detail


def median_of(samples: list, attempts: int) -> Optional[float]:
    """Median of the kept samples; None when fewer than half the attempts had frames."""
    return statistics.median(samples) if len(samples) * 2 >= attempts else None


def session_item(browser, fixtures, port, workdir, idle, settle, label) -> tuple:
    """One browser session: idle and memory at 1, 10 and 20 tabs, tab switches,
    new tabs, new windows, and memory after closing back to one tab."""
    profile = new_profile(browser, workdir)
    values, missing, detail = {}, {}, {}
    with start(browser, profile, port, fixtures.url("/bench/0")) as app, \
            contextlib.closing(app.session()) as session:
        pages, root = Pages(session, fixtures), app.process.pid
        seed = pages.find(0, 20)
        if not seed:
            seed, _ = pages.open(0)
            detail["seedOpenedOverCdp"] = True
        if not pages.painted(seed):
            raise cdp.CDPError("the first page never painted")
        runner.measurement_sleep(settle)
        idle_one = idle_window(root, idle)
        memory = {"tabs1": footprint(snapshot(root))}
        tabs: list = []

        def load(first, last, pause):
            for index in range(first, last):
                target, _ = pages.open(index)
                if not pages.painted(target):
                    raise cdp.CDPError(f"tab {index} never painted")
                tabs.append(target)
            runner.measurement_sleep(pause)
            return footprint(snapshot(root))

        memory["tabs10"] = load(1, 10, settle / 3)
        memory["tabs20"] = load(10, 20, settle / 2)
        idle_twenty = idle_window(root, idle)

        active, switches = tabs[-1], []
        for step in range(SWITCHES):
            target = tabs[(step * 5 + 2) % len(tabs)]
            before = pages.evaluate(target, "__ahoiPerf.shown.length") or 0
            flowing = pages.frames_flow(active)
            at = time.time() * 1000
            pages.activate(target)
            shown = pages.wait(target, f"__ahoiPerf.shown[{before}]", 5)
            active = target
            if flowing and shown:
                switches.append(shown - at)
            runner.measurement_sleep(0.4)

        new_tabs = []
        for step in range(NEW_TABS):
            flowing = pages.frames_flow(active)
            target, at = pages.open(100 + step)
            painted = pages.painted(target)
            if flowing and painted:
                new_tabs.append(painted - at)
            runner.measurement_sleep(0.8)
            pages.close(target)
            pages.activate(active)  # whichever tab the browser picked, show a known one
            runner.measurement_sleep(0.4)

        main_window, new_windows, opened = pages.window_of(seed), [], 0
        for step in range(NEW_WINDOWS):
            flowing = pages.frames_flow(active)
            target, at = pages.open(200 + step, newWindow=True)
            painted = pages.painted(target, 20)
            if pages.window_of(target) not in (None, main_window):
                opened += 1
                if flowing and painted:
                    new_windows.append(painted - at)
            runner.measurement_sleep(1)
            pages.close(target)
            runner.measurement_sleep(1)

        pages.activate(seed)
        for target in tabs:
            pages.close(target)
        runner.measurement_sleep(settle)
        memory["backTo1"] = footprint(snapshot(root))

    put = recorder(values, missing)
    no_frames = "too few samples with display frames ({} of {})"
    put("new_tab_painted_ms", median_of(new_tabs, NEW_TABS),
        no_frames.format(len(new_tabs), NEW_TABS))
    put("tab_switch_ms", median_of(switches, SWITCHES), no_frames.format(len(switches), SWITCHES))
    put("new_window_painted_ms", median_of(new_windows, NEW_WINDOWS) if opened else None,
        no_frames.format(len(new_windows), NEW_WINDOWS) if opened
        else UNSUPPORTED + "the browser opened no new window")
    for row, key in (("memory_1_tab_mb", "tabs1"), ("memory_10_tabs_mb", "tabs10"),
                     ("memory_20_tabs_mb", "tabs20"), ("memory_back_to_1_tab_mb", "backTo1")):
        values[row] = memory[key]["totalMb"]
    values.update({"idle_cpu_1_tab_percent": idle_one["cpuPercent"],
                   "idle_cpu_20_tabs_percent": idle_twenty["cpuPercent"],
                   "idle_wakeups_1_tab_per_s": idle_one["wakeupsPerSecond"],
                   "idle_wakeups_20_tabs_per_s": idle_twenty["wakeupsPerSecond"]})
    detail.update({"memory": memory, "idle": {"tabs1": idle_one, "tabs20": idle_twenty},
                   "tabSwitchMs": switches, "newTabMs": new_tabs, "newWindowMs": new_windows,
                   "newWindowsOpened": opened})
    shutil.rmtree(profile, ignore_errors=True)
    return values, missing, detail


ITEMS = {"launch": launch_item, "session": session_item}
ITEM_FAILURES = (cdp.CDPError, OSError, subprocess.SubprocessError, KeyError, ValueError)


def run_item(kind: str, browser: dict, round_index: int, strict: bool, *args) -> dict:
    record = {"round": round_index, "kind": kind, "browser": browser["name"],
              "startedAt": dt.datetime.now(dt.timezone.utc).isoformat(),
              "values": {}, "missing": {}, "detail": {}}
    started = time.monotonic()
    try:
        record["values"], record["missing"], record["detail"] = ITEMS[kind](
            browser, *args, f"r{round_index}-{browser['name']}")
    except ITEM_FAILURES as error:
        # Class name only: an exception text can carry paths or page content.
        record["failed"] = type(error).__name__
    state, display = runner.runtime_host_state(), host_probe.display_state()
    seconds = time.monotonic() - started
    record["host"] = {"seconds": round(seconds, 1), "hidIdleSeconds": state["hidIdleSeconds"],
                      "loadAverage": os.getloadavg()[0], "busyProcesses": state["busyProcesses"],
                      "powerSource": state["powerSource"], **display}
    # Someone used the Mac during the item: its samples are kept but not counted.
    record["ownerInput"] = state["hidIdleSeconds"] < seconds
    if strict and state["busyProcesses"]:
        raise Disturbed("build or compiler activity: " + ", ".join(state["busyProcesses"]))
    if strict and state["powerSource"] != "ac":
        raise Disturbed("AC power lost")
    if strict and not (display["screenLocked"] is False and display["displayAsleep"] is False):
        raise Disturbed("the screen was locked or the display slept")
    return record


# --------------------------------------------------------------------------- main

def configure(args, fail) -> list:
    """Browser definitions from the options; `fail(message)` ends with a usage error."""
    browsers = {}

    def split(text, parts, option):
        pieces = text.split("=", parts - 1)
        if len(pieces) != parts or not all(pieces[:-1]):
            fail(f"{option} expects " + "=".join(["NAME", "KEY", "VALUE"][:parts]))
        return pieces

    def of(name, option):
        if name not in browsers:
            fail(f"{option}: unknown browser {name}")
        return browsers[name]

    for item in args.browser:
        name, path = split(item, 2, "--browser")
        if name in browsers:
            fail(f"browser {name} given twice")
        try:
            identity = runner.app_identity(pathlib.Path(path))
        except (OSError, KeyError, ValueError):
            fail(f"--browser {name}: not a readable app bundle")
        browsers[name] = {"name": name, "app": identity, "flags": [], "env": {}, "seeds": {},
                          "chromiumSwitches": name not in args.no_chromium_switches}
    for item in args.browser_flag:
        name, flag = split(item, 2, "--browser-flag")
        of(name, "--browser-flag")["flags"].append(flag)
    for item in args.browser_env:
        name, key, value = split(item, 3, "--browser-env")
        of(name, "--browser-env")["env"][key] = value
    for item in args.browser_seed:
        name, relative, text = split(item, 3, "--browser-seed")
        if pathlib.PurePosixPath(relative).is_absolute() or ".." in relative.split("/"):
            fail("--browser-seed: the path must stay inside the data directory")
        of(name, "--browser-seed")["seeds"][relative] = text
    for name in args.no_chromium_switches:
        of(name, "--no-chromium-switches")
    return list(browsers.values())


def measure(args, browsers: list, output: pathlib.Path) -> int:
    strict = not args.function_test
    try:
        conditions = runner.preflight([pathlib.Path(browser["app"]["path"]) for browser in browsers],
                                      args.port, args.min_idle, False, args.function_test)
        display = host_probe.display_state()
        if strict and not (display["screenLocked"] is False
                           and display["displayAsleep"] is False):
            raise runner.Refused("refusing to measure: the screen is locked, the display "
                                 "sleeps or its state is unreadable, so pages get no frames")
        output.mkdir(parents=True, exist_ok=False)
    except runner.Refused as refusal:
        print(refusal, file=sys.stderr)
        return EXIT_REFUSED
    except OSError:
        print("refusing to measure: output must be a new writable directory", file=sys.stderr)
        return EXIT_REFUSED

    run = {"schemaVersion": SCHEMA_VERSION, "kind": "ahoi-perf-comparison-run",
           "run": output.name, "mode": "measurement" if strict else "function-test",
           "startedAt": dt.datetime.now(dt.timezone.utc).isoformat(),
           "settings": {"runs": args.runs, "idleSeconds": args.idle, "settleSeconds": args.settle,
                        "flags": [*runner.BASE_FLAGS, *COMPARISON_FLAGS],
                        "windowSize": runner.WINDOW_SIZE, "tabSwitches": SWITCHES,
                        "newTabs": NEW_TABS, "newWindows": NEW_WINDOWS},
           "browsers": browsers, "hostBefore": {**conditions, **display}, "rounds": [],
           "items": []}
    workdir = pathlib.Path(tempfile.mkdtemp(prefix="ahoi-perf-compare-"))
    fixtures, failure = None, None

    def interrupt(signum, frame):
        raise KeyboardInterrupt

    handlers = {number: signal.signal(number, interrupt)
                for number in (signal.SIGTERM, signal.SIGHUP)}
    try:
        with runtime_guard.ProcessScope() as scope:
            fixtures = runner.FixtureServer(pages={"/bench/": bench_page})
            # Keep the display awake for the run; it cannot wake a sleeping one.
            scope.spawn(list(KEEP_AWAKE), start_new_session=True)
            for round_index in range(args.runs):
                shift = round_index % len(browsers)
                order = browsers[shift:] + browsers[:shift]  # A B C, then B C A, ...
                run["rounds"].append([browser["name"] for browser in order])
                for kind in ITEMS:
                    for browser in order:
                        print(f"round {round_index + 1}/{args.runs}: {kind} {browser['name']}",
                              file=sys.stderr, flush=True)
                        run["items"].append(run_item(kind, browser, round_index, strict, fixtures,
                                                     args.port, workdir, args.idle, args.settle))
                        runner.measurement_sleep(3)
    except (Exception, KeyboardInterrupt) as error:
        failure = error
    finally:
        for number, handler in handlers.items():
            signal.signal(number, handler)
        if fixtures:
            fixtures.close()
        # An interrupt while waiting for a browser to quit surfaces as a
        # CleanupError; the scope then stopped everything, or raised its own.
        interrupted = isinstance(failure, KeyboardInterrupt) or isinstance(
            getattr(failure, "__cause__", None), KeyboardInterrupt)
        retained = isinstance(failure, owned_process.CleanupError) and not interrupted
        if not retained:
            shutil.rmtree(workdir, ignore_errors=True)

    if failure is not None:
        aborted = {**run, "kind": "ahoi-perf-comparison-aborted", "pass": False,
                   "failureType": type(failure).__name__}
        if isinstance(failure, Disturbed):
            aborted["reason"] = str(failure)
        if retained:
            aborted["retainedProfileDirectory"] = str(workdir)
        (output / "aborted-run.json").write_text(json.dumps(aborted, indent=2) + "\n")
        print(f"comparison aborted ({type(failure).__name__}); no result", file=sys.stderr)
        return 130 if interrupted else EXIT_ABORTED

    for browser in browsers:
        browser["identityAfter"] = runner.app_identity(pathlib.Path(browser["app"]["path"]))
    run.update({"finishedAt": dt.datetime.now(dt.timezone.utc).isoformat(),
                "hostAfter": {**runner.host_conditions(), **host_probe.display_state()}})
    evaluation = evaluate(run, args.candidate, args.predecessor)
    table = markdown(evaluation)
    (output / RUN_FILE).write_text(json.dumps(run, indent=2) + "\n")
    (output / EVALUATION_FILE).write_text(json.dumps(evaluation, indent=2) + "\n")
    (output / TABLE_FILE).write_text(table)
    print(table)
    return evaluation["exitCode"]


def main(argv: Optional[list] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--browser", action="append", default=[], metavar="NAME=APP",
                        help="app bundle to measure; repeat per browser, the first is the subject")
    parser.add_argument("--browser-flag", action="append", default=[], metavar="NAME=FLAG",
                        help="extra argument for one browser ({profile}, {port} are replaced)")
    parser.add_argument("--browser-env", action="append", default=[], metavar="NAME=KEY=VALUE",
                        help="environment variable for one browser ({profile}, {port})")
    parser.add_argument("--browser-seed", action="append", default=[], metavar="NAME=PATH=TEXT",
                        help="file written into that browser's otherwise empty data directory")
    parser.add_argument("--no-chromium-switches", action="append", default=[], metavar="NAME",
                        help="browser that takes its data directory and DevTools port from "
                             "--browser-env/--browser-flag, not --user-data-dir/"
                             "--remote-debugging-port")
    parser.add_argument("--runs", type=int, default=perf_stats.MIN_SAMPLES,
                        help="rounds; each gives one sample per row and browser")
    parser.add_argument("--idle", type=float, default=IDLE_SECONDS, help="idle window, seconds")
    parser.add_argument("--settle", type=float, default=SETTLE_SECONDS,
                        help="settle time before the 1-tab window, seconds")
    parser.add_argument("--port", type=int, default=9356)
    parser.add_argument("--min-idle", type=int, default=60,
                        help="seconds without owner input required before the run")
    parser.add_argument("--candidate", help="browser name: the package to check")
    parser.add_argument("--predecessor", help="browser name: the package it replaces")
    parser.add_argument("--function-test", action="store_true",
                        help="prove the harness on any host; the result is never a measurement")
    parser.add_argument("--output", type=pathlib.Path, help="new directory under artifacts/perf/")
    parser.add_argument("--evaluate", type=pathlib.Path, metavar="DIR",
                        help="evaluate the raw data of a finished run again; launches nothing")
    args = parser.parse_args(argv)
    if bool(args.candidate) != bool(args.predecessor):
        parser.error("--candidate and --predecessor belong together")

    if args.evaluate:
        try:
            run = json.loads((args.evaluate / RUN_FILE).read_text())
            names = {browser["name"] for browser in run["browsers"]}
        except (OSError, ValueError, KeyError, TypeError):
            parser.error(f"--evaluate: no readable {RUN_FILE} in that directory")
    else:
        if not args.browser or not args.output:
            parser.error("a run needs --browser and --output")
        if args.runs < 1 or args.idle <= 0 or args.settle < 0:
            parser.error("--runs and --idle must be positive")
        if not args.function_test and (args.runs < perf_stats.MIN_SAMPLES or not math.isclose(
                args.idle, IDLE_SECONDS) or not math.isclose(args.settle, SETTLE_SECONDS)):
            parser.error(f"a measurement needs at least {perf_stats.MIN_SAMPLES} runs and the "
                         "standard --idle/--settle; use --function-test for a short trial")
        browsers = configure(args, parser.error)
        names = {browser["name"] for browser in browsers}
    if args.candidate and not {args.candidate, args.predecessor} <= names:
        parser.error("--candidate and --predecessor must name a --browser")
    if args.candidate and args.candidate == args.predecessor:
        parser.error("--candidate and --predecessor must differ")

    if args.evaluate:
        evaluation = evaluate(run, args.candidate, args.predecessor)
        print(markdown(evaluation))
        return evaluation["exitCode"]
    return measure(args, browsers, args.output)


if __name__ == "__main__":
    sys.exit(main())
