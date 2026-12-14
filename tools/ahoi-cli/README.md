# ahoi — Kommando für die AhoiBrowser-Kontrollfläche

`ahoi` spricht ACP/1 über denselben lokalen UNIX-Socket wie die MCP-Bridge
(`tools/ahoi-mcp`), mit demselben Token und denselben Scopes. Es öffnet keinen
Port, hat keine Abhängigkeiten und braucht Node.js ≥ 20. Token und Socket
findet es wie die Bridge: Schlüsselbund des Profils, `--token-file` (Modus
0600) oder `AHOI_CONTROL_SOCKET`.

```sh
node tools/ahoi-cli/bin/ahoi.mjs tabs
node tools/ahoi-cli/bin/ahoi.mjs snapshot runtime:42 --interactive
node tools/ahoi-cli/bin/ahoi.mjs type runtime:42 e11 "a@example.org"
node tools/ahoi-cli/bin/ahoi.mjs click runtime:42 e14
node tools/ahoi-cli/bin/ahoi.mjs batch --tab runtime:42 '[
  {"method": "page.type",  "params": {"ref": "e11", "text": "a@example.org"}},
  {"method": "page.click", "params": {"ref": "e14"}}]'
node tools/ahoi-cli/bin/ahoi.mjs events page.error --exec ./on-error.sh
node tools/ahoi-cli/bin/ahoi.mjs skill install
```

`ahoi --help` listet alle Befehle. Vertrag, Ausgabe-Regeln, `--exec` und Skill:
[docs/CONTROL.md](../../docs/CONTROL.md) 6.12. Der Skill liegt in
[skill/SKILL.md](skill/SKILL.md).

Die Messung für P12 (drei Aufgaben, Aufrufe und Ausgabezeichen vorher und
nachher) läuft am laufenden Kandidaten mit Testprofil:

```sh
node tools/ahoi-cli/scripts/measure.mjs --token-file <datei>
```

Tests ohne Browser: `python3 -m unittest tests.repository.test_control_ahoi_cli`.
