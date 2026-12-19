# Konzept: Schaltfläche „Seite übersetzen“ (#65, P7)

Stand: 12. November 2026 · Status: Vorschlag zur Design-Prüfung, vor dem ersten
Kandidaten nicht am Bildschirm belegt.

Grundlage sind `docs/UI_SYSTEM.md` („Convenience without clutter“,
„Accessibility and localization“), `docs/PRODUCT_PRINCIPLES.md` („Developer power
without idle cost“, „Local-first privacy“) und die Farb- und Maßtokens aus
`//ahoi/browser/ui:visual_style`.

## Ort

Eine Schaltfläche in der Navigationsfläche, direkt rechts neben dem Adressfeld
und links von den Erweiterungen. Sie ist ein Chromium-`ToolbarButton` wie
Zurück, Neu laden und die Anheft-Nadel: gleiche Größe, gleiche Hover- und
Fokusdarstellung, gleiche Tastaturreihenfolge. Symbol ist Chromiums
Übersetzen-Symbol (`kTranslateOldIcon` aus `chrome/app/vector_icons`); es gibt
keine eigene Grafik und keine eigene Farbe.

Im Adressfeld selbst sitzt sie nicht: Die Symbole dort gehören Chromiums
Page-Action-System, und ein Eintrag dort wäre ein deutlich größerer Patch als
die drei Zeilen, mit denen die Anheft-Nadel eingehängt ist.

## Wann sie zu sehen ist

| Lage | Schaltfläche |
|---|---|
| macOS älter als 26.0 | nicht vorhanden |
| aktiver Tab ist keine Webseite (`http`, `https`, `file`) | verborgen |
| Webseite | sichtbar |
| leerer Workspace | sichtbar, deaktiviert; der Tab des anderen Workspace bleibt unberührt |

Unter macOS 26.0 gibt es Apples Übersetzung nur mit eigener Oberfläche des
Systems; dort fügt Ahoi die Schaltfläche gar nicht erst ein. Die Release-Fassung
verlangt ohnehin macOS 26.0, die Regel greift also nur in Entwicklungsständen.

Die Sprache der Seite entscheidet nicht über die Sichtbarkeit. Um sie zu kennen,
müsste Ahoi auf jeder Seite ungefragt Text entnehmen; das widerspricht „activate
only on demand“. Die Schaltfläche bleibt deshalb auf Webseiten ruhig stehen und
arbeitet erst nach einem Klick.

## Zustände

| Zustand | Darstellung | Hinweistext und Name für VoiceOver | Klick |
|---|---|---|---|
| Bereit | Symbol in normaler Farbe | „Seite übersetzen“ / „Translate page“ | übersetzt |
| Arbeitet | Schaltfläche hinterlegt wie bei geöffnetem Menü | „Übersetzung abbrechen“ / „Cancel translation“ | bricht ab, Original steht wieder da |
| Übersetzt | Schaltfläche hinterlegt, Umschalter „ein“ | „Original anzeigen“ / „Show original“ | stellt das Original wieder her |

Der Zustand hängt nie allein an der Farbe: Hinweistext, Name und der
Umschaltzustand (`checked`) wechseln mit. Der Text der Seite wird Abschnitt für
Abschnitt von oben nach unten ersetzt; es gibt keine Animation, also auch
nichts, was „Bewegung reduzieren“ abschalten müsste. Ein Seitenwechsel im Tab
setzt den Zustand auf „Bereit“.

Zielsprache ist die Sprache der Ahoi-Oberfläche. Eine Auswahl der Zielsprache
ist in dieser Scheibe nicht enthalten (siehe „Nicht enthalten“).

## Wenn es nichts zu übersetzen gibt

Kann Ahoi nicht übersetzen, erscheint an der Schaltfläche eine kleine Sprechblase
mit einem Satz. Sie schließt bei Klick daneben und mit Escape, hält die
schwebende Navigationsfläche offen, solange sie zu sehen ist, und hat nur dort
eine Taste, wo es etwas zu tun gibt.

| Anlass | Deutsch | Englisch | Taste |
|---|---|---|---|
| Sprachpaket fehlt | „Für Japanisch nach Deutsch ist auf diesem Mac kein Sprachpaket geladen. macOS lädt es unter Systemeinstellungen › Allgemein › Sprache & Region › Übersetzungssprachen.“ | “No language pack for Japanese to German is installed on this Mac. macOS downloads it in System Settings › General › Language & Region › Translation Languages.” | „Systemeinstellungen öffnen“ / “Open System Settings” |
| Sprachpaar nicht unterstützt | „macOS kann Griechisch nicht nach Deutsch übersetzen.“ | “macOS cannot translate Greek to German.” | – |
| Seite ist schon in der Zielsprache | „Diese Seite ist bereits auf Deutsch.“ | “This page is already in German.” | – |
| kein Text oder Sprache nicht erkennbar | „Auf dieser Seite wurde kein übersetzbarer Text gefunden.“ | “No translatable text was found on this page.” | – |
| Fehler, auch eine fehlende Brücken-Bibliothek im Paket | „Die Übersetzung ist fehlgeschlagen.“ | “The translation failed.” | – |

Ahoi lädt kein Sprachpaket selbst. Die Taste öffnet „Sprache & Region“ in den
Systemeinstellungen; den Download startet der Nutzer dort.

Die Sätze sind ganze Sätze mit eingesetzten Sprachnamen, keine zusammengesetzten
Bruchstücke; die Sprachnamen kommen aus ICU in der Sprache der Oberfläche. Die
Texte stehen vorerst als deutsch/englisches Paar im Code (wie die Toasts) und
ziehen mit dem Patch, der die Schaltfläche einhängt, nach GRIT um.

## Bedienung ohne Maus

Die Schaltfläche steht in der Tab-Reihenfolge der Navigationsfläche zwischen
Adressfeld und Erweiterungen und reagiert auf Leertaste und Eingabe. Ein eigenes
Tastenkürzel und ein Befehl in der Kommandoleiste gehören nicht zu dieser
Scheibe (Kürzelkatalog und Kommandoleiste haben andere Eigentümer).

## iOS-Gegenstück

Auf dem iPhone und iPad ist es ein Eintrag „Seite übersetzen“ / „Original
anzeigen“ im Seitenmenü, dieselben fünf Hinweise als Meldung. Fehlt ein
Sprachpaket, zeigt iOS seinen eigenen Dialog zum Laden; das System bietet ihn
einer SwiftUI-App direkt an. Code: `apps/AhoiMobile/Sources/Translate/`.

## Nicht enthalten

- Auswahl der Zielsprache und „diese Sprache nie übersetzen“.
- Automatisches Übersetzen ohne Klick.
- Text, den eine Seite nach dem Übersetzen nachlädt (ein zweiter Klick nach
  „Original anzeigen“ nimmt ihn mit), Text in eingebetteten Frames, Platzhalter
  und Alternativtexte.
- Kürzel, Befehl in der Kommandoleiste, Schalter in den Einstellungen.

## Offene Fragen an die Design-Prüfung

1. Soll die Schaltfläche auf Seiten in der eigenen Sprache sichtbar bleiben? Die
   Alternative ist eine Spracherkennung beim Laden jeder Seite.
2. Reicht die Hinterlegung für „Übersetzt“, oder braucht der Zustand ein eigenes
   Symbol? Am ersten Kandidaten ansehen, auch im dunklen Erscheinungsbild und
   mit „Kontrast erhöhen“.
