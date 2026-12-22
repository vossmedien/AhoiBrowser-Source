# Manöver · Bedienung von Ahoi

Auftrag vom 21.12.2026 nach Build 14. Ausgangspunkt sind die geprüften Ansichten
aus [Küstenlinie](../Kuestenlinie/README.md) und die native Mac-Befehlsleiste.
Die ImageGen-Entwürfe sind Arbeitsvorlagen. Kurse, Geräte und Inhalte darin sind
Beispieldaten. Die App verwendet keine generative Assistenz, Prompts oder
automatischen Auswertungen durch KI. Die Texteingabe bleibt beim Betriebssystem.

## Gemeinsames Ziel und Abnahme

| Paket und Bild | Arbeit und beobachtbarer Nachweis | Entsprechung auf dem Mac |
|---|---|---|
| M1 [Navigation](01-Navigation.jpg) | Mit einer Hand Seitenleiste öffnen, gezielt auswählen oder abbrechen. Bei Medien, Download, Scrollen und Tabwechsel bleibt die Seite bedienbar. Vorschauen respektieren Privatsphäre. | Vollhöhe, Sidebar, Ladeanzeige und Hover-Vorschau erhalten. |
| M2 [Befehle](02-Befehle.jpg) | Plus und ⌘T öffnen einen Entwurf. Nach Abbruch, Rechner oder Tabwahl ist die Anzahl gleich. Erst eine gültige Navigation legt einen Tab an. @, >, Einheiten, datierte Kurse, bewusste Zwischenablage und QR testen. | Präfix und Tab-Auswahl, Einheiten, Arbeitsbereiche und Befehle in der nativen Palette. |
| M3 [Geräte](03-Geraete.jpg) | Gerät markieren ohne Fokuswechsel, Lesestelle und Link gezielt übergeben. Split mobil durchblättern, auf iPad und Mac nebeneinander. Prüfung von Ablehnung, offline und veralteten Zielen. Download nur nach Bestätigung am Mac. | Empfang, Weitergabe und geteilte Seiten. |
| M4 [Ordnung](04-Ordnung.jpg) | Projekt sichern und öffnen, gleiche Seiten prüfen und abbrechen, Wiedervorlage, Archiv, Mehrfachauswahl und Verschieben. Kein automatischer Datenverlust. | Website-Regel, Archiv und Verschieben nutzen. Duplikate vor Änderung prüfen. |
| M5 [Seiten](05-Seiten.jpg) | Zwei selbst gewählte Ausschnitte vergleichen, Änderung wiederfinden, Element ausblenden und zurückholen. Offline-Kopie ohne Netz öffnen. Screenshot bearbeiten. Seiteneinstellungen pro Ursprung testen. | Bestehende Split-, Druck-, Speicher-, Seiteninfo- und Blockierwege prüfen. |
| M6 [Lesen](06-Lesen.jpg) | Reader anpassen, vorlesen, nachschlagen, merken und zurück. Vorschau nach oben öffnen, seitlich ablegen, nach unten schließen. | Leser und Vorschau auf sinnvolle Tastatur- und Maussteuerung prüfen. |
| M7 [Details](07-Details.jpg) | Arbeitsbereich, Tageslicht, Haptik und Bewegungen, reduzierte Bewegung, große Schrift und Querformat prüfen. Bildrate separat am Gerät messen. | Workspacefarben, Tabbewegung, Favicon und Ladevorgang. |
| M8 [Einstieg](08-Einstieg.jpg) | Nach Integration aller Pakete Gesten, Funktionen und Tastenkürzel am realen Stand abgleichen. Einführung überspringen, erneut öffnen und durchsuchen. Updates erzwingen keine erneute Ersteinrichtung. | Einstieg und jederzeit auffindbare Hilfe mit gültigen Mac-Kürzeln. |

### Nachtrag zum iPhone-Test von Build 14

- [Sidebar und Aktionen](09-Kompakt.jpg) · Eine gespeicherte Seite bleibt im
  Ordner und zeigt dort den aktiven Tab. Schließen erhält die gespeicherte
  Seite. Ein temporärer Tab verschwindet beim Schließen. Prüfen, dass ein
  offener Eintrag nur einmal erscheint und die drei Aktionen auch auf Max-
  Geräten die Zeile füllen. Die Filterliste für CloudKitDevelopment nachweisen.
- [Kompakte und große Suche](10-Suche.jpg) · Die Adresszeile bleibt im selben
  Eingabefenster über der Tastatur. Doppelpfeil in beide Richtungen prüfen,
  dabei Text, Cursor und Fokus erhalten. Eingabe fortsetzen, Auswahl mit Tab,
  Abbruch und privaten Modus prüfen. Einfügen und Scanner sind im großen
  Fenster erreichbar. Auf dem Mac bleibt die bestehende Palette erhalten.
- [iPad](11-iPad.jpg) · In der festen Sidebar behält die aktive Seite ihren
  Platz im Ordner. Ein Wechsel zu allen offenen Tabs blendet die Ordner aus.
  ⌘T muss den Fokus direkt in die kompakte Eingabe setzen.

Mobile Änderungen gehören in AhoiMobile, Desktop-Änderungen in das Chromium-Overlay,
geräteübergreifende Änderungen in den bestehenden gemeinsamen Kanal. Erst
Einzelwege am Kandidaten prüfen, dann gezielte Regressionstests und Review.
Tests mit lokalen Beispieldaten ersetzen keine Geräteübertragung.
Lieferstände und offene Nachweise stehen im [mobilen](../../../../../docs/ACTIVE_MOBILE_CHECKPOINT.md)
und [Desktop-Checkpoint](../../../../../docs/ACTIVE_DESKTOP_CHECKPOINT.md).

## Build 16 · Mitte und synchronisierte Tabs

[Arbeitsbereich](12-Arbeitsbereich.jpg) und [Mitte](13-Mitte.jpg) zeigen
die beiden Größen. Die Karte wächst aus der Mitte der freien Fläche über
der Tastatur. Mit Hardwaretastatur nutzt sie die gesamte sichere Fläche.
Bei reduziertem Bewegen bleibt der Größenwechsel ohne Feder. Mit über
400 Testtabs eine seltene Adresse suchen, vergrößern und weiterschreiben.

[Synchronisierte Tabs](14-Sync.jpg) bleiben bis zum Antippen im Baum.
In der lokalen Anzahl, im Tabwechsel und unter „Alle schließen“ zählen
nur auf diesem Gerät geöffnete Tabs. Gespeicherte Seiten liegen im
Arbeitsbereich. Daten anderer Geräte dürfen keine lokalen Webseiten
laden. Prüfen mit geschlossener und offener Gruppe, Aktivierung,
neuem Start, privatem Tab und einer alten Sitzung mit 476 Einträgen.
Auf dem Mac bleibt der vorhandene Baum maßgeblich.
