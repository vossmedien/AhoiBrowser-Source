# CONTEXT — SITEGROUPS

Automatische Gruppierung offener Tabs nach Domain, je Workspace.

## Was hier lebt

- `site_group_core.*` — Regelmodell, Basis-Set (D4), Schema-/SG-M3-Prüfung, `PlanGroups`.
  Nur Standardbibliothek, damit `tools/site_groups/planner_smoke` ohne Chromium baut.
- `site_group_rules.*` — JSON ↔ `base::Value`, `NormalizeRuleDomain`, `HostForUrl`.
- `site_group_planner.*` — `Plan(tabs, rules, threshold, existing_auto)` und
  `RegistrableDomainForHost` (Public Suffix List, private Registries eingeschlossen).
- `site_group_controller.*` — der Per-Fenster-Zustand: Eingabe je Tab, SG-T3-Hysterese
  (`existing_auto`), Aufruf des Planners. Bewusst frei von `chrome/`-Includes.
- `site_group_edit.*` — jede Änderung an den Regeln (anlegen, umbenennen, verschieben,
  Website umhängen, entfernen), ganz oder gar nicht, mit Fehlernamen. Von den Menüs der
  Seitenleiste und der Einstellungskarte gemeinsam benutzt.
- `site_group_rows.*` — aus den fertigen Zeilen „Offene Tabs“ die gezeigte Reihenfolge samt
  Gruppen (`PlanRows`), ohne Views.
- `site_group_prefs.*` — Prefs `ahoi.site_groups.settings` (ein Dict), `…enabled` und
  `…collapsed`, geräte-lokal, im Hauptprofil.

## Was hier **nicht** hingehört

- Keine `views::`-Typen und keine Tab-Strip-Zugriffe. Die Ansicht liegt in
  `../sidebar/sidebar_site_groups.*` und `sidebar_site_group_views.*`, die Einstellungskarte
  in `../settings/site_groups_settings_model.*` und `ahoi_settings_site_groups.cc`.
- Keine Sync-Allowlist: die Einstellung ist absichtlich nicht Teil des Setup-Sync.

## Verträge, die man nicht brechen darf

- Die Gruppen sind nur Darstellung ([ADR 0016](../../../../../../../docs/decisions/0016-site-groups-are-a-sidebar-presentation.md)):
  kein Verschieben im `TabStripModel`, keine Änderung an der abgeglichenen Reihenfolge.
- Ausschlüsse: tree-parented Tabs, Tabs in Ordnern oder Nutzer-Tabgruppen und private
  Fenster sind `eligible = false` und erscheinen in keinem Plan.
- `exempt` zählt nicht zur Schwelle; Ausnahmen sind laufzeitlokal.
- `threshold = 0` löst automatische Gruppen auf (SG-O4) und leert die Hysterese.
- Splits behandelt der Adapter als Einheit; der Planner kennt keine Splits.

## Tests

`ahoi_site_groups_unittests` (Planner, Controller, Regeln, Zeilen, Prefs) und
`tests/repository/test_site_groups_fixtures.py`,
`…/test_site_groups_planner_core.py` (Fixture-Spiegel `fixtures/site-groups/` ↔
`testdata/`). Bei Fixture-Änderungen beide Kopien gemeinsam ändern.
