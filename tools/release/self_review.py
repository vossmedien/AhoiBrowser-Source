"""Owner review of an exact public macOS build. No standing or external approval."""

from __future__ import annotations

import pathlib
from .common import (
    ReleaseError, canonical_json, load_json, require_exact_keys, require_sha256,
    require_string, require_utc_timestamp, resolved_child, sha256_bytes, sha256_file,
)

CHECKS = {
    "third-party-license-and-source": {
        "inventory", "licenseCompatibility", "sourceOffer", "notices", "openCodecs",
    },
    "trademark-and-branding": {
        "registerSearch", "artwork", "chromiumAttribution", "publisherAndChannels",
    },
}


def review_subject(manifest_path: pathlib.Path, open_materials: dict, policy_path: pathlib.Path) -> dict:
    """The caller must validate the signed manifest and regenerate both public archives first."""
    manifest = load_json(manifest_path)
    release = manifest["release"]
    info = open_materials["candidate"]
    if (release["channel"] != "stable" or
            (release["marketingVersion"], release["buildNumber"], manifest["source"]["repositoryCommit"])
            != (info["version"], info["buildNumber"], info["publicGitRevision"])):
        raise ReleaseError("public archives do not match stable manifest")
    return {
        "release": release,
        "publicGitRevision": info["publicGitRevision"],
        "manifestSha256": sha256_file(manifest_path),
        "reviewPolicySha256": sha256_file(policy_path),
        "dmgSha256": manifest["artifacts"]["dmg"]["sha256"],
        "sourceSha256": open_materials["sourceArchive"]["sha256"],
        "noticesSha256": open_materials["noticesArchive"]["sha256"],
    }


def review_template(subject: dict) -> dict:
    return {"schemaVersion": 1, "subject": subject, "reviewer": "", "reviewedAt": "",
            "checks": {name: {key: "" for key in sorted(keys)} for name, keys in CHECKS.items()},
            "openFindings": None, "approved": False}


def validate_review(review: dict, subject: dict) -> str:
    """Record a reason per decision. A blank form or a prior release cannot pass."""
    require_exact_keys(review, review_template(subject), "owner review")
    if review.get("schemaVersion") != 1 or review.get("subject") != subject:
        raise ReleaseError("owner review belongs to a different candidate")
    if review.get("approved") is not True or review.get("openFindings") != []:
        raise ReleaseError("owner review is incomplete or has open findings")
    require_string(review["reviewer"], "release owner")
    require_utc_timestamp(review["reviewedAt"], "owner review timestamp")
    checks = review["checks"]
    require_exact_keys(checks, CHECKS, "owner decisions")
    for topic, keys in CHECKS.items():
        require_exact_keys(checks[topic], keys, topic)
        for key in keys:
            detail = require_string(checks[topic][key], key).strip()
            if detail.upper() in {"", "NONE", "TODO", "UNKNOWN", "NOASSERTION", "PENDING"}:
                raise ReleaseError(f"unresolved owner decision: {key}")
    return sha256_bytes(canonical_json(review))


def validate_update_record(root: pathlib.Path, subject: dict, feed: pathlib.Path) -> None:
    record = load_json(root / "update-journeys.json")
    target = int(subject["release"]["buildNumber"])
    if (record.get("manifestSha256") != subject["manifestSha256"]
            or record.get("appcastSha256") != sha256_file(feed)):
        raise ReleaseError("update tests belong to a different release or feed")
    cases = {"installed", "interrupted", "diskFull", "tampered", "downgrade",
             "foreignChannel", "offline", "relaunch", "fullFallback"}
    cases.update(f"fromBuild{target - offset}" for offset in (1, 2))
    journeys = record.get("journeys", {})
    paths = set()
    for case in sorted(cases):
        item = journeys.get(case, {})
        if item.get("status") != "PASS" or item.get("environment") != "installed-macos":
            raise ReleaseError(f"missing real update evidence: {case}")
        path = resolved_child(root, item.get("file"), case)
        if (path in paths or not path.stat().st_size
                or sha256_file(path) != require_sha256(item.get("sha256"), case)):
            raise ReleaseError(f"invalid update evidence: {case}")
        evidence = load_json(path)
        if (evidence.get("case") != case or evidence.get("status") != "PASS"
                or evidence.get("environment") != "installed-macos"
                or evidence.get("manifestSha256") != subject["manifestSha256"]
                or evidence.get("appcastSha256") != record["appcastSha256"]
                or evidence.get("targetBuild") != target):
            raise ReleaseError(f"wrong candidate or case in update evidence: {case}")
        paths.add(path)
