#!/usr/bin/env python3
"""Enforce the Ahoi overlay layer rules instead of describing them in prose.

A translation unit may include its own layer or a lower rank. An include of a
higher rank fails unless an exception in ``config/overlay-layers.json`` names
the reason, or the exact file/include pair is a frozen baseline entry. Baseline
entries must stay in use: a resolved deviation has to be removed from the list,
so the baseline only shrinks.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Any, Iterable, Sequence


ROOT = pathlib.Path(__file__).resolve().parents[1]
CONFIG = "config/overlay-layers.json"
SOURCE_SUFFIXES = {".cc", ".h", ".mm", ".c", ".cpp", ".hpp"}
# The overlay uses both spellings; a rule that only knows #include would let a
# new upward #import pass silently.
INCLUDE_RE = re.compile(r'^\s*#(?:include|import)\s+"ahoi/([^"]+)"', re.MULTILINE)


class LayerError(RuntimeError):
    """The layer configuration or the overlay cannot be evaluated safely."""


def load_config(path: pathlib.Path) -> dict[str, Any]:
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise LayerError(f"could not read {path}: {error}") from error
    if payload.get("schemaVersion") != 1:
        raise LayerError(f"unsupported layer schema in {path}")
    areas: dict[str, int] = {}
    names: dict[int, str] = {}
    for layer in payload.get("layers", []):
        rank = layer.get("rank")
        if not isinstance(rank, int) or rank < 0:
            raise LayerError("every layer needs a non-negative integer rank")
        names[rank] = layer.get("name", f"rank-{rank}")
        for area in layer.get("areas", []):
            if area in areas:
                raise LayerError(f"area {area} is declared in two layers")
            areas[area] = rank
    if not areas:
        raise LayerError("no areas are declared")
    for exception in payload.get("exceptions", []):
        if not exception.get("reason"):
            raise LayerError(
                f"exception {exception.get('from')} -> {exception.get('to')} "
                "has no reason"
            )
    for entry in payload.get("baseline", []):
        if not entry.get("reason"):
            raise LayerError(
                f"baseline entry {entry.get('file')} -> {entry.get('include')} "
                "has no reason"
            )
    payload["_areas"] = areas
    payload["_names"] = names
    return payload


def area_of(relative: pathlib.Path) -> str:
    parts = relative.parts
    if parts[0] == "browser" and len(parts) > 1:
        return f"browser/{parts[1]}"
    return parts[0] if parts else "."


def scan(
    root: pathlib.Path, config: dict[str, Any]
) -> tuple[list[dict[str, Any]], set[tuple[str, str]]]:
    areas: dict[str, int] = config["_areas"]
    violations: list[dict[str, Any]] = []
    seen: set[tuple[str, str]] = set()
    unknown: set[str] = set()
    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
            continue
        relative = path.relative_to(root)
        source_area = area_of(relative)
        if source_area not in areas:
            unknown.add(source_area)
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        for match in INCLUDE_RE.finditer(text):
            header = match.group(1)
            target_area = area_of(pathlib.PurePosixPath(header))
            if target_area not in areas:
                continue
            source_rank = areas[source_area]
            target_rank = areas[target_area]
            if target_rank <= source_rank:
                continue
            pair = (relative.as_posix(), f"ahoi/{header}")
            seen.add(pair)
            violations.append(
                {
                    "file": pair[0],
                    "include": pair[1],
                    "from": source_area,
                    "to": target_area,
                    "ranks": f"{source_rank}->{target_rank}",
                }
            )
    if unknown:
        raise LayerError(
            "undeclared overlay areas: " + ", ".join(sorted(unknown))
        )
    return violations, seen


def check(root: pathlib.Path, config: dict[str, Any]) -> dict[str, Any]:
    violations, seen = scan(root, config)
    baseline = {
        (entry["file"], entry["include"]): entry
        for entry in config.get("baseline", [])
    }
    exceptions = {
        (entry.get("from"), entry.get("to")): entry
        for entry in config.get("exceptions", [])
    }
    unexcused: list[dict[str, Any]] = []
    excused: list[dict[str, Any]] = []
    for violation in violations:
        pair = (violation["file"], violation["include"])
        if pair in baseline:
            excused.append({**violation, "disposition": "baseline"})
            continue
        exception = exceptions.get((violation["from"], violation["to"]))
        if exception is not None:
            excused.append(
                {**violation, "disposition": "exception", "reason": exception["reason"]}
            )
            continue
        unexcused.append(violation)
    stale = [
        {"file": file, "include": include, "reason": entry["reason"]}
        for (file, include), entry in sorted(baseline.items())
        if (file, include) not in seen
    ]
    return {
        "schemaVersion": 1,
        "root": str(root),
        "rule": config["rule"],
        "counts": {
            "files": None,
            "violations": len(violations),
            "baseline": sum(
                1 for item in excused if item["disposition"] == "baseline"
            ),
            "exceptions": sum(
                1 for item in excused if item["disposition"] == "exception"
            ),
            "unexcused": len(unexcused),
            "staleBaseline": len(stale),
        },
        "unexcused": unexcused,
        "staleBaseline": stale,
        "ready": not unexcused and not stale,
    }


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repository", type=pathlib.Path, default=ROOT)
    parser.add_argument("--root", type=pathlib.Path)
    parser.add_argument("--config", type=pathlib.Path)
    parser.add_argument("--json-output", type=pathlib.Path)
    return parser


def main(argv: Sequence[str]) -> int:
    try:
        args = _parser().parse_args(argv)
        repository = args.repository.resolve()
        config_path = args.config or repository / CONFIG
        config = load_config(config_path)
        root = args.root or repository / config["root"]
        if not root.is_dir():
            raise LayerError(f"overlay root is missing: {root}")
        report = check(root.resolve(), config)
        rendered = json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False)
        if args.json_output:
            args.json_output.parent.mkdir(parents=True, exist_ok=True)
            args.json_output.write_text(rendered + "\n", encoding="utf-8")
        print(rendered)
        if not report["ready"]:
            names = [
                f"{item['file']} -> {item['include']}"
                for item in report["unexcused"] + report["staleBaseline"]
            ]
            print("layer violations: " + "; ".join(names), file=sys.stderr)
            return 1
        return 0
    except (LayerError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
