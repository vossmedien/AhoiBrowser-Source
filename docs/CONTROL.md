# AhoiBrowser-Kontrollfläche (ACP/1 und MCP)

Stand: 1. November 2026 · Protokoll `acp/1` · Vertrag: [`schemas/control-tools.json`](../schemas/control-tools.json)
· Plan: [`docs/design/2026-10-29-mcp-control-surface.md`](design/2026-10-29-mcp-control-surface.md)

Diese Datei beschreibt die Kontrollfläche für Anwender und Agenten. Der
maschinenlesbare Vertrag steht in `schemas/control-tools.json`; bei Widerspruch gilt das
Schema. Wo der ausgelieferte Build enger ist als das Schema, beschreibt diese Datei das
tatsächliche Verhalten und nennt die Abweichung unter „Offene Vertragslücken".

## 1. Was das ist

Die Kontrollfläche macht AhoiBrowser von außen steuerbar: ein lokaler Prozess — ein
Agent, ein Skript, ein CI-Job — liest und ändert Fenster, Workspaces, Tabs, Splits,
Seiten, Lesezeichen, Verlauf, Downloads, Einstellungen und Erweiterungen über das
Protokoll ACP/1 auf einem UNIX-Socket, wahlweise über die MCP-Bridge `ahoi-mcp` mit
denselben Werkzeugen. Sie ist **kein KI-Feature**: es gibt keinen Chat, keine Prompts und
keine Modellaufrufe im Browser, die Fläche ist ausschließlich ein Interface auf
Funktionen, die auch die Oberfläche benutzt. Sie ist **standardmäßig aus** — ohne
ausdrückliches Einschalten in den Einstellungen existiert kein Socket und keine
Verbindung.

## 2. Sicherheitsmodell

### 2.1 Socket und Prozessgrenze

| Eigenschaft | Wert |
|---|---|
| Transport | UNIX-Domain-Socket je Profil, `<profil>/control.sock` |
| Pfad | `~/Library/Application Support/AhoiBrowser/<profil>/control.sock` |
| Rechte Socket | `0600` (nur Eigentümer lesen und schreiben) |
| Rechte Verzeichnis | `0700` |
| Peer-Prüfung | gleicher UID (`getpeereid`/`SO_PEERCRED`), sonst Abbruch |
| Netzwerk-Listener | keiner — kein TCP, kein UDP, kein Relay |
| Framing | NDJSON, ein JSON-RPC-2.0-Objekt je Zeile, max. 4 MiB je Nachricht |

Der Socket entsteht erst beim Einschalten und verschwindet beim Ausschalten oder beim
Beenden des Browsers. Ein fremder Benutzer kann ihn weder öffnen noch lesen.

### 2.2 Token

Beim Einschalten erzeugt der Browser ein Token (32 Byte, base64url) und zeigt es
**einmalig**; lehnt der Schlüsselbund es ab, sagt die Einstellungsseite das direkt beim
Token. Der Browser speichert nur den Hash. Jede Verbindung schickt das Token im
ersten Frame (`session.hello`); ein falsches, fehlendes oder widerrufenes Token liefert
`unauthorized` und die Verbindung wird geschlossen. Ein Token gilt je Client und trägt
genau die freigegebenen Scopes.

### 2.3 Scopes

Ein Token enthält die einzeln freigegebenen Scopes des Scope-Modells v2. Jedes Werkzeug
verlangt genau einen Scope; fehlt er, antwortet der Browser mit `scope_denied` und
ändert nichts. Lesen ist in zwei Stufen getrennt, und Seitenskripte sind ein eigener
Scope, den `control` **nicht** enthält.

| Scope | erlaubt | nicht erlaubt |
|---|---|---|
| `read_structure` | Fenster, Workspaces, Tab-Metadaten, Baum, Sitzungs- und Sync-Status, Erweiterungsliste, Einstellungs-Allowlist, HTTP-Auth-Metadaten lesen | Seiteninhalte, Screenshots, Verlauf, Lesezeichen, Downloads; jede Mutation |
| `read_content` | Seiteninhalte, Screenshots, Verlauf, Lesezeichen, Downloads und redigierte Cookie-Metadaten lesen | UI-Zustand ändern, Daten löschen, Seitenskripte |
| `page_script` | JavaScript im Tab ausführen (`page.evaluate`), klicken, tippen, Tasten senden | UI-Zustand ändern; kann Seiten- und Speicherdaten lesen und senden — nur bewusst vergeben |
| `control` | UI-Zustand ändern: Tabs und Workspaces anlegen, umbenennen, aktivieren, verschieben; Splits; Navigation; Fenster; `privacy.mode` setzen | Daten löschen, Erweiterungen verwalten, Einstellungen schreiben, Seitenskripte |
| `manage` | Daten ändern: Lesezeichen und Verlauf anlegen und löschen, Downloads steuern, Sitzung speichern und wiederherstellen, Sync auslösen, Header-Regeln, Cookie-Metadaten, HTTP-Auth verwalten, DevTools öffnen | Erweiterungen verwalten, Einstellungen schreiben, App beenden |
| `admin` | Erweiterungen installieren, aktivieren, deaktivieren, deinstallieren; Einstellungen schreiben (`settings.set`); `app.activate`, `app.quit` | Passwortwerte, Cookies, Sync-Schlüssel oder Formularinhalte lesen |
| `read_private` | Modifikator: private Fenster erscheinen in den Listen | allein nichts steuern; ohne ihn fehlen private Fenster |

Die Vergabe ist explizit und nicht vererbbar: `admin` enthält `read_structure` nicht
automatisch, `page_script` nicht `control`. Standard nach dem Einschalten ist
`read_structure`; jeder weitere Scope wird einzeln freigegeben.

### 2.4 Redaktion, Audit, Bestätigung

| Regel | Verhalten |
|---|---|
| Redaktion | Passwörter, Cookies, Sync-Schlüssel und Formularinhalte verlassen den Prozess nie; `http_auth.list` liefert Realm und Benutzername, niemals Secrets |
| Audit | Jeder Aufruf — auch Lesen, `scope_denied` und `unauthorized` — wird mit Zeit, Client, Werkzeug, Scope-Ergebnis und Parameternamen protokolliert, nie mit Werten. Der Client-Name steht mit höchstens 80 Byte im Protokoll, der Werkzeugname mit höchstens 64, dazu bis zu 32 Parameternamen mit je höchstens 64 Byte, auch für nicht angemeldete Clients. Die Datei ist append-only (JSONL, Modus `0600`), wird nach einem Neustart fortgeschrieben, rotiert bei 1 MiB und hält höchstens drei Dateien; die Einstellungsseite zeigt die letzten Einträge des Protokolls |
| Dateien | `workspace.export` schreibt nur neue Dateien direkt in den Download-Ordner des Profils (siehe 6.3). Der manuelle Export in den Einstellungen ist davon nicht betroffen, dort wählt der Nutzer das Ziel selbst |
| `confirm: true` | Destruktive Aufrufe (`workspace.delete`, `history.delete`, `extension.uninstall`, `download.open`, `app.quit`, `bookmark.delete`, `folder.delete`) verlangen zusätzlich `confirm: true`; ohne bleibt der Zustand unverändert (`invalid_params`) |
| Sichtbarkeit | Solange ein Client verbunden ist, zeigt die Sidebar „Steuerung aktiv · Claude Code, Codex" (zwei Namen, danach „+N"); ein Klick öffnet ein Menü mit „<Name> trennen" je Client und „Alle Clients trennen". Namen sind auf 40 Byte gekürzt und ohne Steuer- und Richtungszeichen. Trennen beendet die Verbindung sofort, widerruft aber nicht das Token: Bridge und `ahoi` verbinden sich beim nächsten Aufruf neu. Dauerhaft stoppt nur das Ausschalten der Steuerung oder ein neues Token |
| Private Fenster | erscheinen nur mit `read_private`. Ohne den Scope fehlen sie in `window.list`, und ein privater `windowId` wird wie ein unbekanntes Fenster behandelt (`invalid_params` bzw. `not_found`) — seine Existenz ist damit nicht erkennbar |
| Kein Netz | kein TCP-Listener, keine Remote-Verbindung, kein Cloud-Relay |

## 3. Einschalten

| Schritt | Ort | Ergebnis |
|---|---|---|
| 1 | Einstellungen → AhoiBrowser → „Browser-Steuerung" | Schalter „Lokale Steuerung erlauben"; vorher existiert kein Socket |
| 2 | Schalter einschalten | Socket wird ohne Neustart angelegt (`0600`, Verzeichnis `0700`); genau ein Token mit `read_structure` wird einmalig angezeigt |
| 3 | Scopes wählen | Die sieben Scopes lassen sich einzeln erteilen und entziehen; ein Entzug trennt bestehende Verbindungen |
| 4 | Token sichern | Der Browser legt es in der Keychain ab (`example.ahoibrowser.control`, Account = Token-ID); die Bridge liest es dort (Account-Hinweis in Abschnitt 4). Scheitert die Keychain, steht das im Browser-Log und das angezeigte Token bleibt der einzige Klartext. Ein ohne Einstellungsseite beim Start angelegtes Token wird dann wieder entfernt und beim nächsten Start neu angelegt |
| 5 | Client starten | `session.hello` gelingt; Sidebar zeigt „Steuerung aktiv · <Clientname>", die Seite zählt die Clients und listet das Audit-Protokoll |

**Widerrufen und Rotieren.**

| Aktion | Wirkung |
|---|---|
| Token widerrufen | Token ist sofort ungültig; bestehende Verbindungen dieses Tokens werden getrennt |
| Token rotieren | neues Token, altes sofort ungültig; Clients müssen das neue Token erhalten |
| Steuerung ausschalten | Socket wird entfernt; alle Verbindungen enden; Audit bleibt lesbar |

**Wenn die Steuerung aus ist:** Es gibt keinen Socket. Ein Client, der ihn erwartet,
scheitert mit einer klaren Meldung (die Bridge endet mit Exitcode ≠ 0), nicht mit einem
Timeout. Einschalten wirkt sofort, ohne Browser-Neustart.

**Grenzen.** Liegt das Profil so tief, dass der Socket-Pfad die 104 Byte von `sun_path`
überschreitet, bleibt die Steuerung aus; das Browser-Log nennt „socket path exceeds the
platform limit". Der normale Profilpfad liegt weit darunter. Die Client-Zahl der
Einstellungsseite wird beim Laden und nach einer Aktion auf der Seite gelesen; ein Client,
der sich bei offener Seite verbindet, erscheint dort erst danach. Die Sidebar zeigt die
Zahl live.

## 4. MCP-Client einrichten

Die Bridge `ahoi-mcp` ist ein stdio-MCP-Server: sie startet lokal, verbindet sich mit dem
Profilsocket und bietet jedes ACP-Werkzeug außer dem Handshake `session.hello` mit
identischem Schema als MCP-Tool an. Das Token liest sie aus der **Keychain**
(`service` `example.ahoibrowser.control`), nicht aus argv oder Umgebung. Konfigurierbar sind:

