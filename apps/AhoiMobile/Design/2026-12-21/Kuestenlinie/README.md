# Küstenlinie · Ahoi Mobile

Die drei ImageGen-Entwürfe vom 21. Dezember nehmen die Simulatoransichten
aus der [ersten Runde](../README.md) als Ausgangspunkt. Alle Beispielseiten,
Tabzahlen und Bilder auf den Boards sind illustrativ.

- [Navigation](Navigation.jpg) zeigt Start, Arbeitsbereich und den kurzen Wisch
  über die Adressleiste. Die Startseite bündelt zuletzt verwendete Tabs und
  gespeicherte Seiten. Ohne Verlauf führt der Schnellzugriff zu den Werkzeugen.
- [Werkzeuge](Werkzeuge.jpg) zeigt Suche, Seitenaktionen, Einstellungen und
  iPad. Das Suchfeld ist auf dem iPhone unten erreichbar. Auf dem iPad bleibt
  es im Befehlsfenster oberhalb der Treffer.

## Bedienung und Abnahme

1. Im Arbeitsbereich mit Ordnern zwischen Baum und offenen Tabs wechseln.
   Die Auswahl verändert weder Tabs noch aufgeklappte Unterordner. Die
   gemeinsame Darstellung beginnt mit dem Baum. Der Tabmodus kürzt die
   Liste ab. Bei wenig Höhe haben die normalen Tabaktionen Vorrang.
2. Aktive Tabs bleiben mit Haken und Kontrastfläche erkennbar. Ein Tipp auf
   einen Ordner klappt dessen Inhalt auf. Der Privatmodus blendet die
   Navigation durch den normalen Arbeitsbereich aus.
3. Über die Adressleiste ziehen. Bei 28 Punkten beginnt die Vorschau,
   bei 72 Punkten wird der Wechsel beim Loslassen wirksam. Die Anzeige folgt
   demselben Grenzwert. Private Vorschauen verraten weder URL noch Titel
   oder Icon. „Bewegung reduzieren“ nimmt die Federbewegung heraus.
4. Eine neue Seite öffnen, die Suche abbrechen, zur Bibliothek wechseln.
   Über das Seitenmenü Einstellungen öffnen und den Rückweg prüfen. Auf dem
   iPad muss die Seitenleiste neben der Webseite verwendbar bleiben.
5. Maximale Schrift, Querformat, Privatmodus und eingeklappte Adressleiste
   gesondert prüfen. Eine Simulatoraufnahme belegt keine Bildrate auf Hardware.

Als Referenzen dienten Apples Hinweise zu
[Bewegung](https://developer.apple.com/design/human-interface-guidelines/motion)
und [Seitenleisten](https://developer.apple.com/design/human-interface-guidelines/sidebars)
sowie die [Tabverwaltung in Firefox für iOS](https://support.mozilla.org/en-US/kb/manage-tabs-firefox-ios).
Die Ahoi-Lösung nutzt den vorhandenen Arbeitsbereich, lokale Tabdaten
und SwiftUI. Der Freigabestand steht im [mobilen Checkpoint](../../../../../docs/ACTIVE_MOBILE_CHECKPOINT.md).

## Das ⌘T-Fenster

[Command.jpg](Command.jpg) ist die Ergänzung für den direkten Einstieg über
Plus oder ⌘T. Auf dem iPhone bleibt die Eingabe am unteren Rand. Ein Fingertipp
auf eine Ergebniszeile führt deren Aktion aus. „Alle“, „Tabs“, „Mediathek“
und „Aktionen“ filtern im selben Fenster. Historie, Lesezeichen, Arbeitsbereiche,
Ordner und Tabs anderer Geräte verwenden die lokale Suche. Die App sendet keine
Tippvorschläge an einen neuen Dienst.

- Bei „vossm“ oder „vosm“ und bekanntem www.vossmedien.de führt Return
  zur Startseite. Der zweite Eintrag behält die normale Suche bei.
  Vollständige Adressen und ausdrücklich eingegebene Pfade gehen weiter
  durch die bisherige Adressprüfung. Für die Präfixsuche werden beim Öffnen
  bis zu 64 Tabs, 150 Besuche, 80 Baumknoten und 60 Lesezeichen berücksichtigt.
- Tab springt zur konkreten Auswahl. Pfeiltasten wechseln die Auswahl.
  Die Tastaturhilfe darf einen aktiven Dialog nicht übergehen. Keine früheren
  Suchtreffer unter einem neuen Begriff anzeigen.
- In privaten oder getrennten Arbeitsbereichen keine Vorschläge aus
  der normalen Mediathek anzeigen. Die Vorschau im Entwurf zeigt fiktive
  Kurzbefehle. In der App werden nur tatsächlich verfügbare Aktionen genutzt.

### Lokale Kurzbefehle

- `!w Ostsee`, `Ostsee !w`, `!yt Segeln` und weitere Website-Kürzel aus dem
  Desktop-Katalog lösen erst mit der Auswahl einen Aufruf aus. Ein unbekanntes
  Kürzel bleibt normaler Text. `docs.new` und die weiteren Dokumentkürzel
  zeigen vor dem Öffnen das Ziel.
- `(8+6)*3` zeigt das Ergebnis direkt. Return oder ein Tipp kopiert nur
  das Ergebnis in die lokale Zwischenablage. Division durch null, nicht endliche
  Werte, einzelne Zahlen und Ausdrücke außerhalb der Grenzen liefern keinen
  Rechnertreffer. Die Websuche bleibt separat auswählbar.
- Die unterstützten Browseroptionen folgen freigegebenen Einstellungen für
  Rechner, Dokumentkürzel, Website-Kürzel und den Vorrang der Suche.
  Keine DNS-Vorabfragen, Live-Webvorschläge oder externen Seitenvorschauen
  während der Eingabe. Desktop-Fensterverwaltung gehört nicht zum iOS-Fenster.
