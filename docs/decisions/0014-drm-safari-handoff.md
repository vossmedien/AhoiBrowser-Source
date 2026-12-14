# ADR 0014: Protected (DRM) video hands off to Safari; H.264/AAC play in Ahoi

Status: accepted 2026-11-09 (user decision: Ahoi does not solve Widevine
itself; DRM streams open in Safari through a built-in routing), amended
2026-11-12 (user decision: H.264/AAC are compiled into the Ahoi builds). Plan
[`docs/plans/2026-11-09-funktionsluecken-umsetzung.md`](../plans/2026-11-09-funktionsluecken-umsetzung.md),
project V1, and
[`docs/plans/2026-11-12-fahrplan-ardia-crest.md`](../plans/2026-11-12-fahrplan-ardia-crest.md),
decision E1 (issue #57).

This record holds two separate decisions. Proprietary codecs and Widevine are
independent: the codecs are two GN build switches, Widevine is a licensed
content decryption module with its own agreement. Until 12 November 2026 the
record treated them as one "off" decision.

## Context

On 9 November 2026 all build profiles set `proprietary_codecs = false`; the
`widevine` feature gate is off and the `widevine-mla` external gate is
`blocked-entitlement` (`config/feature-gates.json`,
`config/external-gates.json`). Netflix, Disney+, Spotify Web and H.264-only
video therefore could not play in Ahoi. The only way out was the manual command
bar action "In anderem Browser öffnen …" (`ahoi/browser/media_handoff/`), which
lists installed browsers and hands over the sanitized page address after an
explicit choice.

H.264 video with AAC audio is the common format of ordinary, unprotected web
video (X, Reddit, news sites, plain MP4 files). Handing those pages to Safari
made Ahoi fail at everyday browsing for a reason unrelated to DRM. ARDIA, Crest
and Helium ship with the codecs enabled
(`docs/analysen/2026-11-12-ardia-vergleich-und-fahrplan.md` §8 E1).

## Decision 1: H.264/AAC are enabled in the Ahoi builds

- The four Ahoi profiles `config/build/ahoi-dev.gn`, `ahoi-full-dev.gn`,
  `ahoi-release.gn` and `ahoi-full-release.gn` set `proprietary_codecs = true`
  and `ffmpeg_branding = "Chrome"`, so that Ahoi plays H.264 video and AAC
  audio itself. This is build configuration; no candidate has been built or
  run with it yet.
- `config/build/upstream-release.gn` keeps the Chromium defaults. It is the
  unmodified upstream control for performance and bundle comparisons, not an
  Ahoi product build.
- The build switches do not grant patent rights. By the user decision below,
  internal candidates may contain the codecs; that is not a result of the
  review. Public distribution requires the written H.264/AAC patent and
  distribution assessment first. That review is the open `proprietary-codecs`
  gate in `config/external-gates.json`, part of G-LEGAL (issue #46). It has to
  cover everything `proprietary_codecs = true` enables in the built candidate,
  which may be more than H.264 and AAC (for example platform HEVC decoding or
  H.264 in WebRTC); that list is not yet established from a build.
- Runtime proof is bound to the next installed candidate (the build of issue
  #56): `MediaSource.isTypeSupported('video/mp4; codecs="avc1.42E01E, mp4a.40.2"')`
  is `true`, and an H.264/AAC MP4 plays with picture and sound.

## Decision 2: Widevine stays off; protected video hands off to Safari

- Ahoi ships no Widevine CDM. The `widevine` feature gate stays off, the
  `widevine-mla` gate stays `blocked-entitlement` and is not on the plan.
- Ahoi detects, per tab, that a page needs protected playback it cannot
  provide. Two signals count: a shipped, editable list of known DRM services
  (for example Netflix, Disney+, Prime Video, Spotify Web), and a media element
  that meets protected media without MediaKeys, or fails with an
  unsupported-codec error, after the page asked for a key system Ahoi lacks.
  A key-system probe alone does not count, because many sites (YouTube among
  them) probe Widevine without needing it. Detection
  reads only these signals and the page origin; no page content leaves the
  renderer.
- On detection Ahoi shows a non-modal notice in the tab offering "In Safari
  öffnen", "Immer für diese Website" and "Nicht mehr fragen". The notice was
  specified on 9 November as "Diese Seite braucht DRM/H.264. In Safari
  öffnen?"; since Decision 1, H.264 alone is no longer a reason for it, and the
  text names protected video only (see below).
- "Immer für diese Website" stores a host rule. Following a link or typing an
  address that matches the rule opens Safari directly. The rule list is visible
  and editable in Settings next to link routing and is device-local.
- The handoff keeps the existing boundary of `media_handoff`: only the address,
  never cookies, credentials, userinfo or playback position; a private window
  warns before leaving the private session.
- Safari is the default target. If Safari is unavailable, the existing chooser
  offers the other installed browsers.

## Consequences of Decision 1 for the handoff (resolved 13 November 2026, issue #87)

- With H.264/AAC compiled in, a protected avc1/mp4a stream no longer raised
  `kAhoiMediaUnsupported`, so a DRM service that is not on the shipped list
  showed no notice (observed at candidate `94cbc6ce`).
- The second signal no longer depends on a codec: patch 0115 also counts
  `kAhoiEncryptedMediaWithoutKeys` when a media element meets protected media
  (its `encrypted` event) while it has no MediaKeys. A rejected key-system
  request together with that signal, or with the remaining
  `kAhoiMediaUnsupported`, shows the notice. Clear H.264 after a key-system
  probe and a probe alone show none.
- The notice reads "Diese Seite braucht geschütztes Video (DRM). In Safari
  öffnen?". The fixture `fixtures/e2e/drm_handoff/serve.py` serves a
  CENC-protected stream (`/protected-key-system.html`) as the positive case and
  clear H.264 (`/h264-key-system.html`) as a negative case; `MEDIA-01` and
  V1-AK3 describe the protected case.
- Known limits: a player that probes Widevine in vain, sets MediaKeys only in
  its `encrypted` handler and then plays with Clear Key still shows the notice;
  a page that attaches no media after the rejected key-system request shows
  none.

## User decision (9 November 2026)

The Safari handoff replaces the release criteria `DRM-01`, `DRM-02` and
Definition of Done 17 of the master contract (gate G-DRM in the plan). Ahoi does
not have to play Netflix or other Widevine services itself; it must detect such
pages and hand them off to Safari as described above (plan project V1).
Widevine stays off. The master contract states the criteria in this form.

## User decision (12 November 2026)

After the roadmap `docs/plans/2026-11-12-fahrplan-ardia-crest.md` was presented,
the user approved its recommendations, including E1: H.264/AAC are switched on
in the build, subject to the license review before public distribution
(G-LEGAL, issue #46). This supersedes the sentence of 9 November that
proprietary codecs stay off. The decision of 9 November on Widevine and the
Safari handoff is unchanged.