| Variable / Option | Inhalt |
|---|---|
| `AHOI_CONTROL_SOCKET` | vollständiger Pfad zu `control.sock` des Zielprofils |
| `--socket <pfad>` | derselbe Pfad als Argument; hat Vorrang vor der Variablen |
| `AHOI_CONTROL_KEYCHAIN_ACCOUNT` | Keychain-Account; ohne Angabe gilt die Profilkennung aus dem Socket-Pfad |
| `--keychain-account <name>` | derselbe Account als Argument |
| `--token-file <pfad>` | Token aus einer Datei mit Modus `0600` (Tests und CI) |
| `--timeout <ms>` | Zeitlimit je Aufruf, Standard `30000`; Werkzeuge mit längerem eigenem Budget warten mindestens dieses (`page.wait_for` 65 s, `tab.navigate` 35 s, `history.delete` 70 s, `extension.install` 310 s) |
| `--list-tools` | Werkzeugliste als JSON, ohne Socket und Token |

Die Bridge bearbeitet Aufrufe parallel, `ping` antwortet also auch während eines laufenden
Werkzeugs. Jeder Aufruf trägt eine eigene `request_id`; nach einem Zeitlimit sendet die
Bridge ihn einmal erneut mit derselben ID auf derselben Verbindung (5.3). Nach einem
Verbindungsabbruch öffnet der nächste Aufruf eine neue Verbindung, und die Bridge meldet
`notifications/ahoi/reconnected`; Event-Abos der alten Verbindung sind dann weg.

Ein Klartext-Token gehört **nicht** in die Client-Konfiguration, nicht in die
Shell-History und nicht in die Umgebung: argv und Umgebung sind für jeden Prozess
desselben Benutzers lesbar, und das Token ist die einzige Grenze des Sockets.
Fehlt der Keychain-Eintrag, bricht die Bridge mit Exitcode `3` und dem passenden
`security`-Befehl ab; fehlt der Socket, mit Exitcode `2`.

**Keychain-Account.** Der Browser legt das Token unter dem Account = **Token-ID** ab,
nicht unter der Profilkennung. Die Bridge sucht ohne Angabe unter der Profilkennung und
findet den Eintrag deshalb nicht; für den Keychain-Weg ist `--keychain-account
<Token-ID>` nötig. Praktisch ist `--token-file` der tragfähige Weg (Vertragslücke 11).

### 4.1 Generischer MCP-Client

```json
{
  "mcpServers": {
    "ahoi": {
      "command": "node",
      "args": [
        "/pfad/zu/AhoiBrowser/tools/ahoi-mcp/bin/ahoi-mcp.mjs",
        "--keychain-account",
        "<Token-ID>"
      ],
      "env": {
        "AHOI_CONTROL_SOCKET": "/Users/<benutzer>/Library/Application Support/AhoiBrowser/Default/control.sock"
      }
    }
  }
}
```

Statt `--keychain-account <name>` darf `AHOI_CONTROL_KEYCHAIN_ACCOUNT` in `env` stehen;
ohne beides gilt die Profilkennung aus dem Socket-Pfad (siehe den Account-Hinweis oben).
Für Tests und CI gibt es `--token-file <pfad>` (Modus `0600`).

### 4.2 Claude Code

```bash
claude mcp add ahoi --scope user \
  --env AHOI_CONTROL_SOCKET="/Users/<benutzer>/Library/Application Support/AhoiBrowser/Default/control.sock" \
  --env AHOI_CONTROL_KEYCHAIN_ACCOUNT="<Token-ID>" \
  -- node /pfad/zu/AhoiBrowser/tools/ahoi-mcp/bin/ahoi-mcp.mjs
```

Prüfen mit `claude mcp list`; die Werkzeuge erscheinen danach als `mcp__ahoi__*`.

### 4.3 Codex CLI (`~/.codex/config.toml`)

```toml
[mcp_servers.ahoi]
command = "node"
args = ["/pfad/zu/AhoiBrowser/tools/ahoi-mcp/bin/ahoi-mcp.mjs"]
env = { AHOI_CONTROL_SOCKET = "/Users/<benutzer>/Library/Application Support/AhoiBrowser/Default/control.sock", AHOI_CONTROL_KEYCHAIN_ACCOUNT = "<Token-ID>" }
```

Nach dem Eintrag die CLI neu starten; `codex mcp list` zeigt den Server.

### 4.4 Abnahme-Journey (`journey.mjs`)

`tools/ahoi-mcp/scripts/journey.mjs` fährt einen Durchlauf über die Bridge und damit
über dieselbe ACP/1-Fläche, die ein externer Client sieht: Workspaces anlegen,
umbenennen, aktivieren und löschen, Tabs öffnen, verschieben und schließen, Splits
erzeugen, teilen, fokussieren und auflösen sowie Fenster- und Seiten-Screenshots. Jeder
Schritt schreibt eine Zeile mit Abnahmekriterium und beobachtetem Wert.

Voraussetzungen: ein **laufender** AhoiBrowser mit **eingeschalteter** Steuerung
(sonst existiert kein Socket) und ein Token in einer Datei mit Modus `0600` — für den
Keychain-Weg siehe den Account-Hinweis oben.

```bash
chmod 600 ~/.ahoi-control.token
node tools/ahoi-mcp/scripts/journey.mjs \
  --socket "$HOME/Library/Application Support/AhoiBrowser/Default/control.sock" \
  --token-file ~/.ahoi-control.token
```

| Option | Bedeutung |
|---|---|
| `--socket <pfad>` | ACP/1-Socket; ohne Angabe gilt `AHOI_CONTROL_SOCKET` |
| `--token-file <pfad>` | Token-Datei, Modus `0600` (Pflicht) |
| `--out <verzeichnis>` | Ablage des Berichts, Standard `artifacts/tests/control-journey` |
| `--with-extension-install` | zusätzlich der verifizierte uBO-Classic-Pfad und eine Web-Store-Erweiterung, beide mit `confirm: true` ohne Rückfrage; lädt Pakete und ist deshalb nicht Standard |

Ausgabe: je Kriterium eine Zeile `PASS`/`FAIL` und `journey.json` im
Ausgabeverzeichnis. Geprüft werden `AC-13` (`tools/list` deckt sich mit dem Schema),
`AC-14` (Lesezugriffe und Fenster-Screenshot ohne AX/HID), `AC-22` (Workspace anlegen,
umbenennen, aktivieren und am Ende mit `confirm` löschen), `AC-17`, `AC-18`, `AC-19`,
`AC-09`, `AC-24`, `AC-25`, `AC-26` und `AC-32`; mit
`--with-extension-install` zusätzlich `AC-39`, `AC-42`, `AC-39b` (Web Store ohne Rückfrage) und
`AC-40b` (Deinstallation mit `confirm`). Ein Schritt, der an einer Grenze endet, die die
Journey nicht selbst überschreiten darf, steht als `OPEN` mit Grund im Bericht. Exitcode `0` nur, wenn jeder
Schritt bestanden ist; ein fehlgeschlagener Schritt bricht den Lauf nicht ab, damit ein
Bericht alle Lücken zeigt. `AC-09` belegt die Tab-ID-Umstellung aus 6.4: `tab.open`
antwortet mit einer prozesslokalen ID, die dauerhafte UUID liefert `tab.list` erst nach
der Registrierung im gemeinsamen Baum.

## 5. Protokoll ACP/1

### 5.1 Transport und Framing

| Punkt | Regel |
|---|---|
| Verbindung | UNIX-Socket des Profils, gleicher UID |
| Framing | NDJSON: genau ein JSON-RPC-2.0-Objekt je Zeile |
| Größe | max. 4 194 304 Byte je Nachricht, sonst `message_too_large`; das gilt auch für den Eingabepuffer einer Verbindung: vollständige Zeilen verlassen ihn sofort, eine unfertige Zeile darf die Grenze nicht überschreiten |
| Reihenfolge | synchrone Handler antworten sofort; ein verzögerter Handler antwortet aus dem Dienst-Callback, seine Antwort kann also nach der Antwort auf eine später gesendete Anfrage eintreffen. Clients ordnen über `id` zu, nie über die Position. Leseoperationen dürfen gebatcht werden |
| Ausführung | alle Handler laufen auf dem UI-Thread. Chromium verbietet dort blockierende Wartezeiten, deshalb antworten `history.search`, `history.delete`, `tab.navigate`, `workspace.import`, `window.snapshot`, `page.evaluate`, `page.screenshot`, `page.content` und `page.wait_for` verzögert (siehe 5.5); die Oberfläche bleibt währenddessen bedienbar |
| Events | Push als JSON-RPC-Notification an die Verbindung, die `events.subscribe` aufgerufen hat (siehe 6.11). Die Bridge reicht sie als `notifications/ahoi/event` weiter |

### 5.2 Handshake

Der erste Frame jeder Verbindung ist `session.hello`. Erst danach sind weitere Aufrufe
erlaubt; jeder andere erste Frame liefert `unauthorized`.

```json
{"jsonrpc":"2.0","id":1,"method":"session.hello","params":{"token":"<token>","client":"claude-code"}}
```

```json
{"jsonrpc":"2.0","id":1,"ok":true,"result":{"protocol":"acp/1","product":"AhoiBrowser 0.0.1-dev","chromium":"156.0.0.0","profilePath":"/Users/<benutzer>/Library/Application Support/AhoiBrowser/Default","scopes":["read_structure"],"revision":42}}
```

Die IDs, Versionsangaben und Revisionsnummern in allen Beispielen sind beispielhaft und
stammen nicht aus einem bestimmten Build.

Ein unbekannter Methodenname ist ein Fehler (`method_not_found`), keine stille Ignoranz.
Ein unbekanntes Feld in `params` ist ein Fehler (`invalid_params`), keine stille
Akzeptanz.

### 5.3 Revision und Idempotenz

| Feld | Bedeutung |
|---|---|
| `revision` | monotone Zustandsrevision des Fensters bzw. Profils **nach** der Änderung; ersetzt Warten auf Zeit |
| `request_id` | optionale Kennung je Mutation; dieselbe ID liefert dasselbe Ergebnis ohne zweite Wirkung, auch während der erste Aufruf noch läuft. Sie gilt je Verbindung, nur für Mutationen, und steht neben `params` im Rahmen |

Agenten wiederholen einen Aufruf nach einem Zeitlimit mit **derselben** `request_id` auf
derselben Verbindung, statt den Zustand neu zu erraten: Läuft der erste Aufruf noch,
wartet die Wiederholung auf ihn, und beide bekommen dieselbe Antwort. Eine neue
Verbindung kennt die ID nicht, nach einem Verbindungsabbruch ist der Zustand also neu zu
lesen. Nach einer Mutation vergleicht ein Test Revisionen, nicht Zeitstempel.

### 5.4 Fehlercodes

