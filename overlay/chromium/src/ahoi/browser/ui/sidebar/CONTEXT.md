# CONTEXT — Sidebar

Die komplette linke Produktoberfläche von AhoiBrowser: Workspaces, Baum, Favoriten,
geöffnete Tabs, Footer, Suche, Kontextmenüs.

## Was hier lebt

- `browser_sidebar_host*` — der Host als `views::View`: Aufbau, Refresh, Drag-and-drop,
  Kontextmenüs, Workspace-Wechsel, Split-Aktionen, private Fenster, Toasts.
- `sidebar_tree_*` — Modell und Steuerung des Seitenbaums (Ordner, Kinder, Reihenfolge).
- `sidebar_presentation_state.*` — Darstellungsmodus (docked/floating/versteckt) als Pref.
- `sidebar_favorites_*` — Favoritenkacheln („Schnellzugriff“). Sie gelten **je Space**
  (Nutzerentscheidung C14-D3): Pref `ahoi.appearance.favorites_by_workspace`, ein Dict
  Workspace-UUID → Liste von Knoten-IDs, ein-/ausblendbar über `ahoi.appearance.favorites_visible`
  (`ui/appearance/appearance_prefs.*`).
- `sidebar_bookmark_*` — die Lesezeichenleiste. Sie zeigt Chromiums Lesezeichen des Profils und
  ist damit in allen Spaces desselben Profils gleich; `ahoi.appearance.bookmark_shelf_visible`
  (Default `true`) blendet sie aus.
- `sidebar_action_views*` — Kopf-, Abschnitts- und Footer-Aktionen (Suche, Mehr-Menü,
  „+ Neuer Tab“, Footer-Zeile).
- `sidebar_selection_slide.*` — pro Liste eine bewegte Auswahlfläche für benachbarte,
  sichtbare Tabs. Nur die lokale Auswahl steuert sie.
- `sidebar_open_row_motion.*` — neue offene Tabs wachsen auf, geschlossene hinterlassen eine
  zugleitende Lücke. Eine Zeile gilt über Tab-Handle **oder** geteilte Seiten-ID als dieselbe;
  ein Tab, der vom Gerätetab zum eigenen Tab wird (oder zurück), ist weder neu noch geschlossen.
- `sidebar_open_row_continuity.*` — der Host ersetzt bei jeder Auffrischung alle offenen Zeilen.
  Diese Klasse trägt laufende Auswahlbewegung und Schwebezustand auf die neuen Zeilen.
- `sidebar_opening_page.*` — Name und Symbol einer Seite, die die Liste schon kennt, bleiben
  stehen, bis der neue Tab eigene geladen hat. Gilt nur für genau diese Adresse.
- `sidebar_runtime_*` — Zeilen der geöffneten Tabs, Drop-Ziele, Split-Zeilen.
- `sidebar_temporary_tab_*` — stabile Zusammenführung und Einfügeposition lokaler und
  ungeöffneter Remote-Temporary-Tabs (inkl. Live-Einheiten aus `TabStripModel`).
- `sidebar_discovery_*` — die lokale Suche der Sidebar.
- `sidebar_control_indicator_view.*` — die ruhige Zeile „Steuerung aktiv · N" über
  dem Footer. Sie liest nur `ControlServer::connected_client_count()` und trennt auf
  Klick alle Clients; der Endpunkt selbst bleibt in `ahoi/browser/control/`.

## Was hier **nicht** hingehört

- Keine Persistenz eigenen Formats: Baumdaten laufen über `session/`, Sync über `sync/`.
- Keine Chromium-Navigation, kein eigener `WebContents`-Host, keine Permission-Logik.
- Keine Wiederverwendung von Upstream-Tabstrip-Views für Produktflächen; die Sidebar
  ist eine eigene Views-Komposition.

## Budget und Struktur

`browser_sidebar_host_view.h` liegt mit 799 Zeilen **am Limit**,
`browser_sidebar_host_presentation.cc` bei 775 (Stand `753ab84e`). Neuer Code gehört in eine neue
`browser_sidebar_host_<thema>.cc`-Datei plus State-Feld in
`browser_sidebar_host_state.h`, nicht in die beiden Grenzdateien.

## Tests

`ahoi_sidebar_tree_unittests` (Modell, Drop-Ziele, Fokus), `ahoi_sidebar_*`-Browser-Tests
und die Journeys unter `tools/desktop_e2e/` (Split, Workspace-Isolation, Archiv).
