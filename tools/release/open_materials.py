"""Public, candidate-bound source and notice archives for open Ahoi releases."""

from __future__ import annotations

import json
import os
import pathlib
import re
import stat
import tempfile
import zipfile

from .common import ReleaseError, atomic_write_json, run, sha256_file


_OPEN_CODEC_REQUIREMENTS = {
    "proprietary_codecs": "false",
    "ffmpeg_branding": '"Chromium"',
    "enable_widevine": "false",
    "enable_ahoi_ubo_classic": "false",
}


def _inside(child: pathlib.Path, parent: pathlib.Path, name: str) -> pathlib.Path:
    if child.is_symlink() or any(item.is_symlink() for item in child.parents if item != parent.parent and parent in item.parents):
        raise ReleaseError(f"{name} cannot use linked input")
    resolved = child.resolve()
    try:
        resolved.relative_to(parent.resolve())
    except ValueError as error:
        raise ReleaseError(f"{name} must be inside its declared root") from error
    return resolved


def _git_files(root: pathlib.Path) -> tuple[str, tuple[pathlib.Path, ...]]:
    root = root.resolve()
    if not root.is_dir() or root.is_symlink():
        raise ReleaseError("public source root is missing or invalid")
    if run(["git", "-C", str(root), "status", "--porcelain"]).stdout:
        raise ReleaseError("public source candidate must have a clean Git worktree")
    revision = run(["git", "-C", str(root), "rev-parse", "HEAD"]).stdout.decode().strip()
    if len(revision) != 40 or any(c not in "0123456789abcdef" for c in revision):
        raise ReleaseError("public source candidate has no canonical Git revision")
    names = run(["git", "-C", str(root), "ls-files", "-z"]).stdout.split(b"\0")
    files = []
    for raw in names:
        if not raw:
            continue
        try:
            relative = pathlib.PurePosixPath(raw.decode("utf-8"))
        except UnicodeDecodeError as error:
            raise ReleaseError("public source filename is not UTF-8") from error
        if relative.is_absolute() or ".." in relative.parts:
            raise ReleaseError("public source Git index contains an unsafe path")
        path = _inside(root.joinpath(*relative.parts), root, "public source file")
        if not path.is_file() or path.is_symlink():
            raise ReleaseError(f"public source contains an invalid tracked file: {relative}")
        files.append(path)
    if not files:
        raise ReleaseError("public source candidate contains no tracked files")
    return revision, tuple(sorted(files, key=lambda item: item.relative_to(root).as_posix()))


def _zip_info(name: str, mode: int) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    info.external_attr = (stat.S_IFREG | (mode & 0o777)) << 16
    return info


def _write_zip(destination: pathlib.Path, entries: dict[str, pathlib.Path | bytes]) -> None:
    if not entries:
        raise ReleaseError("archive entries must be unique and non-empty")
    destination.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary_name = tempfile.mkstemp(prefix=f".{destination.name}.", dir=destination.parent)
    os.close(descriptor)
    temporary = pathlib.Path(temporary_name)
    try:
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            for name, value in sorted(entries.items()):
                if name.startswith("/") or ".." in pathlib.PurePosixPath(name).parts:
                    raise ReleaseError("archive entry is unsafe")
                if isinstance(value, pathlib.Path):
                    if not value.is_file() or value.is_symlink():
                        raise ReleaseError(f"archive input is invalid: {value}")
                    payload = value.read_bytes()
                    mode = value.stat().st_mode
                else:
                    payload, mode = value, 0o644
                archive.writestr(_zip_info(name, mode), payload)
        os.replace(temporary, destination)
    finally:
        if temporary.exists():
            temporary.unlink()