| Code | Bedeutung | typische Ursache |
|---|---|---|
| `parse_error` | Zeile ist kein gültiges JSON | abgeschnittene Nachricht, falsches Zeilenende |
| `invalid_request` | JSON-RPC-Rahmen ist unvollständig | `jsonrpc` fehlt oder ist nicht `"2.0"`, `method` fehlt |
| `method_not_found` | Werkzeug existiert nicht | Tippfehler im Methodennamen; Werkzeug nicht im Vertrag |
| `invalid_params` | Parameter verletzen das Schema | fehlender Pflichtwert, falscher Typ, fehlendes `confirm` |
| `unauthorized` | Token fehlt, falsch oder widerrufen | Token rotiert, Client mit altem Token |
| `scope_denied` | Token hat den nötigen Scope nicht | `read_structure`-Token ruft eine Mutation auf |
| `not_found` | Objekt existiert nicht (mehr) | Tab geschlossen, ID aus einer früheren Sitzung |
| `conflict` | Zustand erlaubt die Änderung nicht | gesperrter Workspace, richtliniengesteuerter Wert, Tab nicht im Strip |
| `unsupported` | Funktion ist in dieser Umgebung nicht verfügbar | Plattform ohne die Fähigkeit; `tab.open` mit `chrome://quit/` |
| `message_too_large` | Nachricht über 4 MiB | `page.evaluate` mit riesigem Ausdruck |
| `rate_limited` | zu viele Aufrufe in kurzer Zeit | Schleife ohne Warten |
| `job_failed` | Hintergrundvorgang fehlgeschlagen | Import mit defekter Datei; eine asynchrone Seitenauswertung hat ihr Zeitbudget überschritten oder ist geworfen; das Zeitlimit der Bridge |
| `not_allowed` | Schlüssel, Wert oder Ziel ist nicht freigegeben | `settings.*` mit einem Schlüssel außerhalb der Allowlist; `workspace.export` außerhalb des Download-Ordners |
| `split_limit` | Pane-Limit erreicht | `split.add` auf einen Split mit vier Panes |
| `package_rejected` | Paketprüfung abgelehnt | `extension.install` mit falscher CRX-Prüfsumme |
| `internal` | unerwarteter Fehler im Browser | Fehlerbericht mit Audit-Zeitpunkt erstellen |

Transportfehler (Verbindung weg, Socket fehlt) sind **keine** ACP-Fehlercodes: sie
erscheinen als Abbruch der Verbindung bzw. als Startfehler der Bridge.

Über MCP bleiben die ACP-Codes erhalten: MCP kennt nur numerische JSON-RPC-Codes, der
stabile ACP-Code steht deshalb unverändert in `error.data.acpCode`. `unauthorized` und
`scope_denied` erscheinen als `-32001`, `job_failed` als `-32002`, alle übrigen
ACP-Codes als `-32000`.

### 5.5 Antwortrahmen

Jede Antwort trägt `jsonrpc` und `ok`, bei zuordenbaren Anfragen zusätzlich `id`. Ein
**Lesen** antwortet in `result`, eine **Mutation** in `changed`; bei Mutationen steht die
neue Revision zusätzlich oben im Rahmen. Verzögerte Antworten (5.1) benutzen denselben
Rahmen.

| Fall | Rahmen |
|---|---|
| Lesen | `{"jsonrpc":"2.0","id":2,"ok":true,"result":{…}}` |
| Mutation | `{"jsonrpc":"2.0","id":4,"ok":true,"changed":{"ok":true,"tabId":"runtime:42"},"revision":43}` |
| Fehler | `{"jsonrpc":"2.0","id":4,"ok":false,"error":{"code":"not_found","message":"…","data":{…}}}` |

Zwei `ok` bedeuten Verschiedenes: `ok` im Rahmen heißt „die Anfrage wurde ausgeführt",
`ok` in `changed` ist das dokumentierte Werkzeug-Ergebnis. Lesende Werkzeuge, deren
Ergebnis eine Revision nennt (`session.hello`, `app.info`, `sync.status`), liefern sie in
der Nutzlast. `privacy.mode` und `devtools.header_rules` sind nur mit ihrem Schreibparameter
(`mode`, `rules`) eine Mutation. Ohne ihn antworten sie in `result`, nennen die aktuelle
Revision im Rahmen und erhöhen sie nicht; eine `request_id` wirkt dann nicht. Das Setzen
von `privacy.mode` verlangt zusätzlich den Scope `control`
(6.8).

Die Bridge gibt den Nutzlastteil unverändert als MCP-Ergebnis weiter (`result` bzw.
`changed`) und ergänzt das Feld `revision`, wenn es im Rahmen steht und die Nutzlast es
nicht schon enthält. Ein mutationsfreies Werkzeug liefert damit dasselbe Objekt wie über
ACP, ein mutierendes zusätzlich die Revision.

### 5.6 Stapel (`batch`)

`batch` führt bis zu 50 Werkzeugaufrufe in einem Aufruf nacheinander aus (P12):

```json
{"jsonrpc":"2.0","id":7,"method":"batch","params":{"stopOnError":true,"steps":[
  {"method":"page.type","params":{"tabId":"runtime:42","ref":"e11","text":"a@example.org"}},
  {"method":"page.click","params":{"tabId":"runtime:42","ref":"e14"}}]}}
```

Der Stapel selbst braucht keinen Scope; **jeder Schritt** wird wie ein eigener Aufruf
geprüft (Scope, Bestätigung, Parameter) und steht als eigene Zeile im Audit-Protokoll.
Ein Stapel kann keinen Stapel und kein `session.hello` enthalten; ein fehlerhafter Stapel
wird vor dem ersten Schritt mit `invalid_params` abgelehnt. Mit `stopOnError` (Default
`true`) endet er beim ersten Fehler. Die Antwort nennt `completed`, `failed`, `stopped`
und je Schritt `ok` und `result` oder `error`; `results[i]` beantwortet `steps[i]`, Index
und Methode wiederholt die Antwort nicht. Überschreiten die
Ergebnisse zusammen 3 MiB, steht beim betroffenen Schritt `resultOmitted: "too_large"`
und der Stapel endet. Ein Schritt wird nie stillschweigend wiederholt; die Bridge und
`ahoi` senden `batch` nach einer Zeitüberschreitung nicht erneut.

## 6. Werkzeuge

Alle Einträge aus `schemas/control-tools.json` (94 Werkzeuge ohne den Handshake,
Phasen P0–P3). Ein `*` markiert Pflichtparameter; alle anderen Parameter sind optional.
`session.hello` ist der Handshake und **kein** MCP-Tool: die Bridge sendet ihn selbst
und gibt das Token nie an das Modell weiter. Die Spalte Ergebnis nennt die Felder der
Nutzlast (`result` bzw. `changed`, siehe 5.5).

Alle im Vertrag veröffentlichten Werkzeuge haben in diesem Build einen Handler. Drei
Werkzeuge sind bewusst **nicht verfügbar** und antworten immer `unsupported`:
`http_auth.add` (6.10), `session.save` und `session.restore` (6.9). Das Schema kennzeichnet
sie mit `available: false` und `unavailableReason`. Sonst erscheint `unsupported` nur als
Laufzeitantwort, etwa auf einer Seite, die kein `http(s)` ist.

### 6.1 Sitzung und App

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `session.hello` | `none` | `token*`, `client*` | `protocol`, `product`, `chromium`, `profilePath`, `scopes`, `revision` | P0 |
| `app.info` | `read_structure` | – | `product`, `chromium`, `protocol`, `profilePath`, `channel`, `controlEnabled`, `connectedClients`, `revision` | P0 |
| `app.screenshot` | `read_content` | `windowId`, `format` (`png`) | `windowId`, `dataBase64`, `width`, `height` | P0 |
| `app.activate` | `admin` | – | `ok`, `revision` | P1 |
| `app.quit` | `admin` | `confirm*` | `ok`, `revision` | P1 |

### 6.2 Fenster

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `window.list` | `read_structure` | – | `windows[]`: `id`, `title`, `bounds` (`x`, `y`, `width`, `height`), `workspaceId`, `isPrivate`, `focused` | P0 |
| `window.snapshot` | `read_content` | `windowId`, `format` (`png`) | `windowId`, `dataBase64`, `width`, `height`, `nativeMaterial` (macOS: `omitted`) | P3 |
| `window.create` | `control` | `workspaceId`, `incognito` (Default `false`) | `ok`, `windowId`, `revision` | P1 |
| `window.close` | `control` | `windowId*` | `ok`, `revision` | P1 |
| `window.focus` | `control` | `windowId*` | `ok`, `revision` | P1 |
| `window.set_bounds` | `control` | `windowId*`, `x*`, `y*`, `width*` (≥ 200), `height*` (≥ 200) | `ok`, `bounds`, `revision` | P1 |

`window.snapshot` liefert das ganze Fenster so, wie der Browser es zusammensetzt: Sidebar,
Toolbar und Flächen zusammen mit dem Seiteninhalt. Das Bild ist eine Kopie der Ausgabe
des Fenster-Compositors im Browserprozess. Es fragt den Fensterserver nicht nach Pixeln,
braucht deshalb kein Bildschirmaufnahme-Recht und hängt nicht davon ab, was auf dem
Bildschirm zu sehen ist: Ein Fenster, das unter anderen Fenstern liegt, wird vollständig
erfasst. Das ist der Bildweg des fokusfreien Testmodus (`docs/TESTING.md`).

- Ohne `windowId` gilt das Fenster des Aufrufers, sonst das erste Fenster des Profils.
- Auf einem Bildschirm mit ganzzahligem Skalierungsfaktor ist das Raster in logischen
  Punkten; ein Bildpunkt entspricht dann einem Punkt der `bounds` aus `window.list`.
- Das Werkzeug antwortet **verzögert** (5.5) mit dem nächsten Bild des Compositors,
  Budget 15 s. Bleibt das Bild aus, ist die Antwort `job_failed`; es gibt keinen stillen
  Rückfall auf das Bild ohne Seiteninhalt.
- Ein ausgeblendetes oder minimiertes Fenster zeichnet nicht; das beantwortet das
  Werkzeug sofort mit `conflict`. Dasselbe gilt für ein Fenster auf einem anderen Space,
  wenn Chromium dessen Compositor angehalten hat; sonst liefert es ein Bild oder nach
  15 s `job_failed`.
