# Ahoi Content Blocker · Entwicklungsstand für #3 und #75

DebugLocal, PerformanceDevelopment und CloudKitDevelopment verwenden einen Ausschnitt aus dem
[Chromium-Paket 1.74.0](https://github.com/gorhill/uBlock/releases/tag/1.74.0)
von Raymond Hill und Mitwirkenden. SHA-256 des Quellarchivs
`b6be71ed3e3e85eaad8f02710b9071d06428e141d942c43d5f65d4526e82dc3e`.
Die Projektdatei `config/third-party-pins.json` bindet das Paket an diese
Version. Der Build kann eine bereits geladene Datei über `AHOI_UBO_CRX`
verwenden. Sonst holt der vorhandene Desktop-Fetcher das verifizierte Archiv
in den Cache von Xcode. Auf dem Gerät gibt es keine Listenabfragen.

## Herkunft und Änderungen

- [uAssets](https://github.com/uBlockOrigin/uAssets), uBlock Origin contributors,
  GPL-3.0. Aus `assets/ublock` stammen filters, badware, privacy, unbreak
  und quick-fixes, jeweils als `.min.txt`.
- [EasyList und EasyPrivacy](https://easylist.to/pages/licence.html),
  EasyList authors, hier unter GPL-3.0. Beide Textdateien stammen aus
  `assets/thirdparties/easylist`.
- [Online Malicious URL Blocklist](https://gitlab.com/malware-filter/urlhaus-filter),
  malware-filter mit URLhaus-Daten von abuse.ch, CC0 1.0 gemäß mitgelieferter
  Lizenz in `assets/thirdparties/urlhaus-filter`. Die statische Momentaufnahme
  ist kein aktueller Schutz vor Schadsoftware.
- Peter Lowes Liste bleibt wegen ungeklärter Weitergaberechte ausgeschlossen.
  Die Lizenztexte liegen den Entwicklungsressourcen als
  `AhoiContentBlocker.gpl.txt` und `AhoiContentBlocker.cc0.txt` bei.
  Vor Weitergabe bleiben Quellbereitstellung und Lizenzprüfung gemäß
  `docs/LEGAL.md` sowie die Messung auf dem Gerät offen.

`apps/AhoiMobile/scripts/build-content-rules.py` erzeugt offline aus dem
geprüften Archiv eine WebKit-Liste. Er übernimmt unbedingte Host-Regeln
einschließlich `$all` sowie nackte URLhaus-Hosts. Er beschränkt die Wirkung
auf HTTP(S)-Drittressourcen und lässt Dokumente aus. Hostbezogene Ausnahmen
und deaktivierte Regeln nehmen ganze Domains aus der Auswahl. Allgemeine
Muster, Pfadregeln, bedingte Blöcke, komplexe Ausnahmen, kosmetische Filter,
Skripte und Umleitungen werden nicht nachgebildet. Abweichungen vom Mac
sind möglich. Bei leerem Ergebnis, mehr als 120.000 Regeln oder über 24 MiB
bricht die Erzeugung ab. Das JSON gehört ausschließlich in die drei genannten
Entwicklungsbuilds. TestFlightBootstrap und ReleasePostGrant löschen die
Ressourcen weiterhin vor dem Paketieren.

## K12 · Entscheidung

Für diesen Ausschnitt genügt der [native WebKit-Weg](https://webkit.org/blog/3476/content-blockers-first-look/).
[adblock-rust](https://github.com/brave/adblock-rust) kann mehr
ABP-Syntax einlesen und hat einen eigenen Content-Blocking-Export.
Auch sein Export unterliegt den Grenzen von WebKit. Das geprüfte
[Crate 0.13.7](https://crates.io/crates/adblock/0.13.7) unter MPL-2.0
umfasst 140.274 Byte komprimierten Quelltext ohne Abhängigkeiten.
Das ist keine Messung der Größe eines eingebundenen iOS-Binaries.
Für die erlaubten Hostregeln bringt eine weitere Laufzeitbibliothek keinen
zusätzlichen Regeltyp. Daher bleibt der Generator bei der Standardbibliothek.
Bei einer Erweiterung auf komplexere Regeln ist der Export neu zu vergleichen.
