#!/usr/bin/env python3
"""Verify the byte contract between the patch stack and its upstream inputs.

Every upstream file that the patch series touches, and every upstream file the
overlay replaces, carries a reviewed ``before`` (pristine upstream blob) and
``after`` (composed blob) SHA-256 in ``config/patch-upstream-anchors.json``.
An unknown actual hash aborts before anything is written to a checkout, so an
upstream change becomes an explicit review decision instead of a silent
context drift.

``git apply`` never accepts a fuzz factor: it requires every context line to
match. The strict argument helper below keeps it that way and rejects the
options that would relax context or whitespace matching. The anchors add the
stronger guarantee that the composed bytes equal the reviewed bytes.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
from typing import Any, Iterable, Mapping, Sequence

from chromium_roll_git import (
    RollError,
    add_overlay,
    git,
    git_environment,
    git_text,
    object_path,
    overlay_entries,
    patch_paths,
    resolve_commit,
    series_entries,
    strict_apply_args,
)


ROOT = pathlib.Path(__file__).resolve().parents[1]
MANIFEST_RELATIVE = "config/patch-upstream-anchors.json"
SCHEMA_VERSION = 1

class AnchorError(ValueError):
    """The anchor manifest cannot be proven for this checkout."""


def _blob_sha256(checkout: pathlib.Path, environment: Mapping[str, str], oids: Iterable[str]) -> dict[str, str]:
    """Hash blob contents for the given object ids in one batch call."""

    wanted = sorted(set(oids))
    if not wanted:
        return {}
    request = "".join(f"{oid}\n" for oid in wanted).encode("ascii")
    result = subprocess.run(
        ("git", "cat-file", "--batch"),
        cwd=checkout,
        env=dict(environment),
        input=request,
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).decode("utf-8", "replace").strip()
        raise AnchorError(f"could not read upstream blobs: {detail}")
    payload = result.stdout
    hashes: dict[str, str] = {}
    offset = 0
    for oid in wanted:
        newline = payload.find(b"\n", offset)
        if newline < 0:
            raise AnchorError("git cat-file returned a truncated batch")
        header = payload[offset:newline].split(b" ")
        if len(header) != 3 or header[1] not in {b"blob", b"tree", b"commit", b"tag"}:
            raise AnchorError(
                f"git cat-file could not resolve object {oid}: "
                + payload[offset:newline].decode("utf-8", "replace")
            )
        size = int(header[2])
        start = newline + 1
        content = payload[start : start + size]
        hashes[oid] = hashlib.sha256(content).hexdigest()
        offset = start + size + 1
    return hashes


def tree_blob_oids(
    checkout: pathlib.Path,
    environment: Mapping[str, str],
    commit: str,
    wanted: set[str] | None = None,
) -> dict[str, str]:
    """Return path -> blob object id, optionally only for the wanted paths.

    Chromium's tree holds half a million blobs; reading all of them would turn
    a cheap contract check into a multi-minute scan. Only anchored inputs are
    hashed.
    """

    raw = git(checkout, environment, "ls-tree", "-r", "-z", commit).stdout
    oids: dict[str, str] = {}
    for record in raw.split(b"\0"):
        if not record:
            continue
        metadata, _, path_bytes = record.partition(b"\t")
        path = path_bytes.decode("utf-8", "surrogateescape")
        if wanted is not None and path not in wanted:
            continue
        fields = metadata.split(b" ")
        if len(fields) != 3:
            raise AnchorError("git ls-tree returned a malformed record")
        mode, kind, oid = (field.decode("ascii") for field in fields)
        if kind != "blob" or mode == "160000":
            # Submodule pointers are commits, not bytes we can anchor.
            continue
        oids[path] = oid
    return oids


def tree_hashes(
    checkout: pathlib.Path,
    environment: Mapping[str, str],
    commit: str,
    wanted: set[str] | None = None,
) -> dict[str, str]:
    """Return path -> SHA-256 for a commit's blobs, optionally filtered."""

    oids = tree_blob_oids(checkout, environment, commit, wanted)
    by_oid = _blob_sha256(checkout, environment, oids.values())
    return {path: by_oid[oid] for path, oid in oids.items()}