- **Natives Material fehlt (#93).** Den Glas-Hintergrund des Fensters, auf dem die
  angedockte Sidebar liegt (`NSGlassEffectView`), zeichnet AppKit unter dem Compositor.
  Das Bild enthält dort nur den hellen Schleier der Oberfläche: im dunklen Erscheinungsbild
  wirkt die Sidebar hellgrau mit heller Schrift, obwohl sie auf dem Bildschirm dunkel und
  gut lesbar ist. Die Antwort sagt das auf macOS mit `nativeMaterial: "omitted"`. Kontrast
  und Farbe der Sidebar lassen sich deshalb nicht aus `window.snapshot` ablesen; dafür
  braucht es eine echte Bildschirmaufnahme. Das Feld steht auf macOS immer, denn der
  Handler sieht nicht, welche Darstellung das Fenster gerade nutzt: Mit deckender
  Darstellung (Transparenz reduzieren, Energiesparen oder Einstellung) gibt es kein
  natives Material, und das Bild stimmt trotz des Felds.
- Ein PNG über 3 MB ist `job_failed`; dann das Fenster verkleinern.

### 6.3 Workspaces und Seitenbaum

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `workspace.list` | `read_structure` | `windowId` | `workspaces[]`: `id`, `name`, `active`, `order`, `tabCount` | P0 |
| `workspace.create` | `control` | `windowId*`, `name*` (≤ 120), `icon` | `ok`, `workspaceId`, `revision` | P1 |
| `workspace.rename` | `control` | `workspaceId*`, `name*` (≤ 120) | `ok`, `revision` | P1 |
| `workspace.delete` | `manage` | `workspaceId*`, `confirm*` | `ok`, `revision` | P1 |
| `workspace.activate` | `control` | `workspaceId*` | `ok`, `revision` | P1 |
| `workspace.export` | `manage` | `workspaceId*`, `path*` (neue Datei direkt im Download-Ordner) | `path`, `sha256`, `records` | P3 |
| `workspace.import` | `manage` | `path*`, `mode*` (`merge`) | `imported`, `skipped`, `revision` | P3 |
| `tree.snapshot` | `read_structure` | `windowId` | `workspaces[]` mit `nodes[]` (Ordner, Reihenfolge, Splits, gespeicherte Seiten) | P0 |
| `folder.create` | `control` | `workspaceId*`, `title*` (1…120), `parentFolderId` | `ok`, `folderId`, `revision` | P3 |
| `folder.rename` | `control` | `folderId*`, `title*` (1…120) | `ok`, `revision` | P3 |
| `folder.move` | `control` | `folderId*` und genau eins von `intoFolderId`, `beforeNodeId`, `afterNodeId`, `toRoot` (`true`) | `ok`, `revision` | P3 |
| `folder.dissolve` | `control` | `folderId*` | `ok`, `moved`, `revision` | P3 |
| `folder.delete` | `manage` | `folderId*`, `confirm*` | `ok`, `revision` | P3 |

`workspace.delete` verlangt den Scope `manage` **und** `confirm: true`; das Schema, die
Dispatch-Tabelle und diese Doku sagen dasselbe.

**Ordner (Z7).** Die `folder.*`-Werkzeuge schreiben über denselben
`SidebarTreeController`, den Menü und Drag-and-drop der Seitenleiste nutzen; ein Ordner
von hier landet also in derselben Undo-Historie. Pfadschutz: Nur lebende Ordner werden
umbenannt, verschoben, aufgelöst oder gelöscht (eine gespeicherte Seite als `folderId` ist
`invalid_params`); ein Ziel muss im selben Workspace liegen, sonst `unsupported`, weil nur
die Seitenleiste dabei die Website-Sitzungen umzieht; ein Ordner wandert nie in sich selbst
oder einen Unterordner (`conflict`). Titel sind nach dem Trimmen 1…120 Zeichen ohne
Steuerzeichen. `folder.dissolve` rückt den Inhalt in seiner Reihenfolge an die Stelle des
Ordners und entfernt dann den leeren Ordner; nichts wird geschlossen oder gelöscht.
`folder.delete` entfernt auch die gespeicherten Seiten im Ordner und verlangt deshalb
`manage` und `confirm: true`.

**Wohin `workspace.export` schreibt.** Über die Kontrollfläche schreibt ein Client mit
`manage` eine Datei, deren Pfad er wählt. Deshalb gilt:

| Fall | Antwort |
|---|---|
| neue Datei direkt im Download-Ordner des Profils | Erfolg, die Datei entsteht mit Modus `0600` |
| anderer Ort, Unterordner des Download-Ordners, Pfad mit `..` oder durch einen Symlink | `not_allowed`, nichts wird geschrieben |
| Name ist selbst ein Symlink | `invalid_params`, das Ziel des Symlinks bleibt unberührt |
| Name existiert bereits | `conflict`, die vorhandene Datei bleibt unverändert |

Maßgeblich ist der in den Browser-Einstellungen gewählte Download-Ordner. Ist dieser
Ordner selbst ein Symlink, gilt das als Entscheidung des Nutzers, und sowohl seine
Schreibweise als auch das aufgelöste Ziel sind erlaubt. Der manuelle Export in den
Einstellungen läuft nicht über dieses Werkzeug und bleibt unverändert.

`workspace.import` zählt ganze Workspaces, nicht Seiten: `imported` nennt die neu
angelegten, `skipped` die schon vorhandenen, auch einen Workspace ohne gespeicherte Seiten.
Ein zweiter Import derselben Datei antwortet `imported: 0`, `skipped: 1`. Die Antwort kommt
erst nach dem Commit der Transaktion: ein Erfolg heißt, dass die Workspaces gespeichert
sind, ein Fehlschlag kommt als `job_failed`, ein parallel geänderter Bestand als `conflict`.

### 6.4 Tabs

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `tab.list` | `read_structure` | `windowId`, `workspaceId` | `tabs[]`: `id`, `title`, `url`, `index`, `active`, `pinned`, `saved`, `sleeping`, `splitId`, `paneIndex` | P0 |
| `tab.open` | `control` | `url*`, `workspaceId`, `index` (≥ 0), `background` (Default `false`) | `ok`, `tabId`, `revision` | P1 |
| `tab.close` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.activate` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.move` | `control` | `tabId*`, `index` **oder** `intoFolderId` | `ok`, `revision` | P1 |
| `tab.save` | `control` | `tabId*`, `favorite` (Default `false`) | `ok`, `nodeId`, `revision` | P1 |
| `tab.archive` | `control` | `tabId` **oder** `splitId` | `ok`, `archiveId`, `revision` | P1 |
| `tab.restore` | `control` | `archiveId*` | `ok`, `tabId`, `revision` | P1 |
| `tab.sleep` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.wake` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.duplicate` | `control` | `tabId*` | `ok`, `tabId`, `revision` | P1 |
| `tab.navigate` | `control` | `tabId*`, `url*`, `wait` (`load`\|`domcontentloaded`\|`commit`, Default `commit`) | `ok`, `committedUrl`, `revision` | P1 |
| `tab.reload` | `control` | `tabId*`, `hard` (Default `false`) | `ok`, `revision` | P1 |
| `tab.stop` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.back` | `control` | `tabId*` | `ok`, `revision` | P1 |
| `tab.forward` | `control` | `tabId*` | `ok`, `revision` | P1 |

**Tab-IDs.** `tab.open` antwortet mit einer prozesslokalen ID `runtime:<handle>`, solange
der Tab noch nicht im gemeinsamen Baum registriert ist; sobald die Brücke ihn registriert
hat, meldet `tab.list` die dauerhafte UUID. Beide Formen akzeptiert jeder `tabId`-
Parameter (`tab.*`, `split.*`, `page.*`, `devtools.*`). Clients dürfen die ID deshalb
nicht über den Registrierungsmoment hinweg als stabil ansehen: entweder die von
`tab.open` gelieferte ID sofort verwenden oder die dauerhafte ID aus `tab.list` neu
lesen. Eine `runtime:`-ID gilt nur für den laufenden Prozess; nach einem Neustart ist sie
`not_found`. Direkt nach `tab.open` ist die Seite noch nicht geladen, ein sofortiges
`page.*` kann deshalb `unsupported` oder `job_failed` liefern; zuerst `page.wait_for`
aufrufen oder wiederholen.

**`tab.navigate`** antwortet erst, wenn die Navigation committet und die Wartebedingung
erfüllt ist, und nennt dann die committete URL, nach einer Weiterleitung also das Ziel.
Das Budget beträgt 30 s. Läuft es ab oder committet die Navigation nicht (Abbruch,
Download), antwortet das Werkzeug `job_failed`; schließt der Tab, `conflict`. Bei
abgelaufenem Budget kann die Navigation weiterlaufen.

`tab.open` und `tab.navigate` nehmen nur `http`, `https`, `chrome` und `about`. URLs, die
keine Seite öffnen, sondern auf den Browser wirken (`chrome://quit/`, `chrome://restart/`,
die Renderer-Debug-URLs wie `chrome://kill/`), antworten `unsupported`.

`tab.close` wirkt nur auf offene Tabs. `tree.snapshot` listet auch temporäre Zeilen eines
anderen Geräts, die hier keinen Tab haben; für sie antwortet es `not_found`.

### 6.5 Splits

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `split.create` | `control` | `tabId*`, `secondTabId*`, `layout*` (`side_by_side`\|`stacked`) | `ok`, `splitId`, `revision` | P1 |
| `split.add` | `control` | `splitId*`, `tabId*` | `ok`, `splitId`, `revision` | P1 |
| `split.layout` | `control` | `splitId*`, `layout*` (`side_by_side`\|`stacked`), `reverse` (Default `false`) | `ok`, `revision` | P1 |
| `split.ratio` | `control` | `splitId*`, `divider*` (≥ 0), `ratio*` (0…1) | `ok`, `revision` | P1 |
| `split.focus` | `control` | `splitId*`, `paneIndex*` (≥ 0) | `ok`, `revision` | P1 |
| `split.dissolve` | `control` | `splitId*` | `ok`, `tabIds`, `revision` | P1 |

Ein Split hält höchstens vier Panes; `split.add` auf einen vollen Split antwortet
`split_limit` und lässt den Zustand unverändert. Die Kontrollfläche kennt zwei
Anordnungen (`side_by_side`, `stacked`), die Oberfläche neun (Vertragslücke 3).

### 6.6 Seiten

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `page.evaluate` | `page_script` | `tabId*`, `expression*` (≤ 1 MiB), `awaitPromise` (Default `true`), `frameId` | `value` (JSON-Wert) | P0 |
| `page.screenshot` | `read_content` | `tabId*`, `fullPage` (Default `false`), `format` (`png`) | `dataBase64`, `width`, `height` | P0 |
| `page.content` | `read_content` | `tabId*`, `format*` (`html`\|`text`), `frameId` | `format`, `content` | P1 |
| `page.wait_for` | `read_content` | `tabId*`, `timeoutMs*` (0…60000), `selector` **oder** `text` **oder** `urlPattern` | `matched` | P1 |
| `page.click` | `page_script` | `tabId*`, `ref` \| `selector` \| `text` \| `x`+`y`, `button` (`left`\|`right`\|`middle`), `clickCount` (1…3), `changes` | `ok`, `changes` | P1 |
| `page.type` | `page_script` | `tabId*`, `text*`, `ref` \| `selector`, `clear` (Default `false`), `changes` | `ok`, `changes` | P1 |
| `page.key` | `page_script` | `tabId*`, `key*`, `ref`, `modifiers` (`alt`\|`ctrl`\|`meta`\|`shift`), `changes` | `ok`, `changes` | P1 |
| `page.pdf` | `read_content` | `tabId*`, `path*` | `path`, `sha256` | P1 |
| `page.snapshot` | `read_content` | `tabId*`, `interactive`, `maxChars` (500…200000, Default 20000), `role`, `text`, `frameId` | `snapshot`, `url`, `truncated` (nur wenn gekürzt) | P3 |
| `page.frames` | `read_content` | `tabId*` | `frames[]`: `frameId`, `parentFrameId`, `url`, `origin`, `sameOrigin`, `outOfProcess`; `truncated` | P3 |
| `page.console` | `read_content` | `tabId*`, `since`, `limit` (1…500), `errorsOnly`, `stop` | `entries[]`, `next`, `dropped`, `hiddenForeign`, `started` | P3 |
| `page.hover` | `page_script` | `tabId*`, `ref` \| `x`+`y`, `changes` | `ok`, `changes` | P3 |
| `page.drag` | `page_script` | `tabId*`, `fromRef` \| `fromX`+`fromY`, `toRef` \| `toX`+`toY`, `steps` (1…50), `changes` | `ok`, `changes` | P3 |
| `page.scroll` | `page_script` | `tabId*`, `ref` und/oder `deltaX`/`deltaY` (±100000), `x`+`y`, `changes` | `ok`, `changes` | P3 |
| `page.check` | `page_script` | `tabId*`, `ref*`, `checked` (Default `true`), `changes` | `ok`, `changed`, `changes` | P3 |
| `page.select` | `page_script` | `tabId*`, `ref*`, `value` \| `label` \| `index`, `changes` | `ok`, `value`, `changed`, `changes` | P3 |

