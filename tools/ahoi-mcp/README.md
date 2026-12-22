# ahoi-mcp — MCP-Bridge für AhoiBrowser

Dünner MCP-Server (stdio), der die Kontrollfläche von AhoiBrowser als MCP-Tools
anbietet. Im Standardmodus spricht er mit dem Browser über den lokalen
UNIX-Socket nach **ACP/1** (JSON-RPC 2.0, ein Objekt je Zeile, max. 4 MiB).
Es gibt keinen Netzwerk-Listener, keine Telemetrie und **keine
Abhängigkeiten** — kein `npm install`, kein Build-Schritt.

Die Tool-Liste stammt aus dem Vertrag `schemas/control-tools.json`. Namen,
Beschreibungen (`summary`) und Parameter-Schemata werden 1:1 übernommen; neue
ACP-Tools erscheinen nach einer Schema-Änderung ohne Code-Anpassung.

## Voraussetzungen für ACP

- Node.js ≥ 20 (getestet mit 22.x), macOS.
- AhoiBrowser mit **eingeschalteter Steuerung** (Einstellungen → Steuerung).
  Solange sie aus ist, existiert kein Socket; Werkzeugaufrufe nennen dann den Grund.
- Das Steuerungs-Token in der **Keychain** (der Browser legt es beim Aktivieren
  unter `app.ahoibrowser.control` / Token-ID ab) oder in einer Datei mit
  Modus `0600`.

## Start

```sh
# das offene Profil mit eingeschalteter Steuerung
node tools/ahoi-mcp/bin/ahoi-mcp.mjs

# ein bestimmtes Profil
node tools/ahoi-mcp/bin/ahoi-mcp.mjs --profile "Profile 2"

# Token aus einer Datei (Modus 0600), z. B. für CI
node tools/ahoi-mcp/bin/ahoi-mcp.mjs --token-file ~/.ahoi-control.token
```

Die Bridge liest JSON-RPC von stdin und schreibt ausschließlich JSON-RPC nach
stdout. Diagnosemeldungen gehen nach stderr. Ein `ahoi-mcp: …`-Log auf stderr
ist normal; auf stdout darf nie etwas anderes als JSON stehen.

### Optionen

| Option | Bedeutung |
|---|---|
| `--profile <name>` | Ordner- oder Anzeigename des Profils. |
| `--store-token` | Kopiert das Token des Profils aus der Keychain in seine Token-Datei und beendet sich. |
| `--show-secrets` | Bekannte Geheimnisse in Antworten nicht verdecken. |
| `--socket <pfad>` | Fester ACP/1-Socket statt der Profilwahl. Vorrang vor `AHOI_CONTROL_SOCKET`. |
| `--token-file <pfad>` | Datei mit dem Token; Modus `0600` wird erzwungen. |
| `--keychain-account <name>` | Keychain-Account; sonst `AHOI_CONTROL_KEYCHAIN_ACCOUNT`, sonst die Token-ID des Profils; bei festem Socket die Profilkennung. |
| `--schema <pfad>` | Tool-Vertrag, Standard `<repo>/schemas/control-tools.json`. |
| `--client <name>` | Client-Name für `session.hello` (max. 80 Zeichen); sonst `ahoi-mcp/<MCP-Clientname>`. |
| `--timeout <ms>` | Timeout je Aufruf, Standard `30000`. Werkzeuge mit eigenem längerem Budget warten mindestens dieses Budget (`page.wait_for` 65 s, `tab.navigate` 35 s, `history.delete` 70 s, `extension.install` 310 s). |
| `--list-tools` | Gibt `{"tools":[…]}` als JSON aus und beendet sich; braucht weder Socket noch Token. |
| `--version`, `--help` | Version bzw. Hilfe. |
| `--token <token>` | **Nur Testpfad:** Token aus argv, mit Warnung auf stderr. |
| `--keychain-binary <pfad>` | **Nur Testpfad:** Ersatz für `security`. |

## Profil und Token je Profil

Ohne Angabe nimmt die Bridge das **einzige offene Profil mit eingeschalteter
Steuerung**. Sind es mehrere, rät sie nicht: Der Aufruf nennt die Profile, und die Wahl
erfolgt mit `--profile <name>` oder im laufenden Betrieb mit dem Werkzeug
`bridge.profile`. Browser und Profil dürfen nach der Bridge starten; fehlt etwas, steht
der Grund in der Antwort des ersten Aufrufs.

