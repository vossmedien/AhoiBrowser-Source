"""Explain expensive Chromium profile transitions without printing GN values."""
import re
import sys
from pathlib import Path

EXPENSIVE = {
    "is_component_build", "is_debug", "is_official_build", "use_lld",
    "proprietary_codecs", "ffmpeg_branding", "enable_widevine",
    "enable_ahoi_ubo_classic", "symbol_level", "blink_symbol_level",
    "v8_symbol_level", "target_cpu", "target_os", "chrome_pgo_phase",
}


def values(path):
    # Both Ahoi profiles use simple, one-line literal assignments.
    result = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r'\s*(\w+)\s*=\s*("[^"]*"|[^#\s]+)\s*(?:#.*)?', raw)
        if match and match[1] in EXPENSIVE:
            result[match[1]] = match[2]
    return result


def changes(previous, requested):
    if not previous.is_file():
        return []
    old, new = values(previous), values(requested)
    return sorted(k for k in EXPENSIVE if old.get(k) != new.get(k))


if __name__ == "__main__":
    keys = changes(Path(sys.argv[1]), Path(sys.argv[2]))
    if keys:
        print("warning: GN_PROFILE_SWITCH_REQUIRED – potenziell fast vollständiger Neubau "
              f"wegen Änderungen an {', '.join(keys)}. Builds mit gleichem Profil bündeln.",
              file=sys.stderr)
