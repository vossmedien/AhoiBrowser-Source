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
- `site_group_prefs.*` — Pref `ahoi.site_groups.settings` (ein Dict), geräte-lokal.

## Was hier **nicht** hingehört

- Keine Sidebar-Views, keine `views::`-Typen, keine Tab-Strip-Zugriffe. Ein Aufrufer in der
  Sidebar sammelt die Tabs und reicht sie herein. Seit N-9 (1.11.2026) gibt es keinen
  Aufrufer mehr; `browser_sidebar_host_presentation.cc` enthält keinen Planlauf.
- Keine Sync-Allowlist: die Einstellung ist absichtlich nicht Teil des Setup-Sync.
- Keine Sichtbarkeitslogik. Das Rendern der geplanten Gruppen ist T4 und noch offen.
  Bis dahin ruft die Sidebar den Plan nicht auf, denn niemand würde ihn lesen.

## Verträge, die man nicht brechen darf

- Ausschlüsse: tree-parented Tabs, Tabs in Ordnern oder Nutzer-Tabgruppen und private
  Fenster sind `eligible = false` und erscheinen in keinem Plan.
- `exempt` zählt nicht zur Schwelle; Ausnahmen sind laufzeitlokal.
- `threshold = 0` löst automatische Gruppen auf (SG-O4) und leert die Hysterese.
- Splits behandelt der Adapter als Einheit; der Planner kennt keine Splits.

## Tests

`ahoi_site_groups_unittests` (Planner, Controller, Prefs) und
`tests/repository/test_site_groups_fixtures.py`,
`…/test_site_groups_planner_core.py` (Fixture-Spiegel `fixtures/site-groups/` ↔
`testdata/`). Bei Fixture-Änderungen beide Kopien gemeinsam ändern.
