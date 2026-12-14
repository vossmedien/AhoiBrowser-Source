"""Shared fixtures for the Chromium roll contract tests."""

import pathlib
import subprocess
import sys


ROOT = pathlib.Path(__file__).resolve().parents[2]


def write_upstream_anchors(
    repository: pathlib.Path, checkout: pathlib.Path, revision: str
) -> None:
    """Write the byte contract for a fixture stack.

    Preflight refuses to run without reviewed before/after anchors for every
    upstream input, so a fixture repository has to carry them like the real one.
    """

    result = subprocess.run(
        [
            sys.executable,
            str(ROOT / "tools/patch_anchors.py"),
            "generate",
            "--repository",
            str(repository),
            "--checkout",
            str(checkout),
            "--revision",
            revision,
        ],
        cwd=ROOT,
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        raise AssertionError(result.stderr or result.stdout)