Das Token muss zum Profil gehören. Die Bridge vergleicht es vor dem Senden mit dem Hash
im Profil und sucht in dieser Reihenfolge: `~/.config/ahoi/tokens/<Profilordner>.token`,
`~/.config/ahoi/control.token`, Keychain unter der Token-ID. Einmal je Profil einrichten
(macOS fragt nach der Erlaubnis):

```bash
ahoi-mcp --store-token --profile "Profile 2"
```

## Geheimnisse

Bekannte Geheimnisse (z. B. Stripe-, GitHub-, Slack-, Google- und KI-Schlüssel, private
Schlüssel, das Steuerungs-Token) ersetzt die Bridge in allen Textantworten durch
`[hidden: …]`; `--show-secrets` schaltet das ab. `bridge.save_value` schreibt einen Wert
aus der Seite in eine neue Datei unter `~/.config/ahoi/values/` (Ordner `0700`, Datei
`0600`) und antwortet nur mit Pfad und Länge. Das schützt vor versehentlicher Ausgabe,
nicht vor Absicht: Screenshots und umkodierte Werte erkennt die Bridge nicht. `ahoi` auf
der Kommandozeile verdeckt nur das Steuerungs-Token.

## MCP-Client-Konfiguration

Beispiel für einen Client mit `mcpServers`-Block (Claude Code, Codex, eigene
Clients). Absoluten Pfad zum Repository eintragen. **Kein Token in die
Konfiguration:** es steht in der Keychain, die Konfiguration nennt höchstens den
Account.

```json
{
  "mcpServers": {
    "ahoi": {
      "command": "node",
      "args": [
        "/Users/ich/Projekte/AhoiBrowser/tools/ahoi-mcp/bin/ahoi-mcp.mjs"
      ]
    }
  }
}
```

`--token` und `AHOI_CONTROL_TOKEN` sind
Testpfade: beide sind für jeden Prozess desselben Benutzers lesbar und erzeugen
eine Warnung.

## Token

Das Token wird beim Aktivieren der Steuerung im Browser erzeugt und einmalig
angezeigt (32 Byte, base64url). Der Browser legt es als generisches Passwort in
der Keychain ab (`service` `app.ahoibrowser.control`, `account` = Token-ID);
die Bridge liest es mit `security find-generic-password -s
app.ahoibrowser.control -a <account> -w` über `execFile` — ohne Shell, ohne
Ausgabe auf stdout.

Alternativ `--token-file` mit Modus `0600`. Die Bridge liest das Token **nicht**
standardmäßig aus argv oder Umgebung: beides ist für jeden Prozess desselben
Benutzers lesbar, und das Token ist die einzige Grenze des Sockets
(`getpeereid` prüft nur die UID).

Reihenfolge: `--token-file` → `--token` (Testpfad, Warnung) → Keychain →
`AHOI_CONTROL_TOKEN` (Testpfad, Warnung, nur wenn der Keychain-Eintrag fehlt).
Ohne verwendbare Quelle endet die Bridge mit Exitcode `3`.

Es gilt je Client mit eigenen Scopes; Standard ist `read_structure`, `admin`
muss einzeln freigegeben werden. Nach Rotation oder Widerruf antwortet der
Browser mit `unauthorized` — die Bridge gibt das als MCP-Fehler weiter (siehe
unten) und baut die Verbindung neu auf.

Die Bridge sendet das Token nur im ersten Frame jeder Verbindung
(`session.hello`) und bietet dieses Tool bewusst **nicht** als MCP-Tool an,
damit das Token nie im Modellkontext landet.

## Aufrufform

`tools/call` wird unverändert auf ACP/1 abgebildet: `name` ist der
ACP-Methodenname (z. B. `tab.list`), `arguments` werden zu `params`. Fehlende
Pflichtfelder aus dem Schema werden vor dem Socket-Aufruf mit `-32602`
abgelehnt.

Für kurze Wege gibt es `page.snapshot` (Baum mit Verweisen wie `e12`), Verweise
in `page.click`/`type`/`key`/`hover`/`drag`/`scroll`/`check`/`select` samt
Änderungsbericht und `batch` für mehrere Aufrufe in einem (docs/CONTROL.md 5.6,
6.6). `batch` wird nach einer Zeitüberschreitung nicht erneut gesendet. Neben
der Bridge spricht das Kommando `ahoi` (`tools/ahoi-cli`) dieselbe Fläche mit
demselben Token an.

Das Ergebnis steht als JSON im MCP-Content:

```json
{
  "content": [{ "type": "text", "text": "{\"windows\":[]}" }],
  "structuredContent": { "windows": [] }
}
```

## Fehler und Exit-Codes

ACP-Fehler werden zu JSON-RPC-Fehlern; der stabile ACP-Code steht in
`error.data.acpCode`, `error.message` kommt vom Browser:

```json
{
  "jsonrpc": "2.0",
  "id": 7,
  "error": {
    "code": -32001,
    "message": "token revoked",
    "data": { "acpCode": "unauthorized" }
  }
}
```

| `error.code` | Bedeutung | ACP-Codes |
|---|---|---|
| `-32700` | stdin war kein JSON | – |
| `-32600` | ungültige Anfrage (z. B. Batch) | – |
| `-32601` | unbekannte Methode | – |
| `-32602` | unbekannte Tool, fehlende Pflichtfelder | – |
| `-32603` | interner Fehler der Bridge | – |
| `-32000` | ACP-Aufruf fehlgeschlagen | alle übrigen, z. B. `not_found`, `conflict`, `invalid_params` |
| `-32001` | nicht autorisiert | `unauthorized`, `scope_denied` |
| `-32002` | Zeitüberschreitung | `job_failed` |

Exit-Codes des Prozesses:

| Code | Bedeutung |
|---|---|
| `0` | normal beendet (stdin geschlossen, `--list-tools`, `--help`, `--version`) |
| `1` | unerwarteter interner Fehler |
| `2` | Einrichtungsfehler: Socket fehlt/ist kein Socket, Schema nicht lesbar, ungültige Argumente |
| `3` | kein verwendbares Token: Keychain-Eintrag fehlt, Token-Datei fehlt/ist zu offen, kein Token angegeben |

Fehlt der Socket, bricht die Bridge sofort mit Code `2` und einer Meldung auf
stderr ab, statt einen MCP-Server vorzutäuschen, dessen Tools alle scheitern
(AC-15). Fehlt das Token, endet sie mit Code `3` und nennt den Keychain-Account
sowie den Befehl zum Anlegen.

## Tool-Vertrag prüfen

```sh
node tools/ahoi-mcp/bin/ahoi-mcp.mjs --list-tools | jq '.tools[].name'
python3 -m unittest tests.repository.test_control_tool_schema
```

Der Test vergleicht Namen, Beschreibungen, Pflichtfelder und Parametern-Schema
gegen `schemas/control-tools.json`, prüft den Stdio-Pfad gegen einen
Fake-ACP-Server, den Keychain-Pfad mit einem Fake-`security`-Binary und die
Exit-Codes `2` (Socket fehlt) und `3` (Token fehlt).

## Grenzen (Stand WP-03)

- Nur das Tool-Fenster von MCP (`initialize`, `notifications/initialized`,
  `tools/list`, `tools/call`, `ping`); Ressourcen, Prompts und Sampling nicht.
- Eine Verbindung, parallele Aufrufe; `ping` antwortet auch während eines
  laufenden Aufrufs. Ein Abbruch einzelner Aufrufe (`notifications/cancelled`)
  wird noch nicht an den Browser weitergereicht.
- Jeder Aufruf trägt eine eigene `request_id`. Nach einem Zeitlimit sendet die
  Bridge ihn einmal erneut mit derselben ID auf derselben Verbindung: Er hängt
  sich an die laufende Mutation oder bekommt deren Antwort. Auf einer neuen
  Verbindung wiederholt die Bridge nichts, denn der Replay-Speicher gehört der
  Verbindung. Nie wiederholt werden Aufrufe, die keinen Profilzustand ändern und
  deshalb keine gespeicherte Antwort haben, ein zweites Senden aber wiederholen
  würde: `page.click`, `page.type`, `page.key`, `page.evaluate`, `page.pdf`,
  `workspace.export`, `events.subscribe` und `events.unsubscribe`.
- Nach einem Verbindungsabbruch öffnet der nächste Aufruf eine neue Verbindung
  und die Bridge meldet `notifications/ahoi/reconnected`; Event-Abos der alten
  Verbindung sind dann weg und müssen neu gesetzt werden.
- Screenshots kommen als MCP-Bild. `structuredContent` und der Textblock enthalten
  Maße, Bytezahl, SHA-256 und den nullbasierten `contentIndex` des Bilds, auch
  pro Schritt in `batch`. Clients lesen `content[contentIndex].data`. Das direkte
  ACP-Protokoll behält `dataBase64`.

