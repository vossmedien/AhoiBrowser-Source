#!/usr/bin/env python3
"""Watch the Chromium Stable roll window and record exactly one receipt per run.

The roll stays a reviewed decision: this check only proves *whether* a newer
release exists, keeps exactly one open candidate at a time and refuses a
milestone switch unless the caller passes ``--allow-major``. It never touches
the pin, the checkout or a build.

Under the owner rule of 5 October 2026 (docs/UPSTREAM.md, "Rollout policy")
a newer milestone is a roll target as soon as Google stages it; full rollout
is not required. Every receipt reports the fully rolled line, the newest
staged line with its fraction, the pin's milestone backlog, the seven-day
routine roll deadline and the security data the feed carries.

Exit codes: 0 = the run completed (see ``disposition`` in the receipt),
1 = error, 2 = an unconsumed roll candidate is already open.

Scheduling is an owner step (launchd), deliberately outside this repository and
independent of GitHub Actions.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import pathlib
import sys
import urllib.error
import urllib.request
from typing import Any, Sequence


ROOT = pathlib.Path(__file__).resolve().parents[1]
RELEASE_API = (
    "https://versionhistory.googleapis.com/v1/chrome/platforms/mac_arm64/"
    "channels/stable/versions/all/releases?filter=endtime%3Dnone&"
    "order_by=version%20desc"
)
RECEIPT_DIRECTORY = "artifacts/upstream-watch"
CANDIDATE_BINDING = "config/upstream-roll-candidate.json"
PIN = "config/chromium.json"
MAX_RESPONSE_BYTES = 4 * 1024 * 1024
ROUTINE_ROLL_DAYS = 7
CRITICAL_SECURITY_HOURS = 48


class WatchError(RuntimeError):
    """The roll window could not be observed safely."""


def version_tuple(value: Any) -> tuple[int, int, int, int]:
    parts = str(value).split(".")
    if len(parts) != 4 or not all(part.isdigit() for part in parts):
        raise WatchError(f"invalid four-part Chromium version: {value!r}")
    return tuple(int(part) for part in parts)  # type: ignore[return-value]


def fetch(url: str, timeout: int) -> bytes:
    if not url.startswith("https://versionhistory.googleapis.com/"):
        raise WatchError(f"refusing non-official watch URL: {url}")
    request = urllib.request.Request(
        url,
        headers={"User-Agent": "AhoiBrowser-Upstream-Watch/1", "Connection": "close"},
    )
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            raw = response.read(MAX_RESPONSE_BYTES + 1)
    except (urllib.error.HTTPError, urllib.error.URLError, TimeoutError) as error:
        raise WatchError(f"official release feed request failed: {error}") from error
    if len(raw) > MAX_RESPONSE_BYTES:
        raise WatchError("release feed response exceeds the 4 MiB limit")
    return raw


def release_records(payload: Any) -> list[dict[str, Any]]:
    if not isinstance(payload, dict) or not isinstance(payload.get("releases"), list):
        raise WatchError("release feed has no releases array")
    records: list[dict[str, Any]] = []
    for index, record in enumerate(payload["releases"]):
        if not isinstance(record, dict):
            raise WatchError(f"release record {index} is not an object")
        version_tuple(record.get("version"))
        records.append(record)
    return records


def fraction(record: dict[str, Any] | None) -> float:
    if not record:
        return 0.0
    value = record.get("fraction", 0)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise WatchError(f"invalid rollout fraction: {value!r}")
    return float(value)


def serving_start(record: dict[str, Any]) -> dt.datetime | None:
    serving = record.get("serving")
    if serving is None:
        return None
    if not isinstance(serving, dict):
        raise WatchError(f"invalid serving object: {serving!r}")
    value = serving.get("startTime")
    if not isinstance(value, str):
        return None
    try:
        start = dt.datetime.fromisoformat(value.replace("Z", "+00:00"))
    except ValueError as error:
        raise WatchError(f"invalid serving.startTime: {value!r}") from error
    if start.tzinfo is None:
        raise WatchError(f"serving.startTime has no time zone: {value!r}")
    return start


def iso(value: dt.datetime) -> str:
    return value.astimezone(dt.timezone.utc).replace(microsecond=0).isoformat().replace(
        "+00:00", "Z"
    )


def line(record: dict[str, Any] | None) -> dict[str, Any] | None:
    if record is None:
        return None
    start = serving_start(record)
    return {
        "version": record["version"],
        "milestone": version_tuple(record["version"])[0],
        "fraction": fraction(record),
        "pinnable": record.get("pinnable"),
        "since": iso(start) if start else None,
    }


def newest_by_milestone(
    records: Sequence[dict[str, Any]],
) -> dict[int, dict[str, Any]]:
    """Keep the widest serving record per version, then the newest per milestone.

    Halted records (fraction 0) are not serving and never count.
    """

    widest: dict[str, dict[str, Any]] = {}
    for record in records:
        if fraction(record) <= 0:
            continue
        version = record["version"]
        previous = widest.get(version)
        if previous is None or fraction(record) > fraction(previous):
            widest[version] = record
    newest: dict[int, dict[str, Any]] = {}
    for version, record in widest.items():
        milestone = version_tuple(version)[0]
        current = newest.get(milestone)
        if current is None or version_tuple(version) > version_tuple(
            current["version"]
        ):
            newest[milestone] = record
    return newest


def load_json(path: pathlib.Path) -> dict[str, Any]:
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise WatchError(f"could not read {path}: {error}") from error
    if not isinstance(payload, dict):
        raise WatchError(f"{path} is not a JSON object")
    return payload


def open_candidate(repository: pathlib.Path, pin_version: str) -> dict[str, Any] | None:
    """Return an unconsumed candidate binding, if one is newer than the pin."""

    path = repository / CANDIDATE_BINDING
    if not path.is_file():
        return None
    binding = load_json(path)
    candidate = binding.get("candidate", binding)
    version = candidate.get("version")
    if not isinstance(version, str):
        return None
    if version_tuple(version) > version_tuple(pin_version):
        return {
            "version": version,
            "commit": candidate.get("commit"),
            "binding": CANDIDATE_BINDING,
        }
    return None


def release_lines(
    *,
    pin_version: str,
    records: Sequence[dict[str, Any]],
    checked_at: dt.datetime,
) -> dict[str, Any]:
    """Report both Stable lines, the pin's backlog, the deadline and security data."""

    pin_milestone = version_tuple(pin_version)[0]
    serving = [record for record in records if fraction(record) > 0]

    def newest(candidates: Sequence[dict[str, Any]]) -> dict[str, Any] | None:
        return max(
            candidates, key=lambda record: version_tuple(record["version"]), default=None
        )

    full = newest([record for record in serving if fraction(record) >= 1.0])
    floor = max(version_tuple(full["version"])[0] if full else 0, pin_milestone)
    staged = newest(
        [
            record
            for record in serving
            if fraction(record) < 1.0 and version_tuple(record["version"])[0] > floor
        ]
    )

    def behind(record: dict[str, Any] | None) -> int:
        if record is None:
            return 0
        return max(0, version_tuple(record["version"])[0] - pin_milestone)

    newer = [
        record
        for record in serving
        if version_tuple(record["version"]) > version_tuple(pin_version)
    ]
    def first_start(candidates):
        starts = [
            (start, record)
            for record in candidates
            if (start := serving_start(record)) is not None
        ]
        return min(starts, key=lambda item: item[0], default=None)

    def window(found, basis: str) -> dict[str, Any] | None:
        if found is None:
            return None
        since, first = found
        due = since + dt.timedelta(days=ROUTINE_ROLL_DAYS)
        critical = since + dt.timedelta(hours=CRITICAL_SECURITY_HOURS)
        return {
            "rule": "routine Stable roll within seven days (docs/UPSTREAM.md)",
            "basis": basis,
            "since": iso(since),
            "sinceVersion": first["version"],
            "due": iso(due),
            "overdue": checked_at > due,
            "hoursLeft": round((due - checked_at).total_seconds() / 3600, 1),
            "criticalDue": iso(critical),
            "criticalOverdue": checked_at > critical,
        }

    newer_milestones = [
        record
        for record in records
        if version_tuple(record["version"])[0] > pin_milestone
    ]
    # Fully rolled basis: start of the oldest fully rolled newer release.
    deadline = window(
        first_start([record for record in newer if fraction(record) >= 1.0]),
        "full-rollout",
    )
    # Staged basis (owner rule): the earliest start the feed still shows for
    # any newer-milestone record, halted ones included. Ended records are not
    # in the feed, so this is the latest possible start, not the exact one.
    staged_deadline = (
        window(first_start(newer_milestones), "staged-rollout")
        if any(fraction(record) > 0 for record in newer_milestones)
        else None
    )
    security = {
        "cveData": None,
        "note": (
            "the VersionHistory feed carries no CVE or severity data; classify the "
            "Chrome Releases announcement of the roll target"
        ),
    }
    if deadline or staged_deadline:
        security["criticalRule"] = (
            "a critical security fix in a newer release shortens each deadline to "
            "48 hours from its start (criticalDue)"
        )
    return {
        "fullyRolled": line(full),
        "staged": line(staged),
        "backlog": {
            "pinMilestone": pin_milestone,
            "milestonesBehindFullyRolled": behind(full),
            "milestonesBehindStaged": behind(staged),
            "newerServingReleases": sorted(
                (record["version"] for record in newer),
                key=version_tuple,
                reverse=True,
            ),
        },
        "deadline": deadline,
        "stagedDeadline": staged_deadline,
        "security": security,
    }


