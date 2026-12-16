"""Validate Chromium credits as evidence, without turning them into an SBOM."""

from __future__ import annotations

import pathlib
from typing import Any

from .common import ReleaseError, load_json, require_sha256, sha256_file


def _object(value: object, name: str, keys: set[str]) -> dict[str, Any]:
    if not isinstance(value, dict) or set(value) != keys:
        raise ReleaseError(f"{name} has an invalid shape")
    return value


def _entries(value: object, name: str) -> list[dict[str, Any]]:
    if not isinstance(value, list) or not value:
        raise ReleaseError(f"{name} must contain entries")
    return value


def _entry(value: object, name: str) -> dict[str, Any]:
    entry = _object(value, name, {"name", "sourceReference", "licenseFile", "sha256"})
    for field in ("name", "sourceReference", "licenseFile"):
        if not isinstance(entry[field], str) or not entry[field]:
            raise ReleaseError(f"{name}.{field} must be non-empty")
    if pathlib.PurePosixPath(entry["licenseFile"]).name != entry["licenseFile"]:
        raise ReleaseError(f"{name}.licenseFile must be a filename")
    require_sha256(entry["sha256"], f"{name}.sha256")
    return entry


def validate_chromium_credits_inventory(
    *,
    about_credits_html: pathlib.Path,
    credits_index: pathlib.Path,
    chromium_metadata: pathlib.Path,
    license_matches: pathlib.Path,
    licenses_root: pathlib.Path,
    dependency_file: pathlib.Path | None = None,
) -> dict[str, object]:
    """Bind the built `about:credits` document to its extracted license archive.

    This verifies only that the Chromium credits extraction is internally
    consistent. It deliberately reports, rather than resolves, source-path
    ambiguities.  Credits are not a declaration of shipped components,
    suppliers, or SPDX license conclusions.
    """
    if not about_credits_html.is_file() or about_credits_html.stat().st_size == 0:
        raise ReleaseError("built about_credits.html is required")
    if not licenses_root.is_dir() or licenses_root.is_symlink():
        raise ReleaseError("Chromium license archive is required")
    index = _object(load_json(credits_index), "credits index", {"sourceSha256", "entries"})
    metadata = _object(load_json(chromium_metadata), "Chromium metadata", {"sourceSha256", "entries"})
    matches = _object(
        load_json(license_matches),
        "credits match evidence",
        {
            "ambiguous", "candidateSourcesSha256", "combined", "creditsIndexSha256",
            "creditsSha256", "files", "matching", "readmeEvidence", "scope", "verifiedCredits",
        },
    )
    about_hash = sha256_file(about_credits_html)
    if any(value != about_hash for value in (index["sourceSha256"], metadata["sourceSha256"], matches["creditsSha256"])):
        raise ReleaseError("credits evidence is not bound to the supplied about_credits.html")
    if matches["creditsIndexSha256"] != sha256_file(credits_index):
        raise ReleaseError("credits match evidence is not bound to the credits index")
    if matches["candidateSourcesSha256"] != sha256_file(chromium_metadata):
        raise ReleaseError("credits match evidence is not bound to Chromium metadata")
    for value, name in ((index["sourceSha256"], "credits index source hash"), (metadata["sourceSha256"], "metadata source hash"), (matches["creditsSha256"], "credits hash")):
        require_sha256(value, name)
    indexed = [_entry(item, f"credits index entry {number}") for number, item in enumerate(_entries(index["entries"], "credits index"), start=1)]
    raw_metadata = _entries(metadata["entries"], "Chromium metadata")
    if len(indexed) != len(raw_metadata) or matches["verifiedCredits"] != len(indexed):
        raise ReleaseError("credits evidence has an incomplete entry count")
    seen = set()
    for number, (credit, raw) in enumerate(zip(indexed, raw_metadata), start=1):
        record = _object(raw, f"Chromium metadata entry {number}", {"name", "sourceReference", "licenseFile", "sha256", "sourceRecords"})
        if {key: record[key] for key in credit} != credit:
            raise ReleaseError("credits index and Chromium metadata diverge")
        if credit["licenseFile"] in seen:
            raise ReleaseError("credits index repeats a license filename")
        seen.add(credit["licenseFile"])
        license_path = licenses_root / credit["licenseFile"]
        if not license_path.is_file() or license_path.is_symlink() or sha256_file(license_path) != credit["sha256"]:
            raise ReleaseError(f"credits license archive does not match {credit['licenseFile']}")
    if not isinstance(matches["ambiguous"], list) or not isinstance(matches["combined"], dict) or not isinstance(matches["files"], dict):
        raise ReleaseError("credits match evidence has invalid mappings")
    ambiguities = []
    for number, ambiguity in enumerate(matches["ambiguous"], start=1):
        item = _object(ambiguity, f"ambiguous credits entry {number}", {"credit", "name", "paths"})
        if item["credit"] not in seen or not isinstance(item["paths"], list) or len(item["paths"]) < 2:
            raise ReleaseError("credits ambiguity record is invalid")
        if any(not isinstance(path, str) or not path or path.startswith("/") or ".." in pathlib.PurePosixPath(path).parts for path in item["paths"]):
            raise ReleaseError("credits ambiguity contains an unsafe source path")
        ambiguities.append(item)
    for credit, digest in matches["combined"].items():
        if credit not in seen:
            raise ReleaseError("combined credits evidence names an unknown credit")
        require_sha256(digest, f"combined credits {credit}")
    if matches["scope"] != "Credits, not a declaration of shipped components or supplier identity":
        raise ReleaseError("credits evidence scope was broadened")
    dependency_coverage = None
    resolved_ambiguities = []
    unresolved_ambiguities = ambiguities
    if dependency_file is not None:
        if not dependency_file.is_file() or dependency_file.stat().st_size == 0:
            raise ReleaseError("about credits dependency file is required")
        dependencies = dependency_file.read_text(encoding="utf-8")
        resolved_ambiguities = []
        unresolved_ambiguities = []
        for item in ambiguities:
            present = [path for path in item["paths"] if f"/src/{path}/" in dependencies]
            if len(present) == 1:
                resolved_ambiguities.append({"credit": item["credit"], "name": item["name"], "path": present[0]})
            elif present:
                unresolved_ambiguities.append(item)
            else:
                raise ReleaseError("about credits dependency file has no source path for " + item["credit"])
        dependency_coverage = {"file": dependency_file.name, "sha256": sha256_file(dependency_file)}
    return {
        "aboutCreditsSha256": about_hash,
        "creditsCount": len(indexed),
        "combinedCreditsCount": len(matches["combined"]),
        "resolvedAmbiguities": tuple(resolved_ambiguities),
        "ambiguous": tuple(unresolved_ambiguities),
        "dependencyCoverage": dependency_coverage,
        "status": "evidence-only",
    }