def _required_materials(root: pathlib.Path, source_inputs: pathlib.Path) -> tuple[pathlib.Path, tuple[pathlib.Path, ...]]:
    root = root.resolve()
    notices = _inside(root / "Third-Party-Notices.txt", root, "third-party notices")
    licenses = _inside(root / "licenses", root, "license evidence")
    source_inputs = _inside(source_inputs, root, "source input record")
    if not notices.is_file() or notices.stat().st_size == 0:
        raise ReleaseError("third-party notices are required")
    if not licenses.is_dir() or licenses.is_symlink():
        raise ReleaseError("license evidence directory is required")
    if not source_inputs.is_file() or source_inputs.stat().st_size == 0:
        raise ReleaseError("source input record is required")
    try:
        evidence = json.loads(source_inputs.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ReleaseError("source input record is invalid JSON") from error
    if not isinstance(evidence, dict) or not evidence or any(
        value.strip().upper() in {"NOASSERTION", "NONE", "UNKNOWN"}
        for value in _strings(evidence)
    ):
        raise ReleaseError("source input record has unresolved license evidence")
    files = tuple(sorted((path for path in licenses.rglob("*") if path.is_file()), key=lambda item: item.relative_to(licenses).as_posix()))
    if not files or any(path.is_symlink() or path.stat().st_size == 0 for path in files):
        raise ReleaseError("license evidence is empty or invalid")
    return notices, files


def _strings(value: object):
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for key, item in value.items():
            yield from _strings(key)
            yield from _strings(item)
    elif isinstance(value, list):
        for item in value:
            yield from _strings(item)


def _verify_open_codec(source_root: pathlib.Path) -> None:
    profile = source_root / "config/build/ahoi-public-release.gn"
    if not profile.is_file():
        raise ReleaseError("public open-codec build profile is missing")
    text = profile.read_text(encoding="utf-8")
    for name, expected in _OPEN_CODEC_REQUIREMENTS.items():
        assignments = re.findall(rf"(?m)^\s*{name}\s*=\s*([^#\n]+)", text)
        if [value.strip() for value in assignments] != [expected]:
            raise ReleaseError(f"public build profile does not enforce {name} = {expected}")


def create_open_release_materials(
    *,
    public_source: pathlib.Path,
    materials_root: pathlib.Path,
    source_inputs: pathlib.Path,
    output_dir: pathlib.Path,
    version: str,
    build_number: str,
) -> dict:
    """Create source and notice archives linked to one clean public Git candidate.

    ``source_inputs`` is the candidate-specific dependency/source record produced
    by the build.  The caller may publish only the files named in the receipt.
    """
    if not re.fullmatch(r"[0-9]+(?:[.][0-9]+){2}", version) or not re.fullmatch(r"[1-9][0-9]*", build_number):
        raise ReleaseError("release version or build number is invalid")
    if public_source.is_symlink() or materials_root.is_symlink():
        raise ReleaseError("release roots cannot be symlinks")
    public_source = public_source.resolve()
    output_dir = output_dir.resolve()
    if output_dir == public_source or public_source in output_dir.parents:
        raise ReleaseError("material output must be outside the public source tree")
    revision, source_files = _git_files(public_source)
    _verify_open_codec(public_source)
    meta = json.loads((public_source / "config/version.json").read_bytes())
    if (meta["marketingVersion"], meta["buildNumber"]) != (version, build_number):
        raise ReleaseError("source version and build differ from candidate")
    notices, license_files = _required_materials(materials_root, source_inputs)

    inputs = json.loads(source_inputs.read_bytes())
    if (inputs.get("sourceCommit") != revision or
            inputs.get("gnArgsSha256") != sha256_file(public_source / "config/build/ahoi-public-release.gn")):
        raise ReleaseError("dependency record does not match candidate source or build profile")
    prefix = f"AhoiBrowser-{version}"
    source_archive = output_dir / f"{prefix}-source.zip"
    notices_archive = output_dir / f"{prefix}-notices.zip"
    source_entries = {
        f"{prefix}/{path.relative_to(public_source).as_posix()}": path
        for path in source_files
    }
    _write_zip(source_archive, source_entries)
    source_offer = _inside(materials_root / "SOURCE.md", materials_root, "source offer")
    if not source_offer.is_file() or not source_offer.stat().st_size:
        raise ReleaseError("missing corresponding source offer")
    notice_entries: dict[str, pathlib.Path | bytes] = {
        "LICENSE": public_source / "LICENSE",
        "NOTICE": public_source / "NOTICE",
        "SOURCE.md": source_offer,
        "Source-Inputs.json": source_inputs,
        "Third-Party-Notices.txt": notices,
    }
    if not all(isinstance(value, pathlib.Path) and value.is_file() for value in (notice_entries["LICENSE"], notice_entries["NOTICE"])):
        raise ReleaseError("public source LICENSE and NOTICE are required")
    licenses_root = (materials_root / "licenses").resolve()
    for path in license_files:
        notice_entries[f"licenses/{path.relative_to(licenses_root).as_posix()}"] = path
    _write_zip(notices_archive, notice_entries)
    receipt = {
        "schemaVersion": 1,
        "kind": "open-release-materials",
        "candidate": {
            "version": version,
            "buildNumber": build_number,
            "publicGitRevision": revision,
            "openCodecProfile": "config/build/ahoi-public-release.gn",
        },
        "sourceArchive": {"file": source_archive.name, "sha256": sha256_file(source_archive)},
        "noticesArchive": {"file": notices_archive.name, "sha256": sha256_file(notices_archive)},
        "sourceInputs": {"file": source_inputs.name, "sha256": sha256_file(source_inputs)},
        "thirdPartyNotices": {"file": notices.name, "sha256": sha256_file(notices)},
        "licenseEvidence": [
            {"file": path.relative_to(licenses_root).as_posix(), "sha256": sha256_file(path)}
            for path in license_files
        ],
    }
    receipt_path = output_dir / f"{prefix}-materials.json"
    atomic_write_json(receipt_path, receipt)
    return receipt