def touched_series_paths(patch_root: pathlib.Path, series: pathlib.Path) -> dict[str, list[str]]:
    """Return path -> patch names for every file the series touches."""

    patches = series_entries(series, patch_root)
    environment = git_environment()
    touched: dict[str, list[str]] = {}
    with tempfile.TemporaryDirectory(prefix="ahoi-anchor-numstat-") as temporary:
        scratch = pathlib.Path(temporary)
        git(scratch, environment, "init", "--quiet")
        for patch in patches:
            for path in patch_paths(scratch, environment, patch.read_bytes()):
                touched.setdefault(path, []).append(
                    patch.relative_to(patch_root).as_posix()
                )
    return touched


def anchor_scope(
    checkout: pathlib.Path,
    environment: Mapping[str, str],
    revision: str,
    patch_root: pathlib.Path,
    series: pathlib.Path,
    overlay: pathlib.Path,
    include_patch_paths: set[str] | None = None,
) -> tuple[dict[str, list[str]], dict[str, bool]]:
    """Return the anchored file set with its patch attribution.

    The scope is every file the series touches plus every upstream file the
    overlay replaces. New overlay-only product files cannot drift from
    upstream, so they stay outside the manifest. A caller may restrict the
    series inputs to the patches that actually apply; an anchor for a
    conflicting or already-upstream patch would describe a state that never
    reaches the tree.
    """

    touched = touched_series_paths(patch_root, series)
    if include_patch_paths is not None:
        touched = {
            path: names
            for path, names in touched.items()
            if path in include_patch_paths
        }
    overlay_paths = {relative for _, relative in overlay_entries(overlay)}
    shadows = sorted(
        set(tree_blob_oids(checkout, environment, revision, overlay_paths))
    )
    scope = {path: list(names) for path, names in touched.items()}
    for path in shadows:
        scope.setdefault(path, [])
    overlay_flags = {path: path in overlay_paths for path in scope}
    return scope, overlay_flags


def compose_hashes(
    checkout: pathlib.Path,
    environment: Mapping[str, str],
    revision: str,
    overlay: pathlib.Path,
    patch_root: pathlib.Path,
    series: pathlib.Path,
    wanted: set[str] | None = None,
) -> tuple[str, dict[str, str]]:
    """Compose overlay and series against ``revision`` and hash the result."""

    patches = series_entries(series, patch_root)
    with tempfile.TemporaryDirectory(prefix="ahoi-anchor-compose-") as temporary:
        temporary_root = pathlib.Path(temporary)
        objects = temporary_root / "objects"
        objects.mkdir()
        isolated = dict(environment)
        isolated["GIT_INDEX_FILE"] = str(temporary_root / "index")
        isolated["GIT_OBJECT_DIRECTORY"] = str(objects)
        isolated["GIT_ALTERNATE_OBJECT_DIRECTORIES"] = str(
            object_path(checkout, environment)
        )
        isolated["GIT_WORK_TREE"] = str(checkout)
        git(checkout, isolated, "read-tree", revision)
        add_overlay(checkout, isolated, overlay_entries(overlay))
        for patch in patches:
            name = patch.relative_to(patch_root).as_posix()
            try:
                git(
                    checkout,
                    isolated,
                    *strict_apply_args(),
                    str(patch),
                )
            except RollError as error:
                raise AnchorError(f"{name} does not apply cleanly: {error}") from error
        tree = git_text(checkout, isolated, "write-tree", "--missing-ok")
        hashes = tree_hashes(checkout, isolated, tree, wanted)
    return tree, hashes


