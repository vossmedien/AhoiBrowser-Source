#!/usr/bin/env python3
"""Offline, deliberately narrow conversion of the pinned desktop filter snapshot."""

import hashlib
import io
import json
from pathlib import Path
import re
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[3]
SOURCES = {
    **{f"ublock-{name}": f"assets/ublock/{name}.min.txt"
       for name in ("filters", "badware", "privacy", "unbreak", "quick-fixes")},
    "easylist": "assets/thirdparties/easylist/easylist.txt",
    "easyprivacy": "assets/thirdparties/easylist/easyprivacy.txt",
    "urlhaus-1": "assets/thirdparties/urlhaus-filter/urlhaus-filter-online.txt",
}
LABEL = r"[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?"
HOST = re.compile(rf"(?:{LABEL}\.)+{LABEL}")
DOMAIN = re.compile(r"\|\|([a-z0-9.-]+)\^(?:\$all)?")
MAX_BYTES = 24 * 1024 * 1024


def verified_archive(path, pin):
    if path.stat().st_size != pin["size"]:
        raise ValueError("unexpected archive size")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != pin["sha256"]:
        raise ValueError("unexpected archive digest")
    return zipfile.ZipFile(io.BytesIO(data))


def hosts(sources):
    candidates = set()
    exempt = set()
    for name, lines in sources.items():
        depth = 0
        for line in lines:
            if line.startswith("!#if "):
                depth += 1
            if line.startswith("!#endif"):
                depth -= 1
                if depth < 0:
                    raise ValueError(f"unmatched endif in {name}")
            if line.startswith(("!", "[")):
                continue
            # Drop a whole host rule even for a scoped or conditional exception.
            # No attempt to execute uBO scripts or translate arbitrary regexes.
            if line.startswith("@@") or "badfilter" in line:
                for host in HOST.findall(line.lower()):
                    exempt.add(host)
                continue
            if depth:
                continue
            match = DOMAIN.fullmatch(line)
            if match:
                host = match[1]
            elif name == "urlhaus-1":
                host = line
            else:
                continue
            if len(host) <= 253 and HOST.fullmatch(host):
                candidates.add(host)
        if depth:
            raise ValueError(f"unterminated condition in {name}")

    def suffixes(host):
        parts = host.split(".")
        return (".".join(parts[i:]) for i in range(len(parts) - 1))

    parents = {suffix for host in exempt for suffix in suffixes(host)}
    return sorted(host for host in candidates if host not in parents
                  and exempt.isdisjoint(suffixes(host)))


def rule(host):
    # IPv4 literals never authorize suffix matching on another hostname.
    prefix = "" if host.replace(".", "").isdigit() else r"([a-z0-9.-]+\.)?"
    pattern = "^https?://" + prefix + host.replace(".", r"\.") + "[/:]"
    return {"trigger": {"url-filter": pattern, "load-type": ["third-party"],
                        "resource-type": ["image", "style-sheet", "script", "font",
                                          "media", "raw", "svg-document"]},
            "action": {"type": "block"}}


def generate(archive, destination):
    metadata = json.loads(archive.read("assets/assets.json"))
    sources = {}
    for name, member in SOURCES.items():
        entry = metadata[name]
        if (entry.get("off") or entry["content"] != "filters"
                or member not in entry["contentURL"]):
            raise ValueError(f"unapproved filter source {name}")
        sources[name] = archive.read(member).decode("utf-8").splitlines()
    domains = hosts(sources)
    if not 1 <= len(domains) <= 120000:
        raise ValueError("empty or oversized filter set")
    payload = json.dumps([rule(host) for host in domains], separators=(",", ":")).encode()
    if len(payload) > MAX_BYTES:
        raise ValueError("filter resource exceeds size budget")
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        path = Path(temp) / destination.name
        path.write_bytes(payload)
        path.replace(destination)
    print(f"Ahoi Content Blocker: {len(domains)} rules, {len(payload)} bytes, "
          f"sha256={hashlib.sha256(payload).hexdigest()}")


if __name__ == "__main__":
    pins = json.loads((ROOT / "config/third-party-pins.json").read_text())
    pin = pins["dependencies"]["uBlockOriginClassic"]
    if pin["version"] != "1.74.0":
        raise SystemExit("review filter sources and notices before changing uBO version")
    with verified_archive(Path(sys.argv[1]), pin["archive"]) as archive:
        generate(archive, Path(sys.argv[2]))
        Path(sys.argv[2]).with_suffix(".cc0.txt").write_bytes(
            archive.read("assets/thirdparties/urlhaus-filter/LICENSE.md"))
