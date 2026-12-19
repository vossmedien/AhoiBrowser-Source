# CONTEXT — Control-Surface (ACP/1)

Die Kontrollfläche macht den Browser von außen steuerbar: ein lokaler Agent oder
Skript liest und ändert Fenster, Workspaces, Tabs, Splits, Seiten, Daten und
Einstellungen über einen UNIX-Socket. `tools/ahoi-mcp` macht daraus MCP-Tools,
`tools/ahoi-cli` das Kommando `ahoi` samt Skill (gleicher Socket, gleiches Token).

## Was hier lebt

- `control_server.*` — ACP/1-Endpunkt: Socket, Handshake, Dispatch, `revision`,
  `request_id`-Idempotenz. Läuft auf dem UI-Thread; die I/O-Schicht ist ein eigener
  SequencedTaskRunner. `control_server_core.h` hält die Prüfkette je Aufruf,
  `control_server_batch.cc` führt `batch` Schritt für Schritt durch dieselbe Kette
  (Scope, Bestätigung, Audit je Schritt); `control_batch.*` parst den Stapel und
  setzt die Antwort zusammen. Die Clientliste (`ConnectedClients`,
  `DisconnectClient`) speist den Sidebar-Indikator.
- `control_text.*` — Anzeigenamen der Clients, einzeilige Texte, URLs ohne Query.
- `control_protocol.*` — Konstanten, Fehlercodes, Request/Response/Notification.
- `control_prefs.*` — `ahoi.control.enabled` (Default **false**), Token-Hash,
  Scopes, Keychain-Zugriff. Ohne Pref existiert kein Socket. Dazu
  `ahoi.control.allow_silent_extension_install` (Default **false**), das nur die
  Einstellungsseite schreibt.
- `control_types.h` — gemeinsamer Typvertrag der Handler (`ControlParams` =
  `base::DictValue`, `ControlResult`, `Success`, `Error`).
- `control_registry.*` — Abbildung `Tool-Name → Handler` für alle 94 Tools aus
  `schemas/control-tools.json`. `control_registry_deps.h` hält den `Deps`-Typ,
  `control_registry_deferred.*` die Adapter für asynchrone Handler,
  `control_registry_events.*` die beiden `events.*`-Werkzeuge und
  `control_registry_agent.*` die Agentenwerkzeuge (Snapshot, Verweise mit
  Änderungsbericht, Frames, Konsole, Zeiger, Ordner); das hält die Tabelle selbst
  unter dem Zeilenbudget.
- `control_service.*` — Besitzer des Servers je Profil, startet/stoppt mit dem Pref.
- `handlers/` — je Domäne eine Datei mit freien Funktionen:
  `read_actions`, `window_snapshot` (Fensterbild aus dem Compositor, verzögert),
  `tab_actions` (mit `tab_archive_reason`: Grund einer
  Archiv-Ablehnung aus `ResourcePolicyService`, und `tab_navigation_waiter`),
  `tab_workspace_actions`, `folder_actions` (Ordner im Seitenbaum),
  `split_actions`, `page_actions`, `page_screenshot_resize` (PNG im ThreadPool auf
  das ACP-Budget verkleinern), `page_input_actions` (Klick, Tippen, Taste; mit
  `page_input_support` für Verweise), `page_pointer_actions` (Überfahren, Ziehen,
  Rollen, Ankreuzen, Auswahl), `page_snapshot` (Zugänglichkeitsbaum mit Verweisen),
  `page_changes` (Änderungsbericht), `page_frames`, `console_recorder`,
  `page_pdf_actions`, `page_session` (eine DevTools-Sitzung je Tab), `window_actions`,
  `extension_actions`, `library_actions`, `library_history_actions`, `cookie_actions`,
  `session_actions`, `settings_actions`, `devtools_actions`, `event_bridge`
  (Beobachter → ACP-Notifications; `event_bridge_sources.cc` für Fenster, Energie,
  Pin, Medien, Seitenfehler und die Zustellung je Abo).

## Was hier **nicht** hingehört

- Keine zweite Zustandsquelle. Handler rufen `SessionBridge`, `TabStripModel`,
  `WorkspaceService`, `CommandService`, `ExtensionService`, `HistoryService` —
  nie eigene Kopien, keine Persistenz, keine Caches.
