# CONTEXT — Media-Handoff (Seite in Safari oder anderem Browser öffnen)

Übergibt eine Seite an Safari, wenn Ahoi sie nicht abspielen kann (geschütztes Video/DRM), nach
[ADR 0014](../../../../../../docs/decisions/0014-drm-safari-handoff.md). Zusätzlich bleibt der
manuelle Kommandoleisten-Befehl „In anderem Browser öffnen …“ mit freier Browserwahl.

## Was hier lebt

- `media_handoff.h` — öffentliche Schnittstelle: `SanitizePageURL`, `IsKnownDrmService`,
  `SiteForURL`, `IsAppleStoreCheckout`, `ShouldOfferAppleStoreHandoff`, `AppleStoreBagURL`,
  `CanOpenActivePageInBrowser`,
  `OpenActivePageInBrowser`, `ShowBrowserChooser`, `OpenInSafari`, `HandOffToSafari`.
- `media_handoff_policy.cc` — Adressbereinigung (nur http(s), ohne Nutzername und Passwort),
  Dienstliste (netflix.com, disneyplus.com, primevideo.com, open.spotify.com, tv.apple.com,
  max.com, paramountplus.com, dazn.com samt Subdomains) und die Site einer Regel: der
  Listeneintrag, sonst die registrierbare Domain, sonst der Host. Dazu die Apple-Store-Kasse
  (#90): `https://secure[N].store.apple.com` mit `/[Region/]shop/` plus `signIn`, `signInx`
  (ohne Folgesegment, also nicht `signIn/orders`), `checkout/…`, `apw/checkout` (Apple Pay),
  `541` oder `go/404`, oder
  Antwort HTTP 541 auf diesem Host; sonst nichts von apple.com, `tv.apple.com` bleibt
  Dienst-Eintrag. `AppleStoreBagURL` bildet daraus den Warenkorb derselben Store-Region
  (`www.apple.com/<Region>/shop/bag`), ohne den Sitzungswert `ssi` der Kassenadresse. Ziel
  `policy`.
- `media_handoff_prefs.{h,cc}` — gerätelokale Listen-Prefs `ahoi.media_handoff.safari_sites`
  („Immer für diese Website“) und `ahoi.media_handoff.no_notice_sites` („Nicht mehr fragen“).
  Nicht syncbar und nicht im Ahoi-Sync-Katalog. Registriert über Patch 0114
  (`browser_prefs.cc`).
- `media_handoff_safari_mac.mm` — `OpenInSafari` öffnet nur die bereinigte Adresse in
  `com.apple.Safari`. `HandOffToSafari` warnt in privaten Fenstern vor dem Verlassen der
  privaten Sitzung und fällt ohne Safari auf die Browserwahl zurück. Die Bestätigung
  „Safari trotzdem öffnen“ trägt bewusst einen anderen Titel als der Hinweis-Knopf und keine
  Eingabetaste; „Abbrechen“ liegt auf Escape (#52). Ebenso die Browserwahl im privaten Fenster.
- `media_handoff_mac.mm`, `media_handoff_chromium.cc` — die manuelle Browserwahl als
  AppKit-Sheet, Aufrufer `command_bar/command_execution_adapter_chromium.cc`.
- Ziel `auto_handoff` (macOS, Patch 0114):
  - `media_handoff_notice.{h,cc}` — Tab-Hinweis als Chromium-Infobar „Diese Seite braucht
    geschütztes Video (DRM). In Safari öffnen?“ mit „In Safari öffnen“, „Immer für diese Website“ und dem
    Link „Nicht mehr fragen“. In privaten Fenstern nur „In Safari öffnen“; dort wird keine
    Regel gespeichert. Der Ahoi-Tab bleibt offen.
    Erfolgreiche Anmeldungen, Gastkäufe und Apple Pay bleiben ohne Kassenhinweis.
    `ShouldOfferAppleStoreHandoff` erkennt HTTP 541 auf dem Kassenhost, dessen bekannte
    Fehlerpfade, HTTP 404 auf einem Kassenpfad und die Store-Fehlerseite `www.apple.com/…/shop/404`
    nach einer Weiterleitung über die Kasse. Bei Chromium-Fehlerseiten zählt nur 541,
    nie ein Netz- oder Zertifikatsfehler. „In Safari fortsetzen“ öffnet über `HandOffToSafari`
    den regionalen Warenkorb ohne Cookies oder Sitzungsdaten. Kein automatischer Wechsel.
    Aus HTTP 541 lässt sich die Verfügbarkeit von Apple Pay oder Widevine nicht ableiten.
  - `safari_rule_throttle.{h,cc}` — eine Hauptframe-Navigation zu einer Site mit Regel öffnet
    Safari und wird vor dem Request abgebrochen (getippt, Link, externer Aufruf). Nur
    browserinitiiert oder mit Nutzergeste, kein POST, nie in privaten Fenstern. Wiederherstellen,
    Neuladen und Zurück/Vor bleiben in Ahoi, ebenso App-, Popup- und andere Nicht-Tab-Fenster.
    Ein Prerender auf eine Regel-Site wird nur abgebrochen; die folgende echte Navigation
    übergibt. Läuft vor dem Peek-Throttle. Ein neu angelegter leerer Tab, der nur für diese
    Navigation entstand, schließt sich, wenn das Fenster weitere Tabs hat.
  - `playback_signal_observer.{h,cc}` — Erkennung unbekannter Seiten über
    Blink-Use-Counter aus Patch 0115: `kAhoiUnsupportedKeySystemRequest` (abgelehntes
    `requestMediaKeySystemAccess` außer Clear Key) und als zweites Signal
    `kAhoiEncryptedMediaWithoutKeys` (geschütztes Medium, `encrypted`-Ereignis ohne
    MediaKeys, unabhängig vom Codec, #87) oder `kAhoiMediaUnsupported` (kein unterstützter
    Stream laut Player, nicht abspielbarer Content-Type oder abgelehntes `addSourceBuffer`).
    Erst das abgelehnte Key-System zusammen mit einem zweiten Signal zeigt den Hinweis; eine
    Key-System-Abfrage allein (YouTube) oder klares H.264 nicht. Es zählen nur Frames derselben Site wie der Hauptframe, damit fremde
    Werbe-Frames keinen Hinweis auslösen.
    Grenzen: Ein Player, der Widevine erfolglos probiert, MediaKeys erst im
    `encrypted`-Handler setzt und dann mit Clear Key abspielt, zeigt den Hinweis
    trotzdem; eine Seite, die nach dem abgelehnten Key-System gar kein Medium
    anhängt, zeigt keinen.

## Was hier **nicht** hingehört

- Keine Übergabe von Cookies, Zugangsdaten, Wiedergabeposition oder Seiteninhalt. Übergeben
  wird nur die bereinigte Adresse.
- Keine Widevine- oder Codec-Logik. Widevine bleibt aus (`config/feature-gates.json`); H.264/AAC
  schaltet der Build ein (`config/build/ahoi-*.gn`, ADR 0014), nicht dieses Modul.
- Die Link-Routing-Regeln (`navigation/link_routing.h`) kennen nur Workspaces als Ziel. Die
  Safari-Regeln sind ein eigener Pref und ändern das Format `ahoi.navigation.link_routing`
  nicht.
- Die Einstellungen (Abschnitt „Safari-Übergabe“ unter Einstellungen → Ahoi) liegen in
  `ui/settings/ahoi_settings_media_handoff.cc`; dieses Fundament-Ziel kennt keine UI-Schicht.

## Tests

Apple-Store-Kasse (#90): `MediaHandoffPolicyTest` prüft erfolgreiche Gast- und
Apple-Pay-Wege, 541, direkte und weitergeleitete Fehlerseiten, unbeteiligte Hosts,
tv.apple.com und die Warenkorb-Adresse.

`ahoi_media_handoff_unittests`: `MediaHandoffPolicyTest` (Adressbereinigung, Dienstliste,
Site), `MediaHandoffPrefsTest` (Listen, nicht syncbar) und `MediaHandoffMacTest` (leere Liste,
entfernte Auswahl, Öffnungsfehler, verdecktes oder geschlossenes Quellfenster, Privat-Warnung
nur mit ausdrücklicher Bestätigung, private Browserwahl ohne Eingabetaste). Sichtbar:
`fixtures/e2e/drm_handoff/serve.py` (geschützter CENC-Stream plus Key-System zeigt den
Hinweis; klares H.264 plus Key-System und eine reine Key-System-Abfrage nicht).
