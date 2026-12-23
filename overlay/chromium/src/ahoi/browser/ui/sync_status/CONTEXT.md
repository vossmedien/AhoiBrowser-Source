# CONTEXT — Sync-Anzeige in der Werkzeugleiste

Wolke mit Statuspunkt, sichtbar nur bei eingeschaltetem Ahoi Sync und nie in privaten Fenstern. Vorlage:
[03-browser-first.png](../../../../../../../docs/design/2026-09-13-browser-sync/03-browser-first.png).

- `sync_status_summary.{h,cc}` — der eine Ort für Statussätze und Gerätezeilen. Die Einstellungen
  verwenden dieselben Sätze (`ahoi_settings_sync_controls.cc`).
- `sync_status_panel.{h,cc}` — Blase: Satz, Geräte, „Jetzt synchronisieren“, Weg zu den Einstellungen.
- `sync_status_button.{h,cc}` — Schaltfläche; eingehängt über Patch 0310.

Die Anzeige liest nur den Zustand von `ProfileSyncService`; sie hält keinen eigenen und startet keinen
Abgleich außer auf Klick. Tests: `ahoi_sync_status_unittests`.