- Keine Views, keine UI. Die Einstellungsseite ist WebUI
  (`chrome/browser/resources/settings/ahoi_page/ahoi_control.*`), der Handler
  liegt in `ui/settings/ahoi_settings_control.cc`; nativ ist nur der
  Sidebar-Indikator (`ui/sidebar/sidebar_control_indicator_view.*`).
- Keine KI-Funktionen, keine Modellaufrufe, kein Netzwerk-Listener.
- Keine Secrets nach außen: Passwörter, Cookies, Sync-Schlüssel bleiben im Prozess.

## Verträge, die man nicht brechen darf

- **Scope v2:** `read_structure`, `read_content`, `page_script`, `control`,
  `manage`, `admin`, `read_private` (Modifikator). Standardtoken ist
  `read_structure` allein. `page_script` ist bewusst kein Lesescore.
- **Idempotenz:** gleiche `request_id` liefert dasselbe Ergebnis ohne zweite Wirkung.
- **Audit:** jeder Aufruf — auch Lesen, `scope_denied`, `unauthorized` — schreibt
  eine Zeile mit Zeit, Client, Tool, Scope-Ergebnis und redigierten Parametern.
- **Widerruf** löscht den Keychain-Eintrag und trennt bestehende Verbindungen sofort.
- **Destruktiv** nur mit `confirm: true` und `admin`/`manage`.
- **Installation ohne Rückfrage** nur mit `admin`, `confirm: true` und dem
  Einstellungsschalter (`extension_actions::InstallDeferred`). uBO Classic läuft
  dabei unverändert durch den verifizierten Produktpfad, Web-Store-Pakete über
  `ahoi/browser/extensions/webstore_silent_installer.*` mit Pflicht zum
  Herausgebernachweis des Web Store. Ohne beides bleibt Chromiums Dialog.
- **Token** wird nie aus argv oder Umgebung gelesen (nur Keychain oder `0600`-Datei).
- **Kein Blockieren des UI-Threads.** Chromium verbietet es; Dienste, die
  asynchron antworten (`HistoryService`, DevTools), laufen über einen
  `deferred_handler`, der die Antwort aus dem Dienst-Callback sendet.
- **Private Fenster** erreicht nur ein Token mit `read_private`; ohne den Scope
  liefert die Fensterauflösung `not_found` und verrät die Existenz nicht. Events
  aus privaten Fenstern gehen nur an Abos mit `read_private`.
- **Event-URLs** kommen ohne Query, Fragment und Zugangsdaten, außer das Abo setzt
  `fullUrls: true` (steht dann im Audit).
- **Stapel:** jeder Schritt wird einzeln geprüft und auditiert; kein Schritt
  umgeht Scope oder Bestätigung, ein Stapel enthält keinen Stapel.
- **Frames:** ein Frame mit fremdem Origin braucht `page_script`, auch zum Lesen.

## Isolierte Webprüfung

Der optionale Start mit `--qa` gehört nur zu `tools/ahoi-mcp`. Er startet ein
temporäres Ahoi-Profil über eine private Pipe und erhält keinen Zugriff auf die
Profile am ACP-Socket. Die normalen ACP-Scopes und der Audit-Pfad bleiben erhalten.
Die Bridge verpackt Screenshot-Antworten als MCP-Bild und separate Metadaten.

## Tests

`tests/repository/test_control_tool_schema.py` (Schema ↔ MCP-Tools),
`tests/repository/test_control_protocol.py` (Codes ↔ Schema),
`test_control_registry_coverage.py` (jede Methode gebunden),
`test_control_audit.py` (Audit-Felder, nur Parameternamen, Rotation),
`test_control_bridge.py` (Mutationen aus `changed`, Tokenquellen, Journey-Inhalt),
`test_control_silent_install.py` (Schutzschichten der Installation ohne Rückfrage),
`test_control_ahoi_cli.py` (Kommando `ahoi`: Ausgabe, Token, `--exec`, Skill),
`ahoi_control_unittests` (Server, Prefs, Registry) und je Handler ein Testziel.

Der echte Abnahmeweg ist `node tools/ahoi-mcp/scripts/journey.mjs` gegen den
installierten Kandidaten: es fährt Workspaces, Tabs, Splits, Screenshots, Events
und die verifizierte uBO-Classic-Installation über die MCP-Bridge und schreibt je
Abnahmekriterium eine Belegzeile.
