# CONTEXT — Live-Vorschau lokaler Tabs

Zeigt eine lokale Datei, die auf einem anderen eigenen Mac offen ist, als laufendes Bild. Nur im
selben Netz, nur nach Zustimmung auf dem Quell-Mac, nur Bild ohne Bedienung. Grundlage:
[Analyse vom 19.12.](../../../../../../docs/analysen/2026-12-19-tab-vorschau.md).

## Was hier lebt

- `live_preview_protocol.{h,cc}` — Rahmenformat, Größenlimits, Ableitung des Schlüssels aus dem
  Sync-Schlüssel. Ohne Chromium-Abhängigkeiten; der erste Ort bei jeder Formatänderung.
- `live_preview_link.h`, `live_preview_link_mac.mm` — Verbindung über Network.framework: Bonjour,
  TLS mit vorab geteiltem Schlüssel. Kennt keine Tabs.
- `live_preview_service.{h,cc}`, `..._factory` — ein Dienst je Profil: Lauscher nach Schalter,
  Sitzungen, Suche nach Gegenstellen.
- `source_consent`, `source_session`, `tab_picture_capturer` — Quell-Mac: Rückfrage, Infoleiste,
  Bilder.
- `preview_viewer`, `live_preview_ui`, `live_preview_page.h` — Zielseite
  `chrome://ahoi-live-preview/`.

## Grenzen

- Kein Bild ohne Zustimmung zu genau dieser Anfrage; nur `file://`, nie private Fenster.
- Pfad und Datei verlassen den Quell-Mac nicht; die Anfrage nennt nur die Knoten-ID.
- Kein Relay. Unterwegs braucht es einen Anbieter und Kosten, das ist eine Nutzerentscheidung.
- Netz- und Bedrohungsangaben stehen in `docs/NETWORK.md`, `docs/PRIVACY.md`,
  `docs/THREAT_MODEL.md` und ändern sich im selben Commit.

## Tests

`ahoi_live_preview_unittests`; dazu die Probe zwischen zwei Macs.