def build_manifest(
    checkout: pathlib.Path,
    revision: str,
    patch_root: pathlib.Path,
    series: pathlib.Path,
    overlay: pathlib.Path,
    upstream: Mapping[str, Any],
) -> dict[str, Any]:
    environment = git_environment()
    environment["GIT_NO_LAZY_FETCH"] = "1"
    commit = resolve_commit(checkout, environment, revision)
    scope, overlay_flags = anchor_scope(
        checkout, environment, commit, patch_root, series, overlay
    )
    before = tree_hashes(checkout, environment, commit, set(scope))
    _, after = compose_hashes(
        checkout, environment, commit, overlay, patch_root, series, set(scope)
    )
    files: dict[str, Any] = {}
    for path in sorted(scope):
        if path not in after:
            raise AnchorError(
                f"composed tree is missing anchored file {path}; "
                "the patch stack may delete an upstream input"
            )
        files[path] = {
            "before": before.get(path),
            "after": after[path],
            "patches": scope[path],
            "overlay": overlay_flags[path],
        }
    return {
        "schemaVersion": SCHEMA_VERSION,
        "upstream": {"version": upstream["version"], "commit": commit},
        "generator": (
            "python3 tools/patch_anchors.py generate "
            f"--revision {commit} --output {MANIFEST_RELATIVE}"
        ),
        "files": files,
    }


def load_manifest(path: pathlib.Path) -> dict[str, Any]:
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise AnchorError(f"could not read anchor manifest {path}: {error}") from error
    if payload.get("schemaVersion") != SCHEMA_VERSION:
        raise AnchorError(f"unsupported anchor manifest schema in {path}")
    files = payload.get("files")
    if not isinstance(files, dict) or not files:
        raise AnchorError(f"anchor manifest {path} has no files")
    return payload


