// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

export interface ArcImportFallbackText {
  de: string;
  en: string;
}

export function arcImportFallbackText(
    fallbackText: {[key: string]: ArcImportFallbackText},
    key: string,
    language: string): string {
  const text = fallbackText[key];
  return text ? (language.startsWith('de') ? text.de : text.en) : '';
}

// These strings remain local fallbacks while the Chromium resource patch is
// rolled forward. loadTimeData takes precedence whenever a resource exists.
export const ARC_MIRROR_FALLBACK_TEXT:
    {[key: string]: ArcImportFallbackText} = {
      ahoiArcMirrorHeading: {
        de: 'Übergang von Arc',
        en: 'Transition from Arc',
      },
      ahoiArcMirrorLabel: {
        de: 'Arc und Ahoi laufend synchronisieren',
        en: 'Keep Arc and Ahoi in sync',
      },
      ahoiArcMirrorDescription: {
        de: 'Der Abgleich läuft nur von Arc nach Ahoi: Solange der Haken ' +
            'gesetzt ist, überschreibt Ahoi die Sidebar laufend mit dem ' +
            'Arc-Stand – über alle Workspaces aus Arc. Änderungen in Ahoi ' +
            'gelangen nicht nach Arc, und manuell gespeicherte Sidebar-Einträge ' +
            'in diesen Workspaces werden verworfen. Chronik, Cookies, ' +
            'Erweiterungen und andere Browserdaten bleiben unberührt.',
        en: 'This works in one direction, from Arc to Ahoi: while checked, Ahoi ' +
            'keeps replacing the sidebar with Arc’s state across every workspace ' +
            'from Arc. Changes in Ahoi do not reach Arc, and sidebar entries ' +
            'saved manually in those workspaces are discarded. History, cookies, ' +
            'extensions and other browser data stay untouched.',
      },
      ahoiArcMirrorChecking: {
        de: 'Arc wird geprüft …',
        en: 'Checking Arc…',
      },
      ahoiArcMirrorActive: {
        de: 'Die Sidebar wird laufend aus Arc übernommen.',
        en: 'The sidebar is being kept in sync from Arc.',
      },
      ahoiArcMirrorCurrent: {
        de: 'Die Sidebar ist aktuell.',
        en: 'The sidebar is up to date.',
      },
      ahoiArcMirrorDeferred: {
        de: 'Workspaces mit offenen Tabs werden entfernt, sobald diese Tabs ' +
            'geschlossen sind.',
        en: 'Workspaces with open tabs will be removed once those tabs are ' +
            'closed.',
      },
      ahoiArcMirrorNotFound: {
        de: 'Arc wurde nicht gefunden. Die laufende Synchronisierung pausiert.',
        en: 'Arc was not found. Continuous syncing is paused.',
      },
      ahoiArcMirrorSourceChanged: {
        de: 'Arc schreibt gerade. Ahoi versucht es gleich erneut.',
        en: 'Arc is writing right now. Ahoi will retry shortly.',
      },
      ahoiArcMirrorRecovery: {
        de: 'Ein früherer Import braucht zuerst eine Wiederherstellung. Schalte die Synchronisierung aus, wähle unten „Arc-Daten suchen“ und schließe den fehlgeschlagenen Import ab; deine aktuelle Seitenleiste bleibt dabei erhalten.',
        en: 'An earlier import needs recovery first. Turn syncing off, choose “Find Arc data” below and dismiss the failed import; your current sidebar is kept.',
      },
      ahoiArcMirrorError: {
        de: 'Die Sidebar konnte gerade nicht abgeglichen werden.',
        en: 'The sidebar could not be synced right now.',
      },
    };

export const ARC_RECOVERY_FALLBACK_TEXT:
    {[key: string]: ArcImportFallbackText} = {
      ahoiArcImportDismissFailedImportConfirm: {
        de: 'Aktuelle Seitenleiste und Sicherung behalten. Den fehlgeschlagenen Import abschließen.',
        en: 'Keep the current sidebar and backup. Dismiss the failed import.',
      },
      ahoiArcImportDismissFailedImport: {
        de: 'Fehlgeschlagenen Import abschließen',
        en: 'Dismiss failed import',
      },
      ahoiArcImportDismissMirrorNotice: {
        de: 'Schalte „Arc und Ahoi laufend synchronisieren“ oben aus und warte, bis der Abgleich beendet ist.',
        en: 'Turn off “Keep Arc and Ahoi in sync” above and wait for syncing to finish.',
      },
      ahoiArcImportDismissed: {
        de: 'Der fehlgeschlagene Import wurde abgeschlossen. Die aktuelle Seitenleiste und die Sicherung bleiben erhalten.',
        en: 'The failed import was dismissed. The current sidebar and backup were kept.',
      },
    };
