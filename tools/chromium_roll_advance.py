"""Advance a built Chromium tree to a newer patch level of the same milestone.

`advance` runs the existing roll steps (restore overlay, pin, fetch, anchors,
apply overlay) on the tree that was already built, so only the upstream files
that changed between the two commits are replaced and ninja stays incremental.
It adds a per-patch report, a PGO profile comparison, step durations and an
incomplete-advance marker that every roll and build script honours.

Not part of this tool (owner decision E4, issue #116): changing which steps of
the master roll flow a fast advance may replace. Nothing here runs by itself.
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import secrets
import subprocess
import sys
import tempfile
import time
from typing import Any, Callable, Mapping, Sequence

from chromium_roll_candidate import load_baseline, target_binding
from chromium_roll_discovery import version_tuple
from chromium_roll_git import (
    RollError,
    add_overlay,
    classify_patch,
    git,
    git_environment,
    git_text,
    object_path,
    overlay_entries,
    patch_paths,
    resolve_commit,
    safe_relative,
    series_entries,
    strict_apply_args,
)

MARKER_NAME = "ahoi-advance-incomplete.json"
TOKEN_ENVIRONMENT = "AHOI_ADVANCE_TOKEN"
PGO_FILES = ("chrome/build/mac-arm.pgo.txt",)
Runner = Callable[[Sequence[str], Mapping[str, str], pathlib.Path], int]


def marker_path(checkout: pathlib.Path, environment: Mapping[str, str]) -> pathlib.Path:
    value = git_text(checkout, environment, "rev-parse", "--git-path", MARKER_NAME)
    path = pathlib.Path(value)
    return path if path.is_absolute() else checkout / path


def require_no_marker(checkout: pathlib.Path) -> None:
    """Refuse a tree whose last advance did not finish, unless it is our own run."""

    path = marker_path(checkout, git_environment())
    if not path.exists():
        return
    try:
        token = json.loads(path.read_text(encoding="utf-8")).get("token")
    except (OSError, ValueError):
        token = None
    if token is None or os.environ.get(TOKEN_ENVIRONMENT) != token:
        raise RollError(
            f"an advance of {checkout} did not finish ({path}); inspect the tree, "
            "then run `chromium_roll.py advance --clear-marker`"
        )


def _blob_ids(checkout, environment, revision: str, paths: Sequence[str]) -> dict[str, str | None]:
    """Object id of each path at revision (None when absent); trees only, no blobs."""

    request = "".join(f"{revision}:{path}\n" for path in paths).encode()
    lines = git(
        checkout, environment, "cat-file", "--batch-check", input_bytes=request
    ).stdout.decode("utf-8", "replace").splitlines()
    return {
        path: None if line.endswith(" missing") else line.split(" ", 1)[0]
        for path, line in zip(paths, lines)
    }


def _verbose_offsets(checkout, environment, payload: bytes) -> bool:
    result = git(
        checkout,
        {**environment, "LC_ALL": "C"},  # the "offset" wording is localised otherwise
        *strict_apply_args("--check", "--verbose", "-"),
        input_bytes=payload,
        check=False,
    )
    return b"offset" in result.stderr


def _dependency_workaround_status(
    repository: pathlib.Path, changed: set[str]
) -> dict[str, Any]:
    path = repository / "config/dependency-build-workarounds.json"
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise RollError(f"invalid dependency-build-workarounds.json: {error}") from error
    entry = payload.get("chromiumRustDepfileSpacePaths") if isinstance(payload, dict) else None
    target_path = entry.get("targetPath") if isinstance(entry, dict) else None
    if (
        not isinstance(target_path, str)
        or not target_path.strip()
        or target_path.startswith("/")
        or any(part in {"", ".", ".."} for part in target_path.split("/"))
        or payload.get("schemaVersion") != 3
    ):
        raise RollError("invalid dependency-build-workarounds.json schema or Chromium targetPath")
    return {
        "configured": True,
        "chromiumTargetPath": target_path,
        "chromiumTargetChanged": target_path in changed,
        "followUpConfigFiles": [
            "config/dependency-build-workarounds.json",
            "config/macos-entitlements.json",
        ],
    }


def plan(args: argparse.Namespace) -> dict[str, Any]:
    """Read-only report: per-patch disposition and PGO change for the delta."""

    started = time.monotonic()
    repository = args.repository.resolve()
    checkout = args.checkout.resolve()
    environment = git_environment()
    environment["GIT_NO_LAZY_FETCH"] = "1"
    if git_text(checkout, environment, "rev-parse", "--is-inside-work-tree") != "true":
        raise RollError("Chromium checkout is not a Git worktree")
    require_no_marker(checkout)
    baseline = load_baseline(repository / "config/chromium.json")
    base = git_text(checkout, environment, "rev-parse", "HEAD")
    if base != baseline["commit"]:
        raise RollError(f"tree is at {base}, but config/chromium.json pins {baseline['commit']}")
    target = resolve_commit(checkout, environment, args.target)
    binding = target_binding(repository, target)
    candidate = load_baseline(repository / "config/upstream-roll-candidate.json")
    if candidate["commit"] != target:
        raise RollError("advance target must be the promoted candidate binding")
    if base == target:
        raise RollError(f"tree is already at target commit {target}")
    if candidate["milestone"] != baseline["milestone"]:
        raise RollError("advance stays within one milestone; use roll/preflight for a new milestone")
    if version_tuple(candidate["version"]) <= version_tuple(baseline["version"]):
        raise RollError(
            f"advance candidate {candidate['version']} must be newer than {baseline['version']}"
        )
    timings = {"resolve": round(time.monotonic() - started, 3)}

    step = time.monotonic()
    changed = {
        os.fsdecode(item)
        for item in git(
            checkout, environment, "diff", "--name-only", "-z", "--no-renames", base, target
        ).stdout.split(b"\0")
        if item
    }
    patch_root = safe_relative(repository / "patches/chromium", repository, "patch root")
    patches = series_entries(patch_root / "series", patch_root)
    entries = overlay_entries(safe_relative(repository / "overlay/chromium/src", repository, "overlay"))
    overlay_paths = {relative for _, relative in entries}
    pgo_before = _blob_ids(checkout, environment, base, PGO_FILES)
    pgo_after = _blob_ids(checkout, environment, target, PGO_FILES)
    workarounds = _dependency_workaround_status(repository, changed)
    timings["delta"] = round(time.monotonic() - step, 3)

    step = time.monotonic()
    reports: list[dict[str, Any]] = []
    with tempfile.TemporaryDirectory(prefix="ahoi-advance-") as temporary:
        root = pathlib.Path(temporary)
        (root / "objects").mkdir()
        isolated = dict(environment)
        isolated.update(
            GIT_INDEX_FILE=str(root / "index"),
            GIT_OBJECT_DIRECTORY=str(root / "objects"),
            GIT_ALTERNATE_OBJECT_DIRECTORIES=str(object_path(checkout, environment)),
            GIT_WORK_TREE=str(checkout),
        )
        git(checkout, isolated, "read-tree", target)
        add_overlay(checkout, isolated, entries)
        for patch in patches:
            payload = patch.read_bytes()
            touched = patch_paths(checkout, isolated, payload)
            before = _blob_ids(checkout, environment, base, touched)
            after = _blob_ids(checkout, environment, target, touched)
            gone = [p for p in touched if before[p] is not None and after[p] is None]
            hit = sorted(changed & set(touched))
            if gone:
                disposition, detail = "missing", "removed upstream: " + ", ".join(gone)
            else:
                offset = bool(hit) and _verbose_offsets(checkout, isolated, payload)
                result, detail = classify_patch(checkout, isolated, payload)
                disposition = {
                    "applies": "unchanged" if not hit else "rebased" if offset else "applies",
                    "already_upstream": "upstream",
                    "conflict": "conflict",
                }[result]
            reports.append(
                {
                    "path": patch.relative_to(patch_root).as_posix(),
                    "disposition": disposition,
                    "upstreamChangedPaths": hit,
                    "summary": detail,
                }
            )
    timings["patches"] = round(time.monotonic() - step, 3)
    counts = {
        name: sum(item["disposition"] == name for item in reports)
        for name in ("unchanged", "applies", "rebased", "upstream", "conflict", "missing")
    }
    return {
        "schemaVersion": 1,
        "command": "advance",
        "mode": "dry-run" if args.dry_run else "execute",
        "ready": (
            counts["upstream"] + counts["conflict"] + counts["missing"] == 0
            and not workarounds["chromiumTargetChanged"]
        ),
        "from": {"version": baseline["version"], "commit": base},
        "to": {"version": candidate["version"], "commit": target, "binding": binding},
        "upstreamChangedFileCount": len(changed),
        "pgoProfile": {
            "changed": pgo_before != pgo_after,
            "before": pgo_before,
            "after": pgo_after,
        },
        "dependencyWorkarounds": workarounds,
        "overlayOverridesChangedPaths": sorted(overlay_paths & changed),
        "patches": reports,
        "summary": counts,
        "durationsSeconds": timings,
    }


def _atomic_write(path: pathlib.Path, content: bytes) -> None:
    descriptor, temporary = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    try:
        with os.fdopen(descriptor, "wb") as handle:
            handle.write(content)
            handle.flush()
            os.fsync(handle.fileno())
        os.chmod(temporary, 0o644)
        os.replace(temporary, path)
    finally:
        pathlib.Path(temporary).unlink(missing_ok=True)


def _default_runner(argv: Sequence[str], environment: Mapping[str, str], cwd: pathlib.Path) -> int:
    return subprocess.run(
        list(argv), env=dict(environment), cwd=cwd, stdout=sys.stderr, check=False
    ).returncode


def _work_root(checkout: pathlib.Path) -> pathlib.Path:
    if checkout.name != "src" or checkout.parent.name != "chromium":
        raise RollError("checkout must be <work-root>/chromium/src")
    return checkout.parent.parent


def execute(args: argparse.Namespace, runner: Runner = _default_runner) -> tuple[dict[str, Any], int]:
    report = plan(args)
    if args.dry_run or not report["ready"]:
        return report, 0 if report["ready"] else 2
    repository = args.repository.resolve()
    checkout = args.checkout.resolve()
    environment = git_environment()
    work_root = _work_root(checkout)
    config = repository / "config/chromium.json"
    anchors = repository / "config/patch-upstream-anchors.json"
    saved = {path: path.read_bytes() for path in (config, anchors)}
    candidate_bytes = (repository / "config/upstream-roll-candidate.json").read_bytes()
    target = report["to"]["commit"]
    token = secrets.token_hex(16)
    marker = marker_path(checkout, environment)
    marker.write_text(
        json.dumps({"token": token, "from": report["from"], "to": report["to"]}, indent=2) + "\n",
        encoding="utf-8",
    )
    run_environment = {**os.environ, "AHOI_WORK_ROOT": str(work_root), TOKEN_ENVIRONMENT: token}
    scripts = repository / "scripts"
    xcode_args = ["--compatible-dev-xcode"] if getattr(args, "compatible_dev_xcode", False) else []
    steps: list[tuple[str, Callable[[], int]]] = [
        ("restore-overlay", lambda: runner([str(scripts / "restore-overlay.sh")], run_environment, repository)),
        ("pin", lambda: (_atomic_write(config, candidate_bytes), 0)[1]),
        ("fetch", lambda: runner([str(scripts / "fetch-chromium.sh"), "--prehydrate-target"], run_environment, repository)),
        ("run-hooks", lambda: runner([str(scripts / "run-chromium-hooks.sh"), *xcode_args], run_environment, repository)),
        ("anchors", lambda: runner([sys.executable, str(repository / "tools/patch_anchors.py"), "generate", "--repository", str(repository), "--checkout", str(checkout), "--revision", target], run_environment, repository)),
        ("apply-overlay", lambda: runner([str(scripts / "apply-overlay.sh"), *xcode_args], run_environment, repository)),
    ]
    durations: dict[str, float] = {}
    failed = None
    for name, action in steps:
        started = time.monotonic()
        try:
            code = action()
        except Exception as error:  # the tree is mid-advance; record, roll back, keep marker
            print(f"error: step {name}: {error}", file=sys.stderr)
            code = 1
        durations[name] = round(time.monotonic() - started, 3)
        if code != 0:
            failed = name
            break
    report["durationsSeconds"].update(durations)
    if failed is None:
        marker.unlink()
        report["advanced"] = True
        return report, 0
    for path, content in saved.items():
        _atomic_write(path, content)
    report.update(advanced=False, failedStep=failed, ready=False, marker=str(marker))
    return report, 1


def clear_marker(args: argparse.Namespace, runner: Runner = _default_runner) -> dict[str, Any]:
    """Drop the marker once the tree verifiably matches the pin in config/chromium.json."""

    repository = args.repository.resolve()
    checkout = args.checkout.resolve()
    environment = git_environment()
    marker = marker_path(checkout, environment)
    if not marker.exists():
        raise RollError("no incomplete advance marker on this tree")
    pin = load_baseline(repository / "config/chromium.json")["commit"]
    head = git_text(checkout, environment, "rev-parse", "HEAD")
    if head != pin:
        raise RollError(f"tree is at {head}, config/chromium.json pins {pin}; finish or undo the roll first")
    state = _work_root(checkout) / f"state/overlay-{pin}.json"
    code = runner(
        [sys.executable, str(repository / "tools/overlay_state.py"), "verify",
         "--repository", str(repository), "--checkout", str(checkout),
         "--state", str(state), "--expected-commit", pin],
        os.environ, repository,
    )
    if code != 0:
        raise RollError("overlay state does not verify against the pin; marker kept")
    marker.unlink()
    return {"schemaVersion": 1, "command": "advance", "markerCleared": True, "commit": pin}


def main(argv: Sequence[str]) -> int:
    """`guard` subcommand for shell scripts: exit 1 when the tree is marked."""

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("guard")
    parser.add_argument("--checkout", type=pathlib.Path, required=True)
    arguments = parser.parse_args(argv)
    try:
        require_no_marker(arguments.checkout.resolve())
    except RollError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