Die vier DevTools-gestützten `page.*`-Werkzeuge antworten **verzögert** (siehe 5.5): der
Handler schickt den DevTools-Befehl ab und antwortet aus dessen Callback, statt den
UI-Thread zu blockieren. Je Werkzeug gilt ein Zeitbudget — 5 s für `page.evaluate` und
`page.content`, 15 s für `page.screenshot`, `page.wait_for` standardmäßig 5 s und
höchstens 60 s. Ein überschrittenes Budget ist `job_failed` mit dem Grund, kein Hänger.
`page.wait_for` prüft höchstens einmal gleichzeitig und wartet nach jeder Antwort 100 ms,
eine langsame Seite wird also nur seltener geprüft, und trennt seine DevTools-Sitzung mit
der Antwort. Bei Ablauf liefert es regulär `matched: false`. `page.content` kennt in diesem Build nur
`html` und `text`; `accessibility` lehnt der Handler mit `invalid_params` ab
(Vertragslücke 7). Alle `page.*`-Werkzeuge arbeiten nur auf `http(s)`-Seiten.

**Snapshot und Referenzen (P12).** `page.snapshot` liest den Accessibility-Baum über
eine kurzlebige DevTools-Sitzung und schreibt je Element eine Zeile. Die Zeilen sind
bewusst knapp, denn ein Agent liest jedes Zeichen (#72):

| Zeile | Bedeutung |
|---|---|
| `role "Name" = "Wert" [Zustände] [ref=e14]` | Element mit Namen |
| `role [Zustände]: Text [ref=e21]` | Element ohne Namen (Listeneintrag, Absatz, Statuszeile), beschrieben durch seinen Text |
| `text: Seitentext` | Text außerhalb eines solchen Elements, ohne Referenz |

Der volle Baum rückt jede Zeile unter ihrem Elternelement mit `- ` ein; ein Element, unter
dem nur Text steht, trägt den Text in seiner eigenen Zeile, die Textzeilen entfallen.
`interactive: true` liefert nur bedienbare Elemente, `role` und `text` filtern. Eine
gefilterte Liste ist flach (ohne Einrückung und `- `), mit `role` entfällt das Rollenwort
(`role: "listitem"` liefert je Eintrag nur seinen Text, ein verschachtelter Eintrag steht
in eigener Zeile). Mit `interactive` oder `role` tragen nur bedienbare Elemente eine
Referenz; ein Treffer von `text` behält seine, damit `page.scroll` oder `page.hover` ihn
ohne vollen Baum erreichen. Fettes, Kursives und Code im Fließtext liest der Text mit;
zwei Textstücke verbindet ein Leerzeichen, auch wenn sie im Satz aneinanderstoßen
(`1.<b>20</b>` wird `1. 20`). Listenmarker erscheinen nie, `level` nur bei Überschriften, Baum-
und Tabellenzeilen. Die Antwort nennt `snapshot` und `url`, `truncated: true` nur, wenn
`maxChars` gekürzt hat; den Tab-Titel liefert `tab.list`.

Die Referenz `e<N>` ist die DevTools-Backend-Knoten-ID des Elements: sie bleibt gültig,
solange das Element lebt, auch über Aufrufe hinweg, und kodiert nie einen Selektor.
`page.click`, `page.type`, `page.key` und die Zeigerwerkzeuge nehmen sie als `ref`; eine
veraltete Referenz antwortet `not_found` („take a new page.snapshot“). Namen, Werte und
Texte sind auf 160 Byte gekürzt, ohne Steuer- und Richtungszeichen. Seitentext steht mit
`\[`, `\]` und `\\` statt `[`, `]` und `\`, in Anführungszeichen zusätzlich `\"` statt `"`,
damit er keine Referenz vortäuschen kann; die echte Referenz steht immer unmaskiert am
Zeilenende.

**Änderungsbericht (P12).** Jedes Eingabewerkzeug (`page.click`, `page.type`, `page.key`,
`page.hover`, `page.drag`, `page.scroll`, `page.check`, `page.select`) liest vor und
350 ms nach der Aktion die bedienbaren Elemente und antwortet zusätzlich mit `changes`:
`added`, `removed`, `changed` (je höchstens 25, Rest in `more`; leere Listen fehlen, eine
Aktion ohne sichtbare Wirkung antwortet `{}`) im selben Dokument, `navigated` + `url` nach
einem Dokumentwechsel, `available: false`, wenn die Seite nicht lesbar war, oder
`tabClosed`. Jeder Eintrag ist eine Snapshot-Zeile mit Verweis am Ende, bei `changed` mit
dem Zustand nach der Aktion. Der Fokus zählt nicht als Änderung eines Elements; hat ein
anderes Element ihn übernommen, nennt `focus` dessen Verweis (nach `page.key Tab` oft die
ganze Wirkung). `changes: false` lässt beide Lesungen weg. Ein Agent sieht so ohne zweiten
Snapshot, was seine Aktion bewirkt hat.

**Frames (Z7).** `frameId` stammt aus `page.frames`. Ein Frame mit fremdem Origin
verlangt zusätzlich `page_script` (`scope_denied`), ein Frame in einem anderen
Renderer-Prozess ist über die Tab-Sitzung nicht erreichbar (`unsupported`). Referenzen aus
Subframes desselben Prozesses klicken die Eingabewerkzeuge direkt an.

**Konsole (Z7).** Der erste `page.console`-Aufruf eines Tabs startet die Aufzeichnung
(`started: true`); danach liefert jeder Aufruf die Zeilen ab `since` (aus `next` des
vorigen Aufrufs), höchstens `limit`. Je Tab bleiben höchstens 1000 Zeilen zu je 2000 Byte
im Speicher, nichts auf der Platte; verworfene Zeilen zählt `dropped`. Ungefangene
Ausnahmen kommen als Zeilen der Stufe `error`. Zeilen fremder Frames gibt es nur mit
`page_script`, sonst zählt `hiddenForeign` sie. `stop: true` beendet die Aufzeichnung.

**Zeigerwerkzeuge (Z7).** `page.hover`, `page.drag` und `page.scroll` senden echte
Mausereignisse über `Input.dispatchMouseEvent`. `page.drag` zieht mit gedrückter
Maustaste in `steps` Schritten; eine Quelle, die nativen Drag-and-drop starten würde
(`draggable`, Links, Bilder), antwortet `unsupported`, und das Ziel muss schon sichtbar
sein. `page.check` klickt nur, wenn der Zustand abweicht, und prüft danach nach; ein
Optionsfeld lässt sich nicht abwählen (`invalid_params`). `page.select` gilt für native
`<select>`-Elemente; eigene Listen bedient `page.click`.

**`page.pdf`** rendert den Tab über eine kurzlebige DevTools-Sitzung
(`Page.printToPDF`), schreibt die Bytes an den absoluten `path` (höchstens 4096 Bytes, ohne
`..`) und nennt `path` und die SHA-256 der geschriebenen Bytes. Der Client wählt den Pfad;
anders als `workspace.export` ist er nicht auf den Download-Ordner begrenzt.

### 6.7 Lesezeichen, Verlauf, Downloads

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `bookmark.list` | `read_content` | `parentId` | `bookmarks[]`: `id`, `kind`, `title`, `url`, `parentId`, `index` | P2 |
| `bookmark.create` | `manage` | `title*` (≤ 200), `url`, `parentId`, `index`, `kind` (`bookmark`\|`folder`) | `ok`, `bookmarkId`, `revision` | P2 |
| `bookmark.move` | `manage` | `bookmarkId*`, `index*`, `parentId` | `ok`, `revision` | P2 |
| `bookmark.delete` | `manage` | `bookmarkId*`, `confirm*` | `ok`, `revision` | P2 |
| `history.search` | `read_content` | `query`, `from`, `to`, `limit` (1…1000, Default 100) | `entries[]`: `id`, `url`, `title`, `visitedAt`, `transition` | P2 |
| `history.delete` | `manage` | `url` **oder** `from`/`to`, `confirm*` | `ok`, `deleted`, `revision` | P2 |
| `download.list` | `read_content` | – | `downloads[]`: `id`, `filename`, `state` (`pending`\|`in_progress`\|`paused`\|`completed`\|`cancelled`\|`interrupted`), `bytesReceived`, optional `url`, `totalBytes`, `path` | P2 |
| `download.pause` | `manage` | `downloadId*` | `ok`, `revision` | P2 |
| `download.resume` | `manage` | `downloadId*` | `ok`, `revision` | P2 |
| `download.cancel` | `manage` | `downloadId*` | `ok`, `revision` | P2 |
| `download.open` | `manage` | `downloadId*`, `confirm*` | `ok`, `path`, `revision` | P2 |

`history.delete` nimmt entweder `url` (alle Besuche dieser Adresse) oder `from` und
`to` (ISO-8601 UTC, `from` nach 1970 und vor `to`), nie beides. Es zählt die sichtbaren
Besuche und löscht sie danach über `HistoryService`; `deleted` ist diese Zahl. Bei `url`
geht die Adresse samt allen Besuchen, auch wenn sie nur per Sync bekannt ist, dann ist
`deleted` 0. Beim Fenster löscht Chromium zusätzlich die Weiterleitungsquellen der
Besuche mit, sie zählen nicht mit. Eine Adresse mit Lesezeichen behält ihre Zeile, ihre
Besuche gehen; diese Löschung erreicht andere Geräte nicht. Die Antwort kommt wie bei
`history.search` verzögert. Läuft das Budget beim Zählen
ab, wird nichts gelöscht; läuft es beim Löschen ab, meldet `job_failed` ein offenes
Ergebnis, die Löschung kann noch zu Ende laufen. Sperrt eine Richtlinie das Löschen,
antwortet das Werkzeug `conflict`.

`download.open` startet die Datei mit ihrer Standardanwendung und wirkt nur auf
abgeschlossene Downloads. Auf einem laufenden Download antwortet es `conflict` und merkt
kein Öffnen nach Abschluss vor.

`bookmark.create`, `bookmark.move` und `bookmark.delete` lehnen die UUID des unsichtbaren
Wurzelknotens mit `invalid_params` ab; adressierbar sind die Ablagen und alles darunter.

`history.search` antwortet verzögert (5.5): die Verlaufsdatenbank antwortet nur
asynchron. Ein leeres Ergebnis ist regulär (`entries: []`), kein Fehler.

### 6.8 Erweiterungen, Einstellungen, Privatsphäre

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `extension.list` | `read_structure` | – | `extensions[]`: `id`, `name`, `version`, `enabled`, `source` (`store`\|`unpacked`\|`verified_ubo_classic`) | P2 |
| `extension.enable` | `admin` | `extensionId*` | `ok`, `revision` | P2 |
| `extension.disable` | `admin` | `extensionId*` | `ok`, `revision` | P2 |
| `extension.install` | `admin` | `source*` (`store`\|`verified_ubo_classic`), `extensionId` (Pflicht bei `store`), `confirm` (ohne Rückfrage, siehe 7.5) | `ok`, `extensionId`, `requiresRestart`, `revision`; dazu `source`, `installed`, `state`, `silent`, bei `store` `name`, `version`, `enabled` | P2 |
| `extension.uninstall` | `admin` | `extensionId*`, `confirm*` | `ok`, `revision` | P2 |
| `settings.get` | `read_structure` | `key*` (Allowlist) | `key`, `value` | P2 |
| `settings.set` | `admin` | `key*` (Allowlist), `value*` (string, number oder boolean) | `ok`, `key`, `value`, `revision` | P2 |
| `privacy.mode` | `read_structure` | `mode` (`standard`\|`more_protection`) | `mode`, `revision` | P2 |

`privacy.mode` ohne `mode` liest den Modus und verlangt dafür `read_structure`; mit
`mode` setzt es ihn und verlangt **zusätzlich** `control`, sonst antwortet der Browser
`scope_denied`. Das Schema führt nur einen Scope je Werkzeug und kann diese Teilung nicht
ausdrücken (Vertragslücke 5). Das Lesen lässt die Revision unverändert (5.5). Das frühere
`max_compatibility` ist aus dem Vertrag entfernt, weil es keinen eigenen Produktzustand
hat; ein solcher Aufruf antwortet `unsupported`.
Ist der Modus per Richtlinie verwaltet, bleibt er unverändert (`conflict`). In der
Oberfläche heißt `standard` „Maximale Website-Kompatibilität", `more_protection` heißt
„Mehr Schutz".

`settings.get`/`settings.set` erreichen nur die neun Schlüssel der Allowlist
(`ahoi.appearance.glass_enabled`, `…sidebar_page_tint_enabled`, `…bookmark_shelf_visible`,
`…favorites_visible`, `…sidebar_density`, `ahoi.navigation.floating_auto_hide_enabled`,
`…floating_reveal_notch_enabled`, `…floating_auto_hide_delay_ms`,
`ahoi.privacy.global_mode`); jeder andere Schlüssel liefert `not_allowed`. Die Liste steht
im Code (`handlers/settings_actions.cc`), nicht in einer Konfigurationsdatei
(Vertragslücke 12). Ein richtliniengesteuerter Schlüssel bleibt unverändert (`conflict`).

### 6.9 Sitzungen, Export, Sync

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `session.list` | `read_structure` | `windowId` | `sessions[]`: `id`, `name`, `windowId`, `workspaceId`, `tabCount`, `updatedAt` | P3 |
| `session.restore` | `manage` | `sessionId*` | nicht verfügbar: immer `unsupported` | P3 |
| `session.save` | `manage` | `windowId`, `name` (≤ 120) | nicht verfügbar: immer `unsupported` | P3 |
| `sync.status` | `read_structure` | – | `enabled`, `state` (`idle`\|`syncing`\|`error`\|`disabled`), `lastSyncAt`, `pendingChanges`, `revision` | P3 |
| `sync.trigger` | `manage` | – | `ok`, `startedAt`, `revision` | P3 |

`workspace.export` und `workspace.import` stehen in 6.3, gehören aber ebenfalls zu P3.

Ahoi speichert keine benannten Sitzungen. Chromium stellt nur die implizite letzte Sitzung
wieder her, deshalb sind `session.save` und `session.restore` nicht verfügbar. Einen
Fensterzustand sichert `workspace.export`.

**Was `sync.trigger` leistet.** Der Aufruf lädt lokale Änderungen sofort hoch. Er holt
aber nichts ab: `CKSyncEngine` liest die Änderungsliste der Datenbank nur bei einem Push
oder wenn die App in den Vordergrund kommt, und eine öffentliche Schnittstelle, das zu
erzwingen, gibt es nicht. Dasselbe gilt für „Jetzt synchronisieren" und den periodischen
Lauf. Zwischen zwei Geräten erledigt das der Push; ein verpasster Push heilt beim nächsten
Aktivieren oder Start. `revision` ist die Revision der Kontrollfläche und `lastSyncAt`
bleibt `null`, beide sagen nichts über den Zeitpunkt eines Sync-Laufs.

### 6.10 DevTools und HTTP-Auth

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `devtools.open` | `manage` | `tabId*` | `ok`, `revision` | P3 |
| `devtools.header_rules` | `manage` | `tabId`, `rules` (Array aus `pattern` und `headers[]` mit `name`/`value`; ohne `rules` lesen, mit `rules` ersetzen) | `rules`, `revision` | P3 |
| `devtools.cookies` | `read_content` | `tabId`, `url` | `cookies[]`: `name`, `domain`, `path`, `secure`, `httpOnly`, `expiresAt` | P3 |
| `http_auth.list` | `read_structure` | – | `credentials[]`: `id`, `realm`, `username`, `hasSecret` | P3 |
| `http_auth.add` | `manage` | `realm*`, `username*`, `secretRef*` | nicht verfügbar: immer `unsupported` | P3 |
| `http_auth.remove` | `manage` | `realm*`, `username*` | `ok`, `revision` | P3 |

**Ein Steueraufruf schreibt kein Geheimnis.** Zugangsdaten entstehen nur nach einer
Anmeldung, die die Netzwerkschicht bestätigt hat (`RecordSuccessfulAuthentication`).
`http_auth.add` prüft deshalb nur seine Parameter, antwortet `unsupported` und ändert den
Speicher nicht (Nutzerentscheidung vom 1. November 2026, AC-53). `http_auth.remove` löscht
den Eintrag im echten Speicher. `http_auth.list` liest nur Metadaten, die kein Passwortfeld
haben.

`devtools.cookies` liefert redigierte Metadaten für genau ein Ziel: `url` oder einen Tab mit
committeter Seite. Ohne beides antwortet es `invalid_params`, die ganze Cookie-Sammlung gibt
es nicht. Cookie-Werte verlassen den Prozess nie: Es gibt weder `includeValues` noch ein
`value`-Feld.

### 6.11 Events

| Tool | Scope | Parameter | Ergebnis | seit Phase |
|---|---|---|---|---|
| `events.subscribe` | `read_content` | `events*` (Array, ≥ 1) | `subscribed` | P1 |
| `events.unsubscribe` | `read_content` | `events` | `subscribed` | P1 |

`events.subscribe` nimmt außerdem `fullUrls` (Default `false`).

| Ereignis | Nutzlast |
|---|---|
| `tab.created` | `tabId`, `windowId`, `workspaceId`, `url`, `index` |
| `tab.closed` | `tabId`, `windowId`, `url`, `index`, `stillOpen` |
| `tab.pinned` | `tabId`, `windowId`, `url`, `index`, `pinned` |
| `workspace.activated` | `windowId`, `workspaceId`, `previousWorkspaceId` |
| `split.changed` | `splitId`, `dissolved`, `workspaceId`, `paneCount`, `tabIds`, `layout`, `ratios` |
| `navigation.committed` | `tabId`, `windowId`, `url`, `sameDocument` |
| `download.finished` | `downloadId`, `url`, `fileName`, `bytes`, `state` |
| `extension.installed` | `extensionId`, `name`, `version`, `isUpdate` |
| `window.opened` / `window.closed` | `windowId`, `isPrivate` |
| `media.started` / `media.stopped` | `tabId`, `windowId`, `url` |
| `page.error` | `tabId`, `windowId`, `url`, `message` (≤ 1000 Byte), `sourceUrl`, `line`; höchstens 20 je Dokument, nur vom Origin der Seite |
| `system.suspended` / `system.resumed` | leer |

Zwei Zustellregeln gelten je Abo (Z8): `url` und `sourceUrl` kommen ohne Query, Fragment
und Zugangsdaten, ebenso jede URL im Text von `page.error.message`, außer der Client setzt
`fullUrls: true`; das Audit nennt den Parameter
dann wie jeden anderen. Ein privates Fenster sendet nur an ein Abo, dessen Token
`read_private` hat (bisher nur `window.opened`/`window.closed`, die Tabs privater Fenster
werden gar nicht beobachtet). Ein neues reguläres Fenster des Profils wird ab
`window.opened` mitbeobachtet. Zum Starten eines Programms je Ereignis siehe
`ahoi events --exec` (6.12).

Peek-Ereignisse (#84) gibt es noch nicht: die Peek-Vorschau lebt in der
Darstellungsschicht (`ui/popup`), die die Kontrollfläche nach `config/overlay-layers.json`
nicht einbinden darf. Sie brauchen erst einen Beobachter in einer tieferen Schicht.

Ein Abo gehört zur Verbindung und endet mit ihr. Beobachtet wird das Fenster des Profils;
ein privates Fenster lässt sich nicht abonnieren: mit `read_private` antwortet es `conflict`,
ohne diesen Scope ist es unsichtbar (`unsupported`).

### 6.12 Kommando `ahoi`

`tools/ahoi-cli` ist ein zweiter, sparsamerer Zugang zur selben Fläche (P12): dasselbe
UNIX-Socket, dasselbe Token, dieselben Scopes, kein TCP-Port, keine Abhängigkeiten
(Node ≥ 20). Token und Socket findet es wie die Bridge (Schlüsselbund, `--token-file`
mit Modus 0600, `AHOI_CONTROL_SOCKET`).

| Befehl | Werkzeug | Ausgabe |
|---|---|---|
| `ahoi tabs` | `tab.list` | eine Zeile je Tab: ID, Merkmale, Titel, URL |
| `ahoi snapshot <tabId> [--interactive] [--role R] [--text T] [--max-chars N] [--frame F]` | `page.snapshot` | Baum mit Verweisen |
| `ahoi click <tabId> <ref\|selector>` | `page.click` | Änderungsbericht (`+` neu, `~` geändert, `-` entfernt) |
| `ahoi type <tabId> <ref\|selector> <text> [--clear]` | `page.type` | Änderungsbericht |
| `ahoi key <tabId> <key> [--ref R] [--modifiers …]` | `page.key` | Änderungsbericht |
| `ahoi batch <json\|datei\|-> [--tab T] [--continue]` | `batch` | eine Zeile je Schritt; `--tab` setzt `tabId` in `page.*`-Schritte ohne eigene |
| `ahoi call <method> [json\|-]` | jedes | JSON |
| `ahoi events <event>… [--full-urls] [--count N] [--exec <programm> [args…]]` | `events.subscribe` | eine JSON-Zeile je Ereignis |
| `ahoi skill install\|update\|status [--target claude\|codex\|all]` | – | Skill für Claude Code und Codex |

`--json` gibt jedes Ergebnis roh aus, `--client <name>` setzt den Namen in der Sidebar.
Exit-Codes: 0 ok, 1 Aufruf oder Stapelschritt fehlgeschlagen, 2 Bedienung oder
Einrichtung, 3 kein brauchbares Token.

**Ausgabe.** Text aus Seiten ist nicht vertrauenswürdig: Steuerzeichen (außer Tab und
Zeilenumbruch), C1-Zeichen und Richtungszeichen werden in Textausgabe durch U+FFFD
ersetzt und in JSON als `\uXXXX` geschrieben. Das Token erscheint nie in der Ausgabe;
käme es in einem Ergebnis vor, wird es durch `[redacted]` ersetzt.

**`--exec`** startet das Programm je Ereignis ohne Shell (`execFile`), reicht das
Ereignis als eine JSON-Zeile auf stdin durch und setzt `AHOI_EVENT`; `AHOI_CONTROL_TOKEN`
wird aus seiner Umgebung entfernt. Programme laufen nacheinander, höchstens 30 s je
Ereignis; mehr als 100 wartende Ereignisse werden verworfen und auf stderr gezählt.
Trennt der Browser die Verbindung („Trennen" in der Sidebar), endet `ahoi events` mit 1.
Dauerhafte Hooks mit Zeitplan oder Hintergrunddienst gibt es nicht (Z8, „später").

**Skill.** `ahoi skill install` legt `skills/ahoi/SKILL.md` unter `CLAUDE_CONFIG_DIR`
(sonst `~/.claude`) und `CODEX_HOME` (sonst `~/.codex`) ab und daneben ein Manifest mit
den Prüfsummen. `update` ersetzt nur Dateien, deren Prüfsumme noch dem Manifest
entspricht; eine fremde, geänderte oder verlinkte Datei bleibt unberührt und der Befehl
endet mit 2.

**Messung (P12 AC7).** `node tools/ahoi-cli/scripts/measure.mjs --token-file <datei>`
führt am laufenden Kandidaten mit Testprofil drei Aufgaben (Formular ausfüllen, Liste
lesen, zwei Tabs abgleichen) einmal mit den bisherigen Werkzeugen und einmal mit Ansicht,
Verweisen und Stapel aus und zählt Aufrufe und Ausgabezeichen. Die Testseiten liefert
ein lokaler Server auf 127.0.0.1, den das Skript selbst startet und beendet.

## 7. Beispiele

Alle Beispiele sind echte ACP/1-Frames, ein Objekt je Zeile. `id` ist frei wählbar;
`revision` wächst mit jeder Mutation. Ein Lesen antwortet in `result`, eine Mutation in
`changed` (siehe 5.5).

### 7.1 Fenster und Tabs auflisten

```json
{"jsonrpc":"2.0","id":1,"method":"window.list","params":{}}
{"jsonrpc":"2.0","id":1,"ok":true,"result":{"windows":[{"id":"w1","title":"AhoiBrowser","bounds":{"x":0,"y":0,"width":1440,"height":900},"workspaceId":"ws-home","isPrivate":false,"focused":true}]}}
{"jsonrpc":"2.0","id":2,"method":"tab.list","params":{"windowId":"w1"}}
{"jsonrpc":"2.0","id":2,"ok":true,"result":{"tabs":[{"id":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","title":"Example Domain","url":"https://example.com/","index":0,"active":true,"pinned":false,"saved":false,"sleeping":false,"splitId":null,"paneIndex":null}]}}
```

### 7.2 Screenshot eines Fensters ziehen

```json
{"jsonrpc":"2.0","id":3,"method":"app.screenshot","params":{"windowId":"w1"}}
{"jsonrpc":"2.0","id":3,"ok":true,"result":{"windowId":"w1","dataBase64":"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFAAH/q842iQAAAABJRU5ErkJggg==","width":1440,"height":900}}
```

Das Bild zeigt Sidebar, Toolbar und Flächen, aber keine Seiteninhalte. Für den reinen
Seiteninhalt ohne Browser-Chrome: `page.screenshot` mit `tabId` und optional
`fullPage: true`.

Das ganze Fenster samt Seiteninhalt liefert `window.snapshot` (6.2), auch wenn das
Fenster verdeckt ist:

```json
{"jsonrpc":"2.0","id":4,"method":"window.snapshot","params":{"windowId":"w1"}}
{"jsonrpc":"2.0","id":4,"ok":true,"result":{"windowId":"w1","dataBase64":"iVBORw0KGgo…","width":1440,"height":900}}
```

`dataBase64` ist hier gekürzt; `width` und `height` sind die Maße des gelieferten Rasters.

### 7.3 Tab öffnen und navigieren

```json
{"jsonrpc":"2.0","id":4,"method":"tab.open","params":{"url":"https://example.com/","workspaceId":"ws-home","background":false,"request_id":"open-example-1"}}
{"jsonrpc":"2.0","id":4,"ok":true,"changed":{"ok":true,"tabId":"runtime:42"},"revision":43}
{"jsonrpc":"2.0","id":5,"method":"tab.navigate","params":{"tabId":"runtime:42","url":"https://example.org/","wait":"commit"}}
{"jsonrpc":"2.0","id":5,"ok":true,"changed":{"ok":true,"committedUrl":"https://example.org/"},"revision":44}
{"jsonrpc":"2.0","id":6,"method":"tab.list","params":{"windowId":"w1"}}
{"jsonrpc":"2.0","id":6,"ok":true,"result":{"tabs":[{"id":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","title":"Example Domain","url":"https://example.org/","index":0,"active":true,"pinned":false,"saved":false,"sleeping":false,"splitId":null,"paneIndex":null}]}}
```

`tab.open` antwortet mit der prozesslokalen ID `runtime:42`, solange der Tab noch nicht im
gemeinsamen Baum registriert ist; `tab.list` nennt danach die dauerhafte UUID. Beide
Formen sind als `tabId` gültig (siehe 6.4), aber nur die UUID ist über den
Registrierungsmoment hinaus stabil. `wait: "commit"` antwortet nach dem Commit der
Navigation und liefert die tatsächlich committete URL; `load` und `domcontentloaded`
warten entsprechend länger. Ein Retry mit derselben `request_id` erzeugt keinen zweiten
Tab.

### 7.4 Split erzeugen und Teiler setzen

```json
{"jsonrpc":"2.0","id":7,"method":"split.create","params":{"tabId":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","secondTabId":"9a8b7c6d-5e4f-4a3b-8c2d-1e0f9a8b7c6d","layout":"side_by_side"}}
{"jsonrpc":"2.0","id":7,"ok":true,"changed":{"ok":true,"splitId":"s3"},"revision":45}
{"jsonrpc":"2.0","id":8,"method":"split.ratio","params":{"splitId":"s3","divider":0,"ratio":0.35}}
{"jsonrpc":"2.0","id":8,"ok":true,"changed":{"ok":true},"revision":46}
{"jsonrpc":"2.0","id":9,"method":"tab.list","params":{"windowId":"w1"}}
{"jsonrpc":"2.0","id":9,"ok":true,"result":{"tabs":[{"id":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","title":"Example Domain","url":"https://example.org/","index":0,"active":true,"pinned":false,"saved":false,"sleeping":false,"splitId":"s3","paneIndex":0},{"id":"9a8b7c6d-5e4f-4a3b-8c2d-1e0f9a8b7c6d","title":"Example Domain","url":"https://example.com/","index":1,"active":false,"pinned":false,"saved":false,"sleeping":false,"splitId":"s3","paneIndex":1}]}}
```

`divider: 0` ist der erste Teiler; `ratio` gilt für den linken bzw. oberen Bereich. Nach
dem Setzen prüft `tab.list`, ob beide Tabs dieselbe `splitId` und verschiedene
`paneIndex` tragen.

### 7.5 uBO Classic installieren

```json
{"jsonrpc":"2.0","id":10,"method":"extension.install","params":{"source":"verified_ubo_classic"}}
{"jsonrpc":"2.0","id":10,"ok":true,"changed":{"ok":true,"extensionId":"<id>","requiresRestart":true},"revision":47}
{"jsonrpc":"2.0","id":11,"method":"extension.list","params":{}}
{"jsonrpc":"2.0","id":11,"ok":true,"result":{"extensions":[{"id":"<id>","name":"uBlock Origin","version":"<version>","enabled":true,"source":"verified_ubo_classic"}]}}
```

Der Aufruf verlangt den Scope `admin` und läuft über den Produktpfad samt
CRX-Prüfsummenprüfung; eine falsche Prüfsumme wird als `package_rejected` abgelehnt.

**Ohne Rückfrage.** Standardmäßig endet die Installation in Chromiums
Berechtigungsdialog, den nur der Nutzer bestätigt. Ist unter *Einstellungen →
AhoiBrowser → Lokale Steuerung* „Erweiterungen ohne Rückfrage installieren“
eingeschaltet (Standard: aus, nur auf diesem Mac) und trägt der Aufruf
`confirm: true`, installiert der Browser ohne Dialog:

```json
{"jsonrpc":"2.0","id":10,"method":"extension.install","params":{"source":"verified_ubo_classic","confirm":true}}
{"jsonrpc":"2.0","id":14,"method":"extension.install","params":{"source":"store","extensionId":"<32 Zeichen a–p>","confirm":true}}
{"jsonrpc":"2.0","id":14,"ok":true,"changed":{"ok":true,"extensionId":"<id>","name":"<name>","version":"<version>","enabled":true,"silent":true,"installed":true,"requiresRestart":false},"revision":48}
```

Bei uBO Classic ändert sich nur der Dialog: Download, SHA-256, CRX3-Nachweis, feste
ID und Version sowie die MV2-Freigabe bleiben gleich. Eine Web-Store-Erweiterung
lädt der Browser über Chromiums Web-Store-Update-Endpunkt; Chromium nimmt nur ein
Paket mit dem Herausgebernachweis des Web Store und genau der angefragten ID an.
Die Antwort kommt erst nach der Installation. Eine von Chromium gesperrte
Erweiterung meldet `job_failed` und bleibt deaktiviert. Jeder Aufruf steht im
Audit. Ohne Schalter oder ohne `confirm` gilt das bisherige Verhalten
(uBO mit Dialog, Web Store `unsupported`).
`requiresRestart: true` bedeutet: die Erweiterung ist erst nach einem Neustart des
Browsers aktiv. Zum Entfernen ist `extension.uninstall` mit `confirm: true` nötig:

```json
{"jsonrpc":"2.0","id":12,"method":"extension.uninstall","params":{"extensionId":"<id>","confirm":true}}
```

### 7.6 Auf Seitenzustand warten und prüfen

```json
{"jsonrpc":"2.0","id":13,"method":"page.wait_for","params":{"tabId":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","selector":"h1","timeoutMs":5000}}
{"jsonrpc":"2.0","id":13,"ok":true,"result":{"matched":true}}
{"jsonrpc":"2.0","id":14,"method":"page.wait_for","params":{"tabId":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","text":"Nicht vorhanden","timeoutMs":2000}}
{"jsonrpc":"2.0","id":14,"ok":true,"result":{"matched":false}}
{"jsonrpc":"2.0","id":15,"method":"page.screenshot","params":{"tabId":"7f3c1a2e-4b5d-4c6e-8f90-1a2b3c4d5e6f","fullPage":true}}
{"jsonrpc":"2.0","id":15,"ok":true,"result":{"dataBase64":"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFAAH/q842iQAAAABJRU5ErkJggg==","width":1280,"height":2400}}
```

`matched: false` ist ein reguläres Ergebnis, kein Fehler: der Aufruf hängt nie über
`timeoutMs` hinaus. Die drei Aufrufe antworten verzögert (5.5); ihre Antworten können
deshalb in anderer Reihenfolge eintreffen als die Anfragen.

## 8. Grenzen

| Grenze | Bedeutung |
|---|---|
| Keine Passwortwerte | Es gibt kein Werkzeug, das ein gespeichertes Passwort oder ein Formularfeld im Klartext liefert oder ein Passwort schreibt; `http_auth.add` ist nicht verfügbar (siehe 6.10) |
| Kein Netz-Listener | Nur der lokale UNIX-Socket; kein TCP, kein UDP, kein Cloud-Relay, kein Fernzugriff |
| Keine synthetischen Dialoge | Native Bestätigungen (Berechtigungen, JavaScript-Dialoge, Download-Rückfragen, Passwort-Reveal) werden nie ausgelöst; `confirm: true` ist ein Vertragsflag, kein UI-Dialog |
| Kein Ersatz für die UI-Abnahme | Sichtbare Kriterien (Einstellungsseite, Sidebar-Indikator, Audit-Ansicht, Split-Darstellung) brauchen weiterhin eine Sichtprüfung am installierten Kandidaten |
| Keine zweite Zustandsquelle | Handler rufen bestehende Dienste (`SessionBridge`, `TabStripModel`, `CommandService`); die Kontrollfläche hält keinen eigenen Zustand |
| Kein CDP für native Flächen | Sidebar, Tab-Baum, Workspaces und Splits haben kein DOM; `page.*` gilt nur für Webinhalte, und nur auf `http(s)`-Seiten — andere Schemata antworten `unsupported` |
| Keine Cookie-Werte | `devtools.cookies` liefert Metadaten für ein benanntes Ziel, nie Werte und nie die ganze Sammlung (siehe 6.10) |
| Keine privaten Fenster ohne Scope | Ohne `read_private` fehlen private Fenster in `window.list`, und ein privater `windowId` wird wie ein unbekanntes Fenster abgewiesen (siehe 2.4) |
| Keine profilübergreifenden Reads | Eine Verbindung liest nur das Profil, dessen Socket sie geöffnet hat |
| Nicht verfügbare Werkzeuge | `http_auth.add`, `session.save` und `session.restore` antworten immer `unsupported` (siehe 6.9, 6.10) |
| Werkzeuge ohne Handler | Keine. Alle 94 Werkzeuge sind gebunden (`batch` im Server, alle anderen in der Dispatch-Tabelle) |
| Keine blockierenden Wartezeiten | Chromium verbietet blockierende Wartezeiten auf dem UI-Thread. `history.search`, `tab.navigate`, `workspace.import`, `window.snapshot`, `page.evaluate`, `page.screenshot`, `page.content` und `page.wait_for` antworten deshalb verzögert aus dem Dienst-Callback (5.5); solange sie laufen, bleibt die Oberfläche bedienbar. Ein Zeitbudget je Werkzeug (Auswertung und Inhalt 5 s, Screenshot und Fensterbild 15 s, `page.wait_for` standardmäßig 5 s, höchstens 60 s) begrenzt den Lauf; eine Überschreitung ist `job_failed`, kein Hänger |
| Seiteninhalt nicht im Fenster-Screenshot | `app.screenshot` zeichnet den Views-Baum (Sidebar, Toolbar, Flächen) ohne Seiteninhalte; Seiteninhalte liefert `page.screenshot`, das ganze Fenster samt Seite `window.snapshot` |
| Fensterbild ohne natives Material | `window.snapshot` kopiert den Compositor; das AppKit-Glas unter ihm (Fensterhintergrund, angedockte Sidebar) fehlt im Bild, die Sidebar wirkt dort hell. Die Antwort meldet das auf macOS mit `nativeMaterial: "omitted"` (#93) |
| Fensterbild braucht einen zeichnenden Compositor | `window.snapshot` kopiert das nächste Bild des Fenster-Compositors. Ein ausgeblendetes oder minimiertes Fenster antwortet `conflict`, ein Fenster auf einem anderen Space ebenfalls, sofern Chromium dessen Compositor angehalten hat. Ob der Compositor bei gesperrtem Bildschirm oder schlafendem Display weiterzeichnet, entscheidet macOS; bleibt das Bild aus, ist die Antwort nach 15 s `job_failed` |
| Screenshot-Größe | `page.screenshot` lehnt Bilder über 3 MiB mit `job_failed` ab, `window.snapshot` Bilder über 3 MB; `app.screenshot` hat keine eigene Grenze, dort ist das 4-MiB-Frame-Limit die Schranke (Vertragslücke 13) |

## 9. Fehlerbehebung

| Symptom | Ursache | Abhilfe |
|---|---|---|
| `ahoi-mcp: AhoiBrowser control socket not found at …` (Exitcode 2) | Steuerung aus, Browser beendet oder falsches Profil | Steuerung in den Einstellungen einschalten, Browser starten, `AHOI_CONTROL_SOCKET` auf das richtige Profil setzen |
| `ahoi-mcp: no control token` (Exitcode 3) | Keychain-Eintrag fehlt oder Token-Datei fehlt/ist zu offen | Token in der UI erzeugen — der Browser legt es unter dem Account = Token-ID ab — und den Keychain-Weg mit `--keychain-account <Token-ID>` nutzen, oder `--token-file` mit Modus `0600` verwenden |
| `unauthorized` | Token falsch, widerrufen oder rotiert; Socket eines anderen Profils | Neues Token erzeugen; Profilpfad und Keychain-Account prüfen |
| `scope_denied` | Token hat den Werkzeug-Scope nicht | Neues Token mit dem nötigen Scope ausstellen (`read_content`, `page_script`, `control`, `manage`, `admin`) |
| `not_found` bei `tabId` | Tab oder Fenster geschlossen, ID aus einer früheren Sitzung oder `runtime:`-ID eines beendeten Prozesses | `tab.list` erneut aufrufen und die dauerhafte UUID verwenden (siehe 6.4) |
| `not_allowed` bei `settings.*` | Schlüssel steht nicht auf der Allowlist in `handlers/settings_actions.cc` | Nur dokumentierte Schlüssel verwenden (siehe 6.8) |
| `invalid_params` bei destruktiven Aufrufen | `confirm: true` fehlt oder Pflichtparameter fehlt | Aufruf mit `confirm: true` und vollständigen Parametern wiederholen |
| `invalid_params` bei `page.*` | `expression` über 1 MiB, `timeoutMs` über 60000, `format` außerhalb von `html`/`text`, unbekanntes `layout` | Wert auf den dokumentierten Bereich bringen (siehe 6.5 und 6.6) |
| `not_allowed` bei `workspace.export` | Ziel liegt nicht direkt im Download-Ordner | Pfad direkt im Download-Ordner wählen (siehe 6.3) |
| `conflict` | Zustand erlaubt die Änderung nicht (z. B. gesperrter Workspace, richtliniengesteuerter Wert, vorhandene Exportdatei, laufender Download bei `download.open`) | Zustand mit `tab.list`/`tree.snapshot` prüfen, dann erneut versuchen |
| `unsupported` | Werkzeug ist nicht verfügbar (`http_auth.add`, `session.save`, `session.restore`), Seite ist keine `http(s)`-Seite (Seiten- und Eingabewerkzeuge), oder ein Tab hat kein beobachtbares Fenster (`events.subscribe`) | Antworttext nennt den Grund; auf einer `http(s)`-Seite wiederholen |
| `job_failed` mit „timed out after 30000 ms" | Aufruf überschritt das Zeitlimit der Bridge (Standard 30 s) zweimal, Erstversuch und Wiederholung | `--timeout <ms>` erhöhen |
| `message_too_large` | Nachricht über 4 MiB oder `expression` über 1 MiB | Ausdruck verkleinern, Screenshots in Teilen ziehen |
| `method_not_found` | Werkzeug existiert nicht | Methodennamen prüfen; `ahoi-mcp --list-tools` zeigt den tatsächlichen Stand |
| `internal` | unerwarteter Fehler im Browser | Uhrzeit notieren, Audit-Ansicht prüfen, Fehlerbericht mit Profil und Phase erstellen |

Prüfkommandos ohne Socket: `ahoi-mcp --list-tools` (Werkzeugliste), `ahoi-mcp --version`,
`ahoi-mcp --help`. Der Socket lässt sich mit `ls -l` auf Modus `0600` prüfen;
`lsof -U | grep control.sock` zeigt, welche Prozesse verbunden sind.

## 10. Offene Vertragslücken

Diese Punkte fehlen in `schemas/control-tools.json`, widersprechen dem Plan oder dem
ausgelieferten Build. Sie sind hier festgehalten, nicht erfunden oder ergänzt.

1. **`job.status` fehlt.** Plan §10.1 nennt lange Vorgänge als Job; es gibt kein Werkzeug zum Abfragen des Job-Status. Verzögerte Werkzeuge antworten direkt, ein Statusabruf ist deshalb derzeit nicht nötig, aber auch nicht möglich.

2. **`request_id` nicht verortet.** Die Idempotenz ist nur im `revision`-Block erwähnt; kein `params`-Schema deklariert das Feld.

3. **Split-Anordnungen widersprüchlich.** Das Schema nennt `side_by_side` und `stacked`; `config/split-view.json` führt `two-columns`, `two-rows`, `three-columns`, `three-rows`, `four-grid` und `main-*`. Das Pane-Limit (vier) steht nur im Code, nicht im Schema.

4. **`privacy.mode` mit zwei Scopes.** Das Schema führt genau einen Scope je Werkzeug und nennt `read_structure`; das Setzen verlangt im Build zusätzlich `control`. Die Zusammenfassung im Schema behauptet weiterhin „Lesen genügt dem Scope `read`“ — der Vertrag kann diese Teilung nicht ausdrücken.

5. **Keychain-Account.** Der Browser speichert das Token unter der Token-ID, die Bridge sucht ohne Angabe unter der Profilkennung; der dokumentierte Standardweg findet den Eintrag deshalb nicht (siehe Abschnitt 4).

6. **`settings`-Allowlist.** Die Liste der neun Schlüssel steht im Code (`handlers/settings_actions.cc`); die im Plan genannte Datei `config/control-allowlist.json` existiert nicht, und das Schema nennt je Schlüssel keinen Wertebereich.

7. **Screenshot-Größe.** `page.screenshot` ist auf 3 MiB begrenzt (`job_failed`), `window.snapshot` auf 3 MB, `app.screenshot` hat keine eigene Grenze; dort ist das 4-MiB-Frame-Limit die einzige Schranke, ein großes Fenster kann `message_too_large` auslösen.

8. **Inkognito ohne Scope-Regel.** `window.create` mit `incognito: true` und `window.close` sagen nicht, ob `read_private` nötig ist. Der Build lässt beides ohne den Scope zu, weil ein Fenster ohne `read_private` gar nicht erst auflösbar ist; das Schema dokumentiert diese Regel nicht.

9. **Bridge-Vertrag fehlt.** `AHOI_CONTROL_SOCKET`, `AHOI_CONTROL_KEYCHAIN_ACCOUNT`, der Startpfad `tools/ahoi-mcp/bin/ahoi-mcp.mjs` und die Exitcodes 0/1/2/3 stehen nur in der Implementierung, nicht im Schema.