def decide(
    *,
    pin: dict[str, Any],
    records: Sequence[dict[str, Any]],
    allow_major: bool,
    allow_staged: bool,
) -> dict[str, Any]:
    """Classify the newest serving release against the pin.

    A newer milestone is a roll target during its staged rollout (owner rule,
    5 October 2026). With --allow-major it wins; without it an eligible patch
    level of the pinned milestone stays a candidate, otherwise the milestone
    blocks.
    """

    pin_version = pin["version"]
    pin_milestone = version_tuple(pin_version)[0]
    newest = newest_by_milestone(records)
    same = newest.get(pin_milestone)
    majors = sorted(
        (record for milestone, record in newest.items() if milestone > pin_milestone),
        key=lambda record: version_tuple(record["version"]),
    )
    patch = (
        same
        if same is not None
        and version_tuple(same["version"]) > version_tuple(pin_version)
        else None
    )
    if majors and not (
        not allow_major and patch is not None and (fraction(patch) >= 1.0 or allow_staged)
    ):
        newest_major = majors[-1]
        staged = fraction(newest_major) < 1.0
        if not allow_major:
            return {
                "disposition": "major-blocked",
                "reason": (
                    "a newer milestone is serving"
                    + (" in staged rollout, which suffices (owner rule)" if staged else "")
                    + "; --allow-major is required"
                ),
                "release": newest_major,
            }
        return {
            "disposition": "candidate",
            "reason": (
                "newer milestone accepted with --allow-major"
                + (" during its staged rollout (owner rule, 5 October 2026)" if staged else "")
            ),
            "release": newest_major,
        }
    if patch is not None:
        if fraction(same) >= 1.0 or allow_staged:
            return {
                "disposition": "candidate",
                "reason": "newer patch level of the pinned milestone",
                "release": same,
            }
        return {
            "disposition": "staged",
            "reason": (
                "newer patch level exists but is not fully rolled out; "
                "rerun with --allow-staged for an explicit staged roll"
            ),
            "release": same,
        }
    return {
        "disposition": "up-to-date",
        "reason": "the pin is the newest active release of its milestone",
        "release": same,
    }


