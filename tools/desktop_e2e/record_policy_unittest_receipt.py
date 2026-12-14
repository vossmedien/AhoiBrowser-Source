#!/usr/bin/env python3
"""Run the policy unittest binary and record a candidate-bound receipt.

The dev configuration builds no test targets, so the policy carries its own
gtest binary. This records its output together with the binary SHA-256 and the
repository commit, so the receipt names the exact candidate it proves.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import pathlib
import subprocess
import sys


ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from release.common import tree_sha256  # noqa: E402


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--app", type=pathlib.Path, help="candidate bundle")
    args = parser.parse_args(argv)

    binary = args.binary.resolve()
    if not binary.is_file():
        raise SystemExit(f"test binary is missing: {binary}")
    result = subprocess.run(
        [str(binary)], capture_output=True, text=True, timeout=900
    )
    output = result.stdout + result.stderr
    commit = subprocess.run(
        ["git", "-C", str(ROOT), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.strip()
    receipt = {
        "schemaVersion": 1,
        "kind": "policy-unittest-receipt",
        "recordedAt": dt.datetime.now(dt.timezone.utc)
        .replace(microsecond=0)
        .isoformat()
        .replace("+00:00", "Z"),
        "candidate": {
            "testBinary": str(binary),
            "testBinarySha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
            "appPath": str(args.app.resolve()) if args.app else None,
            "starterBinarySha256": (
                hashlib.sha256(
                    (args.app.resolve() / "Contents/MacOS/AhoiBrowser").read_bytes()
                ).hexdigest()
                if args.app
                else None
            ),
            # The starter is ~50 KB; the product code lives in the bundled
            # dylibs, so the receipt binds the whole bundle tree.
            "bundleTreeSha256": tree_sha256(args.app.resolve()) if args.app else None,
            "commit": commit,
        },
        "exitCode": result.returncode,
        "passed": [
            line.strip()
            for line in output.splitlines()
            if line.strip().startswith("[       OK ]")
        ],
        "failed": [
            line.strip()
            for line in output.splitlines()
            if line.strip().startswith("[  FAILED  ]")
        ],
        "summary": [
            line.strip()
            for line in output.splitlines()
            if "tests from" in line and "ran" in line
        ],
        "result": "passed" if result.returncode == 0 else "failed",
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(json.dumps(receipt, indent=2, sort_keys=True))
    return 0 if result.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
