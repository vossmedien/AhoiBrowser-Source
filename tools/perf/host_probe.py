"""macOS probes for the comparison run, through ctypes only (no helper binary).

`usage` reads what Activity Monitor shows per process (physical footprint, CPU
time, wakeups) with proc_pid_rusage; `window_on_screen` and
`display_state` ask the window server. Every probe returns None when the
system call is unavailable, so a caller records a missing value instead of a
guessed one.
"""

from __future__ import annotations

import ctypes
import threading
import time
from typing import Optional

RUSAGE_INFO_V4 = 4
MIN_WINDOW = (300, 200)  # smaller on-screen surfaces are not a browser window


class _RUsageV4(ctypes.Structure):
    # <sys/resource.h> struct rusage_info_v4; only the leading fields are read.
    _fields_ = [("ri_uuid", ctypes.c_uint8 * 16),
                ("ri_user_time", ctypes.c_uint64),
                ("ri_system_time", ctypes.c_uint64),
                ("ri_pkg_idle_wkups", ctypes.c_uint64),
                ("ri_interrupt_wkups", ctypes.c_uint64),
                ("ri_pageins", ctypes.c_uint64),
                ("ri_wired_size", ctypes.c_uint64),
                ("ri_resident_size", ctypes.c_uint64),
                ("ri_phys_footprint", ctypes.c_uint64),
                ("ri_between", ctypes.c_uint64 * 23),  # start time .. cycles
                ("ri_billed_energy", ctypes.c_uint64),
                ("ri_tail", ctypes.c_uint64 * 16)]  # rest of v4 and headroom


class _Timebase(ctypes.Structure):
    _fields_ = [("numer", ctypes.c_uint32), ("denom", ctypes.c_uint32)]


class _CGRect(ctypes.Structure):
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double),
                ("width", ctypes.c_double), ("height", ctypes.c_double)]


_libraries: dict = {}


def _library(name: str):
    if name not in _libraries:
        try:
            _libraries[name] = ctypes.CDLL(name)
        except OSError:
            _libraries[name] = None
    return _libraries[name]


def _timebase() -> Optional[tuple]:
    if "timebase" not in _libraries:
        libc, info = _library("/usr/lib/libSystem.B.dylib"), _Timebase()
        ok = libc is not None and libc.mach_timebase_info(ctypes.byref(info)) == 0
        _libraries["timebase"] = (info.numer, info.denom) if ok and info.denom else None
    return _libraries["timebase"]


def usage(pid: int) -> Optional[dict]:
    """Counters of one live process of the same user, or None."""
    libproc, timebase = _library("/usr/lib/libproc.dylib"), _timebase()
    if libproc is None or timebase is None:
        return None
    info = _RUsageV4()
    if libproc.proc_pid_rusage(ctypes.c_int(pid), RUSAGE_INFO_V4, ctypes.byref(info)) != 0:
        return None
    # CPU times are Mach ticks (125/3 ns on Apple silicon), not nanoseconds.
    ticks = info.ri_user_time + info.ri_system_time
    return {"footprintBytes": info.ri_phys_footprint,
            "cpuSeconds": ticks * timebase[0] / timebase[1] / 1e9,
            "wakeups": info.ri_pkg_idle_wkups + info.ri_interrupt_wkups}


def _core_graphics():
    cg = _library("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics")
    cf = _library("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
    if cg is None or cf is None:
        return None
    if "cgReady" not in _libraries:
        pointer = ctypes.c_void_p
        cg.CGWindowListCopyWindowInfo.restype = pointer
        cg.CGWindowListCopyWindowInfo.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
        cg.CGRectMakeWithDictionaryRepresentation.restype = ctypes.c_bool
        cg.CGRectMakeWithDictionaryRepresentation.argtypes = [pointer, ctypes.POINTER(_CGRect)]
        cg.CGSessionCopyCurrentDictionary.restype = pointer
        cg.CGMainDisplayID.restype = ctypes.c_uint32
        cg.CGDisplayIsAsleep.argtypes = [ctypes.c_uint32]
        cf.CFArrayGetCount.restype = ctypes.c_long
        cf.CFArrayGetCount.argtypes = [pointer]
        cf.CFArrayGetValueAtIndex.restype = pointer
        cf.CFArrayGetValueAtIndex.argtypes = [pointer, ctypes.c_long]
        cf.CFDictionaryGetValue.restype = pointer
        cf.CFDictionaryGetValue.argtypes = [pointer, pointer]
        cf.CFNumberGetValue.restype = ctypes.c_bool
        cf.CFNumberGetValue.argtypes = [pointer, ctypes.c_long, pointer]
        cf.CFBooleanGetValue.restype = ctypes.c_bool
        cf.CFBooleanGetValue.argtypes = [pointer]
        cf.CFStringCreateWithCString.restype = pointer
        cf.CFStringCreateWithCString.argtypes = [pointer, ctypes.c_char_p, ctypes.c_uint32]
        cf.CFRelease.argtypes = [pointer]
        _libraries["cgReady"] = True
    return cg, cf


def _number(cf, dictionary, key) -> Optional[float]:
    value, out = cf.CFDictionaryGetValue(dictionary, key), ctypes.c_double()
    if not value or not cf.CFNumberGetValue(value, 13, ctypes.byref(out)):  # kCFNumberDoubleType
        return None
    return out.value


def window_on_screen(pid: int) -> Optional[bool]:
    """Whether `pid` owns a visible on-screen window; None without a window server."""
    loaded = _core_graphics()
    if not loaded:
        return None
    cg, cf = loaded
    windows = cg.CGWindowListCopyWindowInfo(1, 0)  # on-screen only, all windows
    if not windows:
        return None
    try:
        keys = {name: ctypes.c_void_p.in_dll(cg, name)
                for name in ("kCGWindowOwnerPID", "kCGWindowAlpha", "kCGWindowBounds")}
        for index in range(cf.CFArrayGetCount(windows)):
            window = cf.CFArrayGetValueAtIndex(windows, index)
            if _number(cf, window, keys["kCGWindowOwnerPID"]) != pid:
                continue
            bounds, rect = cf.CFDictionaryGetValue(window, keys["kCGWindowBounds"]), _CGRect()
            if (bounds and cg.CGRectMakeWithDictionaryRepresentation(bounds, ctypes.byref(rect))
                    and rect.width >= MIN_WINDOW[0] and rect.height >= MIN_WINDOW[1]
                    and (_number(cf, window, keys["kCGWindowAlpha"]) or 0) > 0):
                return True
        return False
    finally:
        cf.CFRelease(windows)


def display_state() -> dict:
    """{"screenLocked", "displayAsleep"}; a value is None when it cannot be read.

    A locked screen or a sleeping display stops display-link frames, so pages
    paint about once a second and every paint-timing row is meaningless.
    """
    state = {"screenLocked": None, "displayAsleep": None}
    loaded = _core_graphics()
    if not loaded:
        return state
    cg, cf = loaded
    session = cg.CGSessionCopyCurrentDictionary()
    if not session:
        return state  # no GUI session reachable from this process
    try:
        key = cf.CFStringCreateWithCString(None, b"CGSSessionScreenIsLocked", 0x08000100)
        try:
            locked = cf.CFDictionaryGetValue(session, key)
            state["screenLocked"] = bool(locked and cf.CFBooleanGetValue(locked))
        finally:
            cf.CFRelease(key)
    finally:
        cf.CFRelease(session)
    state["displayAsleep"] = bool(cg.CGDisplayIsAsleep(cg.CGMainDisplayID()))
    return state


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
            seen = window_on_screen(process.pid)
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