def write_receipt(
    directory: pathlib.Path, receipt: dict[str, Any], stamp: str
) -> pathlib.Path:
    directory.mkdir(parents=True, exist_ok=True)
    base = f"watch-{stamp.replace(':', '').replace('-', '')}"
    path = directory / f"{base}.json"
    suffix = 1
    while path.exists():
        path = directory / f"{base}-{suffix}.json"
        suffix += 1
    path.write_text(
        json.dumps(receipt, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    return path


def run(args: argparse.Namespace) -> int:
    repository = args.repository.resolve()
    pin = load_json(repository / PIN)
    if args.fixture is not None:
        raw = args.fixture.read_bytes()
        source = str(args.fixture)
    else:
        raw = fetch(RELEASE_API, args.network_timeout)
        source = RELEASE_API
    try:
        payload = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, ValueError) as error:
        raise WatchError(f"release feed is not valid JSON: {error}") from error
    records = release_records(payload)

    open_binding = open_candidate(repository, pin["version"])
    checked_at = dt.datetime.now(dt.timezone.utc).replace(microsecond=0)
    stamp = checked_at.isoformat().replace("+00:00", "Z")
    decision = decide(
        pin=pin,
        records=records,
        allow_major=args.allow_major,
        allow_staged=args.allow_staged,
    )
    receipt: dict[str, Any] = {
        "schemaVersion": 2,
        "checkedAt": stamp,
        "source": source,
        "inputSha256": hashlib.sha256(raw).hexdigest(),
        "pin": {"version": pin["version"], "commit": pin["commit"]},
        "newest": {
            "version": decision["release"]["version"]
            if decision["release"]
            else None,
            "fraction": float(decision["release"].get("fraction", 0))
            if decision["release"]
            else None,
        },
        "disposition": decision["disposition"],
        "reason": decision["reason"],
        "allowMajor": bool(args.allow_major),
        "allowStaged": bool(args.allow_staged),
        **release_lines(
            pin_version=pin["version"], records=records, checked_at=checked_at
        ),
        "openCandidate": open_binding,
        "candidate": None,
    }
    if open_binding is not None:
        receipt["disposition"] = "blocked-open-candidate"
        receipt["reason"] = (
            "an unconsumed roll candidate is already bound; finish or discard it "
            "before watching for another"
        )
    elif decision["disposition"] == "candidate":
        receipt["candidate"] = {
            "version": decision["release"]["version"],
            "fraction": float(decision["release"].get("fraction", 0)),
            "next": (
                "python3 tools/chromium_roll.py discover --online "
                "--allow-staged-rollout, then promote-candidate"
            ),
        }
    path = write_receipt(args.output_directory, receipt, stamp)
    receipt["receipt"] = str(path)
    print(json.dumps(receipt, indent=2, sort_keys=True, ensure_ascii=False))
    if open_binding is not None:
        return 2
    return 0


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repository", type=pathlib.Path, default=ROOT)
    parser.add_argument(
        "--once",
        action="store_true",
        help="run exactly one check (the only mode; scheduling is an owner step)",
    )
    parser.add_argument(
        "--fixture",
        type=pathlib.Path,
        help="read a recorded release feed instead of the official endpoint",
    )
    parser.add_argument("--network-timeout", type=int, default=20)
    parser.add_argument(
        "--allow-major",
        action="store_true",
        help=(
            "accept a newer milestone; its staged rollout suffices "
            "(owner rule, 5 October 2026)"
        ),
    )
    parser.add_argument(
        "--allow-staged",
        action="store_true",
        help="accept a patch level that is not fully rolled out yet",
    )
    parser.add_argument(
        "--output-directory",
        type=pathlib.Path,
        default=ROOT / RECEIPT_DIRECTORY,
    )
    return parser


def main(argv: Sequence[str]) -> int:
    try:
        args = _parser().parse_args(argv)
        if not args.once:
            raise WatchError("--once is required; this check never runs a daemon")
        if args.network_timeout < 1 or args.network_timeout > 60:
            raise WatchError("network-timeout must be between 1 and 60 seconds")
        return run(args)
    except (WatchError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