## Isolierte Webprüfung auf dem Mac

`node tools/ahoi-mcp/bin/ahoi-mcp.mjs --qa` als eigenen stdio-Server eintragen.
`--qa --list-tools` prüft den Katalog ohne Browserstart. Erst `qa.open` startet
das installierte /Applications/AhoiBrowser.app mit einem leeren temporären
Profil im Headless-Modus. Steuerung über eine private Prozess-Pipe, ohne
Debug-Port, ACP-Token, eigene Fenster oder Zugriff auf andere Profile.
Kein automatischer Wechsel aus ACP. Die Seite erhält echte Netzwerkaufrufe.
Nur freigegebene Testseiten und Testdaten verwenden. Downloads sind gesperrt.
Keine freien Skripte oder Zugriffe in fremde Frames. Ein Testtab pro Server.

Beispiel für eine durchgängige MCP-Verbindung mit demselben Tab

| Werkzeug | arguments |
|---|---|
| qa.open | `{"url":"https://www.vossmedien.de/#katalog","width":1748,"height":980,"dpr":2}` |
| qa.inspect | `{"selector":".galerie > [data-print]:not([hidden])","all":true}` |
| qa.interact | `{"action":"hover","scope":".g-filters","selector":"[data-filter=web]","trace":true,"capture":true,"element":true}` |
| qa.viewport | `{"width":390,"height":844,"dpr":2,"touch":true,"reducedMotion":true,"color":"dark"}` |
| qa.capture | `{"maxWidth":780,"maxBytes":500000}` |
| qa.viewport | `{"reset":true}` |
| qa.diagnostics | `{}` |
| qa.close | `{}` |

- Ziel per CSS, `role` und zugänglichem `name` oder zurückgegebenem `ref`.
  `scope` begrenzt CSS und Rolle auf einen eindeutigen Container. Bei
  Navigation neu auflösen. Für mehrere Treffer `qa.inspect` mit `all` (max. 64).
- Die Messung wartet auf geladene Schriften, sichtbare Bilder und drei stabile
  Frames sowie endliche Animationen des Ziels. `transition` grenzt auf eine
  CSS-Eigenschaft ein. `wait: "ready"` prüft die Zeigerposition. Ein Timeout
  enthält den letzten Zustand. Bei `dispatched: true` oder `"unknown"` die Aktion auch dann
  nicht wiederholen, wenn das Ziel verschwand oder ein Bild fehlschlug.
  `wait: "active"` mit `click` misst vor dem Loslassen. Hat der Hover das Ziel
  verschoben, wird der Klick vor dem Drücken abgebrochen. Eine gezielte
  Tastatureingabe setzt zuerst den Fokus auf das angegebene Element.
- Die Emulation blendet die Scrollleiste aus, damit der Ausschnitt zum Layout
  passt. Gemessen werden innerWidth, innerHeight, visualViewport, DPR und Medien.
  `reset` hebt alle Overrides auf. Touch emuliert mobile Gerätemetriken.
- PNG als Standard, alternativ `format: "jpeg"` und `quality`. `element: true`,
  `fullPage: true` oder `clip: {x,y,width,height}` in Dokument-CSS-Pixeln.
  Bei zu großen Seiten überlappende Clips anfordern, z. B. y=0 und y=960 bei
  Höhe 1024. Keine automatische Endlosrolle. Maximal 64 Mio. CSS-Pixel pro
  Fläche und 8 Mio. Zielpixel. Das Bytebudget kann die Bildauflösung reduzieren.
  Die Antwort nennt Fläche, Maßstab, Versuche und reale Bildmaße.
- Nur beim expliziten Start mit `--qa --save-images` werden bis zu 16 Bilder
  zusätzlich in einem neuen privaten Ordner unter /private/tmp abgelegt.
  Diese Exporte bleiben nach dem Schließen verfügbar und sind nach der
  Prüfung zu löschen. Ein Aufruf kann keinen Pfad vorgeben. Bilder können
  sichtbare Nutzerdaten enthalten.
- `qa.diagnostics` erfasst maximal 128 Einträge ab der ersten Navigation mit
  Status, Ressourcentyp, Zeit bis zur Antwort, Cache, Weiterleitungen und
  Fehlerarten. Filter `site` (Origin) und `since` (Unix-Millisekunden). Keine
  Pfade, Querys, Header, Nutzdaten oder Konsolentexte. `qa.close` und das
  Ende der Verbindung beenden den Testprozess und entfernen sein Profil.
