"""The M153 integration seam family that replaced the single ``0001`` patch.

The former ``0001-ahoi-m153-integration-seams.patch`` is carried as the
``0001a`` … ``0001o`` patches (F3, #70). Each per-file diff lives in exactly
one of them, so joining the per-file diffs in path order reproduces the former
patch byte for byte. Contract tests read that text instead of one file name.
"""

from __future__ import annotations

import pathlib
import re


ROOT = pathlib.Path(__file__).resolve().parents[2]
PATCH_ROOT = ROOT / "patches/chromium"
FORMER_NAME = "0001-ahoi-m153-integration-seams.patch"
_MEMBER = re.compile(r"^0001[a-z]-ahoi-[a-z0-9-]+\.patch$")


def series_entries() -> tuple[str, ...]:
    return tuple(
        line.strip()
        for line in (PATCH_ROOT / "series").read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    )


def family_names() -> tuple[str, ...]:
    """The family members in series order."""

    return tuple(entry for entry in series_entries() if _MEMBER.match(entry))


def family_text() -> str:
    """The former single patch: every member's per-file diffs in path order."""

    chunks: dict[str, str] = {}
    for name in family_names():
        payload = (PATCH_ROOT / name).read_text(encoding="utf-8")
        for chunk in re.split(r"(?m)^(?=diff --git )", payload):
            if not chunk:
                continue
            match = re.match(r"diff --git a/(\S+) b/\S+\n", chunk)
            if match is None or match.group(1) in chunks:
                raise AssertionError(f"{name}: malformed or duplicated file diff")
            chunks[match.group(1)] = chunk
    return "".join(chunks[path] for path in sorted(chunks))
