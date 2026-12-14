"""Verify the receipt for temporary dependency build workarounds."""

from __future__ import annotations

import pathlib
from collections.abc import Callable


def verify(
    out_dir: pathlib.Path,
    *,
    root: pathlib.Path,
    chromium_src: pathlib.Path,
    load_json: Callable[[pathlib.Path], object],
    output: Callable[..., str],
    sha256: Callable[[pathlib.Path], str],
) -> list[dict]:
    config = load_json(root / "config/dependency-build-workarounds.json")
    if config.get("schemaVersion") != 3:
        raise SystemExit("unsupported dependency build workaround schema")
    workaround_keys = (
        "chromiumRustDepfileSpacePaths",
        "v8InspectorProtocolRelativeDepfilePaths",
    )
    workarounds = [config[key] for key in workaround_keys]
    receipt_names = {item["receiptName"] for item in workarounds}
    if len(receipt_names) != 1:
        raise SystemExit("dependency build workaround receipt names differ")
    receipt = load_json(out_dir / receipt_names.pop())
    if receipt.get("schemaVersion") != 3:
        raise SystemExit("dependency build workaround receipt schema mismatch")
    if receipt.get("phases") != ["gn gen", "autoninja"]:
        raise SystemExit("dependency build workaround phases mismatch")
    receipt_entries = receipt.get("workarounds")
    if not isinstance(receipt_entries, list):
        raise SystemExit("dependency build workaround receipt entries missing")
    if len(receipt_entries) != len(workarounds):
        raise SystemExit("dependency build workaround receipt entry mismatch")
    entries_by_id = {
        entry.get("workaroundId"): entry
        for entry in receipt_entries
        if isinstance(entry, dict)
    }
    if len(entries_by_id) != len(workarounds):
        raise SystemExit("dependency build workaround receipt entry mismatch")

    verified = []
    for workaround in workarounds:
        mode = workaround.get("mode")
        if mode not in {"apply", "upstream"}:
            raise SystemExit(
                f'dependency build workaround mode is invalid: {workaround["id"]}'
            )
        if mode == "apply":
            patch = root / workaround["patchPath"]
            if sha256(patch) != workaround["patchSha256"]:
                raise SystemExit(
                    f'dependency build workaround patch mismatch: {workaround["id"]}'
                )

        dependency = (chromium_src / workaround["dependencyPath"]).resolve()
        actual_commit = output("git", "rev-parse", "HEAD", cwd=dependency)
        if actual_commit != workaround["upstreamCommit"]:
            raise SystemExit(
                f'dependency build workaround commit mismatch: {workaround["id"]}'
            )
        target = dependency / workaround["targetPath"]
        if sha256(target) != workaround["targetSha256"]:
            raise SystemExit(
                f'dependency build workaround target mismatch: {workaround["id"]}'
            )
        status_args = ["git", "status", "--porcelain"]
        if dependency == chromium_src.resolve():
            status_args.extend(["--", workaround["targetPath"]])
        if output(*status_args, cwd=dependency):
            raise SystemExit(
                f'dependency build workaround target dirty: {workaround["id"]}'
            )

        entry = entries_by_id.get(workaround["id"])
        if entry is None:
            raise SystemExit(
                f'dependency build workaround receipt missing: {workaround["id"]}'
            )
        expected_entry = {
            "workaroundId": workaround["id"],
            "mode": mode,
            "dependency": workaround["dependency"],
            "upstreamCommit": workaround["upstreamCommit"],
            "targetPath": workaround["targetPath"],
        }
        if mode == "apply":
            expected_entry.update(
                {
                    "upstreamFixCommit": workaround["upstreamFixCommit"],
                    "patchPath": workaround["patchPath"],
                    "patchSha256": workaround["patchSha256"],
                    "originalTargetSha256": workaround["targetSha256"],
                    "restoredByteForByte": True,
                    "sourceMtimePreserved": True,
                }
            )
        else:
            expected_entry.update(
                {
                    "upstreamFixCommit": workaround["upstreamFixCommit"],
                    "targetSha256": workaround["targetSha256"],
                    "upstreamVerificationText": workaround[
                        "upstreamVerificationText"
                    ],
                    "upstreamVerified": True,
                }
            )
        for key, expected in expected_entry.items():
            if entry.get(key) != expected:
                raise SystemExit(
                    "dependency build workaround receipt mismatch: "
                    f'{workaround["id"]}.{key}'
                )
        if mode == "apply":
            patched_target_sha = entry.get("patchedTargetSha256")
            if not patched_target_sha:
                raise SystemExit(
                    f'dependency workaround patched SHA missing: {workaround["id"]}'
                )
            if patched_target_sha == workaround["targetSha256"]:
                raise SystemExit(
                    f'dependency workaround patch was a no-op: {workaround["id"]}'
                )
            verified.append(
                {
                    "id": workaround["id"],
                    "mode": mode,
                    "dependency": workaround["dependency"],
                    "upstreamCommit": workaround["upstreamCommit"],
                    "upstreamFixCommit": workaround["upstreamFixCommit"],
                    "patchPath": workaround["patchPath"],
                    "patchSha256": workaround["patchSha256"],
                    "targetPath": workaround["targetPath"],
                    "targetSha256": workaround["targetSha256"],
                    "patchedTargetSha256": patched_target_sha,
                    "restoredByteForByte": True,
                    "sourceMtimePreserved": True,
                }
            )
        else:
            verified.append(
                {
                    "id": workaround["id"],
                    "mode": mode,
                    "dependency": workaround["dependency"],
                    "upstreamCommit": workaround["upstreamCommit"],
                    "upstreamFixCommit": workaround["upstreamFixCommit"],
                    "targetPath": workaround["targetPath"],
                    "targetSha256": workaround["targetSha256"],
                    "upstreamVerificationText": workaround[
                        "upstreamVerificationText"
                    ],
                    "upstreamVerified": True,
                }
            )
    return verified
