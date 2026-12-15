"""The bench pages of the comparison run and the CDP driver for them.

Split out of compare_browsers.py: the page script that reports paint and
visibility times, the local page routes, and `Pages`, which drives them
through a browser-level CDP session.
"""

from __future__ import annotations

import time
import urllib.parse
from typing import Optional

import cdp
import many_tabs
import run_desktop_perf as runner

MIN_FRAMES = 5  # animation frames in 250 ms below which the display is not delivering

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




def tiny_page(path: str) -> str:
    return many_tabs.tiny_page(path, PAGE_SCRIPT)


def bench_page(path: str) -> str:
    name = urllib.parse.urlparse(path).path.rsplit("/", 1)[-1]
    return runner.content_page(int(name) if name.isdigit() else 0) + PAGE_SCRIPT



# --------------------------------------------------------------------------- pages

class Pages:
    """The bench pages of one browser, driven through its browser-level CDP session."""

    def __init__(self, session: cdp.CDPSession, fixtures: runner.FixtureServer):
        self.session, self.fixtures, self.attached = session, fixtures, {}

    def find(self, index: int, timeout: float, prefix: str = "/bench/") -> Optional[str]:
        deadline = time.monotonic() + timeout
        while True:
            for info in self.session.send("Target.getTargets")["targetInfos"]:
                if (info["type"] == "page"
                        and urllib.parse.urlparse(info["url"]).path == f"{prefix}{index}"):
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

    def open(self, index: int, prefix: str = "/bench/", **params) -> tuple:
        at = time.time() * 1000
        target = self.session.send("Target.createTarget", {
            "url": self.fixtures.url(f"{prefix}{index}"), **params})["targetId"]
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


