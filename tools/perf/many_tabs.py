"""The 1,000-tab scenario of the comparison run (#63): tab switch, a new tab
and idle with a thousand tabs open.

Tabs are tiny local pages opened in the background over CDP. The sidebar is
browser UI that CDP does not reach, so its scroll row is reported as
unsupported with that reason instead of being estimated.
"""

from __future__ import annotations

import contextlib
import shutil
import time

import cdp
import run_desktop_perf as runner

TABS = 1000
BATCH = 50  # tabs opened before the harness waits for a paint
NEW_TABS = 5
UNSUPPORTED = "unsupported: "

ROWS = (
    ("memory_1000_tabs_mb", "Memory, 1,000 tabs", "MB", "tabs"),
    ("idle_cpu_1000_tabs_percent", "Idle CPU, 1,000 tabs", "%", "tabs"),
    ("tab_switch_1000_tabs_ms", "Tab switch with 1,000 tabs → shown", "ms", "tabs"),
    ("new_tab_1000_tabs_painted_ms", "New tab with 1,000 tabs → first paint", "ms", "tabs"),
    ("sidebar_scroll_1000_tabs", "Sidebar scroll with 1,000 tabs", "ms", "tabs"),
)
SCROLL_REASON = UNSUPPORTED + "the sidebar is browser UI that DevTools cannot scroll or time"


def tiny_page(path: str, script: str) -> str:
    name = path.rsplit("/", 1)[-1].split("?")[0]
    return f"<!doctype html><title>tab {name}</title><p>tab {name}</p>" + script


def item(cb, browser, fixtures, port, workdir, idle, settle, label) -> tuple:
    """Same signature as the other items; `cb` is the compare_browsers module."""
    count, profile = TABS, cb.new_profile(browser, workdir)
    values, missing, detail = {}, {}, {}
    with cb.start(browser, profile, port, fixtures.url("/tiny/0")) as app, \
            contextlib.closing(app.session()) as session:
        pages, root = cb.Pages(session, fixtures), app.process.pid
        seed = pages.find(0, 20, "/tiny/")
        if not seed or not pages.painted(seed):
            raise cdp.CDPError("the first page never painted")
        tabs: list = []
        for index in range(1, count):
            target, _ = pages.open(index, "/tiny/", background=True)
            tabs.append(target)
            if index % BATCH == 0 and not pages.painted(target, 60):
                raise cdp.CDPError(f"tab {index} never painted")
        runner.measurement_sleep(settle)
        memory = cb.footprint(cb.snapshot(root))
        idle_window = cb.idle_window(root, idle)

        active, switches = seed, []
        for step in range(cb.SWITCHES):
            target = tabs[(step * 61 + 7) % len(tabs)]
            before = pages.evaluate(target, "__ahoiPerf.shown.length") or 0
            flowing = pages.frames_flow(active)
            at = time.time() * 1000
            pages.activate(target)
            shown = pages.wait(target, f"__ahoiPerf.shown[{before}]", 10)
            active = target
            if flowing and shown:
                switches.append(shown - at)
            runner.measurement_sleep(0.4)

        new_tabs = []
        for step in range(NEW_TABS):
            flowing = pages.frames_flow(active)
            target, at = pages.open(10_000 + step, "/tiny/")
            painted = pages.painted(target)
            if flowing and painted:
                new_tabs.append(painted - at)
            runner.measurement_sleep(0.8)
            pages.close(target)
            pages.activate(active)
            runner.measurement_sleep(0.4)
    put = cb.recorder(values, missing)
    no_frames = "too few samples with display frames ({} of {})"
    values.update({"memory_1000_tabs_mb": memory["totalMb"],
                   "idle_cpu_1000_tabs_percent": idle_window["cpuPercent"]})
    put("tab_switch_1000_tabs_ms", cb.median_of(switches, cb.SWITCHES),
        no_frames.format(len(switches), cb.SWITCHES))
    put("new_tab_1000_tabs_painted_ms", cb.median_of(new_tabs, NEW_TABS),
        no_frames.format(len(new_tabs), NEW_TABS))
    missing["sidebar_scroll_1000_tabs"] = SCROLL_REASON
    detail.update({"tabs": count, "memory": memory, "idle": idle_window,
                   "tabSwitchMs": switches, "newTabMs": new_tabs})
    shutil.rmtree(profile, ignore_errors=True)
    return values, missing, detail
