#!/usr/bin/env python3
# Copyright 2026 The AhoiBrowser Authors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Loopback-only fixture for the DRM Safari handoff (V1.3, ADR 0014).

http://127.0.0.1 is a secure context, so EME is available without the HTTPS
fixture's test CA. Pages:

  /protected-key-system.html  asks for Widevine, then appends a CENC-protected
                              MP4 through MediaSource; Ahoi has no key system
                              for it (the notice must appear)
  /h264-key-system.html       asks for Widevine, then plays the clear H.264/AAC
                              MP4 (it plays in Ahoi: no notice)
  /probe-only.html            asks for Widevine only, like YouTube does
                              (no protected media: no notice)
  /sample.mp4                 the deterministic H.264/AAC clip of the E2E fixture
  /protected.mp4              the same clip, CENC-encrypted (cenc-aes-ctr) with
                              a pssh box, as a DRM packager ships it

Usage: python3 fixtures/e2e/drm_handoff/serve.py [--port 8765]
"""

from __future__ import annotations

import argparse
import base64
import http.server
import pathlib
import struct

ASSETS = pathlib.Path(__file__).resolve().parents[1] / "assets"
ASSET = ASSETS / "h264-aac.mp4.b64"
PROTECTED_ASSET = ASSETS / "h264-aac-cenc.mp4.b64"
# W3C Common PSSH system ID and the key ID the protected asset was encrypted
# with; FFmpeg writes tenc/senc but no pssh box, which packagers add.
COMMON_SYSTEM_ID = bytes.fromhex("1077efecc0b24d02ace33c1e52e2fb4b")
KEY_ID = bytes.fromhex("a0a1a2a3a4a5a6a7a8a9aaabacadaeaf")

PROBE = """
const out = document.querySelector('#result');
const log = (line) => { out.textContent += line + '\\n'; };
async function probe() {
  try {
    await navigator.requestMediaKeySystemAccess('com.widevine.alpha', [{
      initDataTypes: ['cenc'],
      videoCapabilities: [{contentType: 'video/mp4; codecs="avc1.42c00c"'}],
    }]);
    log('key system: granted');
  } catch (error) {
    log('key system: ' + error.name);
  }
}
"""

PAGES = {
    "/h264-key-system.html": (
        "H.264 and key system",
        """<video id="video" controls muted width="480"></video>
<pre id="result"></pre>
<script>""" + PROBE + """
probe().then(() => {
  const video = document.querySelector('#video');
  video.onerror = () => log('media error: ' + video.error.code);
  video.oncanplay = () => log('media: can play');
  video.src = '/sample.mp4';
  video.play().catch((error) => log('play: ' + error.name));
});
</script>""",
    ),
    "/protected-key-system.html": (
        "Protected video and key system",
        """<video id="video" controls muted width="480"></video>
<pre id="result"></pre>
<script>""" + PROBE + """
probe().then(async () => {
  const video = document.querySelector('#video');
  video.onencrypted = (event) => log('encrypted: ' + event.initDataType);
  video.onerror = () => log('media error: ' + video.error.code);
  const source = new MediaSource();
  video.src = URL.createObjectURL(source);
  await new Promise((resolve) => source.onsourceopen = resolve);
  const buffer = source.addSourceBuffer(
      'video/mp4; codecs="avc1.42c00c, mp4a.40.2"');
  const bytes = await (await fetch('/protected.mp4')).arrayBuffer();
  buffer.appendBuffer(bytes);
  video.play().catch((error) => log('play: ' + error.name));
});
</script>""",
    ),
    "/probe-only.html": (
        "Key-system probe only",
        """<pre id="result"></pre>
<script>""" + PROBE + """
probe();
</script>""",
    ),
}


def page(title: str, body: str) -> bytes:
    return (
        "<!doctype html><html lang=en><meta charset=utf-8>"
        f"<title>{title}</title><h1>{title}</h1>{body}</html>"
    ).encode()


def with_pssh(mp4: bytes) -> bytes:
    """Appends a version-1 pssh box for KEY_ID to the top-level moov box."""
    pssh_body = (b"\x01\x00\x00\x00" + COMMON_SYSTEM_ID +
                 struct.pack(">I", 1) + KEY_ID + struct.pack(">I", 0))
    pssh = struct.pack(">I", 8 + len(pssh_body)) + b"pssh" + pssh_body
    offset = 0
    while offset < len(mp4):
        size, kind = struct.unpack(">I4s", mp4[offset:offset + 8])
        if kind == b"moov":
            moov = struct.pack(">I", size + len(pssh)) + mp4[offset + 4:offset + size]
            return mp4[:offset] + moov + pssh + mp4[offset + size:]
        offset += size
    raise ValueError("no moov box")


class Handler(http.server.BaseHTTPRequestHandler):
    media = b""
    protected_media = b""

    def do_GET(self) -> None:  # noqa: N802 (http.server API)
        path = self.path.split("?", 1)[0]
        if path in PAGES:
            self._send(page(*PAGES[path]), "text/html; charset=utf-8")
        elif path == "/sample.mp4":
            self._send(self.media, "video/mp4")
        elif path == "/protected.mp4":
            self._send(self.protected_media, "video/mp4")
        else:
            self.send_error(404)

    def _send(self, body: bytes, content_type: str) -> None:
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    Handler.media = base64.b64decode(ASSET.read_text())
    Handler.protected_media = with_pssh(
        base64.b64decode(PROTECTED_ASSET.read_text()))
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"http://127.0.0.1:{args.port}/protected-key-system.html", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