def anchor_report(
    manifest: Mapping[str, Any],
    *,
    before: Mapping[str, str | None],
    after: Mapping[str, str] | None,
    scope: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Compare actual hashes with the manifest and name every drift."""

    expected = manifest["files"]
    missing = sorted(set(expected) - set(before))
    extra = sorted(set(before) - set(expected)) if scope is None else sorted(
        set(scope) - set(expected)
    )
    before_drift: list[dict[str, str | None]] = []
    for path in sorted(expected):
        if path not in before:
            continue
        want = expected[path]["before"]
        have = before[path]
        if want != have:
            before_drift.append({"path": path, "expected": want, "actual": have})
    after_drift: list[dict[str, str | None]] = []
    if after is not None:
        for path in sorted(expected):
            want = expected[path]["after"]
            have = after.get(path)
            if want != have:
                after_drift.append({"path": path, "expected": want, "actual": have})
    stale_scope: list[dict[str, str]] = []
    if scope is not None:
        for path in sorted(set(expected) - set(scope)):
            stale_scope.append(
                {"path": path, "reason": "manifest entry is no longer touched"}
            )
        for path in extra:
            stale_scope.append(
                {"path": path, "reason": "touched input is not anchored"}
            )
    return {
        "fileCount": len(expected),
        "missingFromTarget": missing,
        "unexpectedInputs": extra,
        "staleScope": stale_scope,
        "beforeDrift": before_drift,
        "afterDrift": after_drift,
        "ready": not (missing or stale_scope or before_drift or after_drift),
    }


def _upstream_binding(repository: pathlib.Path) -> dict[str, Any]:
    path = repository / "config/chromium.json"
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise AnchorError(f"could not read {path}: {error}") from error
    return {"version": payload["version"], "commit": payload["commit"]}


def _repository_inputs(repository: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path]:
    overlay = repository / "overlay/chromium/src"
    patch_root = repository / "patches/chromium"
    series = patch_root / "series"
    if not overlay.is_dir():
        raise AnchorError(f"overlay directory is missing: {overlay}")
    if not series.is_file():
        raise AnchorError(f"patch series is missing: {series}")
    return overlay, patch_root, series


def generate(args: argparse.Namespace) -> int:
    repository = args.repository.resolve()
    checkout = (args.checkout or repository / ".work/chromium/src").resolve()
    overlay, patch_root, series = _repository_inputs(repository)
    upstream = _upstream_binding(repository)
    environment = git_environment()
    environment["GIT_NO_LAZY_FETCH"] = "1"
    revision = args.revision or git_text(checkout, environment, "rev-parse", "HEAD")
    manifest = build_manifest(
        checkout, revision, patch_root, series, overlay, upstream
    )
    output = args.output or repository / MANIFEST_RELATIVE
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        json.dumps(manifest, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    summary = {
        "manifest": str(output),
        "upstream": manifest["upstream"],
        "fileCount": len(manifest["files"]),
        "patchInputs": sum(1 for entry in manifest["files"].values() if entry["patches"]),
        "overlayShadows": sum(1 for entry in manifest["files"].values() if entry["overlay"]),
    }
    print(json.dumps(summary, indent=2, sort_keys=True, ensure_ascii=False))
    return 0


def verify(args: argparse.Namespace) -> int:
    repository = args.repository.resolve()
    checkout = (args.checkout or repository / ".work/chromium/src").resolve()
    overlay, patch_root, series = _repository_inputs(repository)
    manifest_path = args.manifest or repository / MANIFEST_RELATIVE
    manifest = load_manifest(manifest_path)
    environment = git_environment()
    environment["GIT_NO_LAZY_FETCH"] = "1"
    commit = resolve_commit(
        checkout, environment, args.revision or "HEAD"
    )
    # Two independent checks: the manifest must describe the pin, and the
    # checkout must still carry the anchored upstream bytes. A roll flips both
    # in one reviewed commit, so a mismatch is always an explicit decision.
    pin = _upstream_binding(repository)
    if manifest["upstream"]["commit"] != pin["commit"]:
        raise AnchorError(
            "anchors are bound to "
            f"{manifest['upstream']['version']} "
            f"({manifest['upstream']['commit']}) but the pin is "
            f"{pin['version']} ({pin['commit']}); regenerate them for this pin"
        )
    scope, _ = anchor_scope(checkout, environment, commit, patch_root, series, overlay)
    before = tree_hashes(checkout, environment, commit, set(scope))
    after = None
    # Drift first: a named file is the useful answer, and composing a stack
    # whose inputs moved would only bury it in a patch conflict.
    drift_only = anchor_report(manifest, before=before, after=None, scope=scope)
    if args.composed and not drift_only["beforeDrift"] and not drift_only["staleScope"]:
        _, after = compose_hashes(
            checkout, environment, commit, overlay, patch_root, series, set(scope)
        )
    report = anchor_report(
        manifest,
        before=before,
        after=after,
        scope=scope,
    )
    report["upstream"] = manifest["upstream"]
    report["checkout"] = commit
    report["composedVerified"] = after is not None
    if args.json_output:
        args.json_output.parent.mkdir(parents=True, exist_ok=True)
        args.json_output.write_text(
            json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
    print(json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False))
    if not report["ready"]:
        names = sorted(
            {
                entry["path"]
                for key in ("beforeDrift", "afterDrift")
                for entry in report[key]
            }
            | set(report["staleScope"][i]["path"] for i in range(len(report["staleScope"])))
            | set(report["missingFromTarget"])
        )
        print(
            "byte contract violated for: " + ", ".join(names),
            file=sys.stderr,
        )
        return 1
    return 0


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    generator = subparsers.add_parser(
        "generate", help="write before/after anchors for the current stack"
    )
    generator.add_argument("--repository", type=pathlib.Path, default=ROOT)
    generator.add_argument("--checkout", type=pathlib.Path)
    generator.add_argument("--revision")
    generator.add_argument("--output", type=pathlib.Path)
    checker = subparsers.add_parser(
        "verify", help="prove the checkout and the composed tree match the anchors"
    )
    checker.add_argument("--repository", type=pathlib.Path, default=ROOT)
    checker.add_argument("--checkout", type=pathlib.Path)
    checker.add_argument("--revision")
    checker.add_argument("--manifest", type=pathlib.Path)
    checker.add_argument(
        "--composed",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="compose the stack and prove the after hashes (default: on)",
    )
    checker.add_argument("--json-output", type=pathlib.Path)
    return parser


def main(argv: Sequence[str]) -> int:
    try:
        args = _parser().parse_args(argv)
        if args.command == "generate":
            return generate(args)
        return verify(args)
    except (AnchorError, RollError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
