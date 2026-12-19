// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// #132, user decision E6: a repeated Arc import merges by default and deletes
// nothing; replacing the rows of an earlier import needs the confirmation
// dialog of settings-ahoi-arc-import-conflict.

import {webUIResponse} from 'chrome://resources/js/cr.js';
import {flush} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import type {SettingsImportDataDialogElement} from 'chrome://settings/lazy_load.js';
import {ImportDataBrowserProxyImpl} from 'chrome://settings/lazy_load.js';
import {PrefService, PrefsBrowserProxy} from 'chrome://settings/settings.js';
import {assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js';
import {microtasksFinished} from 'chrome://webui-test/test_util.js';

import type {MutableArcImportSection} from './ahoi_arc_import_section_test_support.js';
import {preview, standardProfiles, stats, TestImportDataBrowserProxy} from './ahoi_arc_import_section_test_support.js';
import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js';

type ConflictSection = MutableArcImportSection&{arcConflictPolicy_: string};

interface ConflictElement extends HTMLElement {
  value: string;
  updateComplete: Promise<boolean>;
}

interface DialogElement extends HTMLElement {
  open: boolean;
}

suite('AhoiArcImportConflict', () => {
  let dialog: SettingsImportDataDialogElement;
  let browserProxy: TestImportDataBrowserProxy;
  let originalChromeSend: typeof chrome.send;
  let commits: unknown[][];

  setup(async () => {
    commits = [];
    originalChromeSend = chrome.send;
    chrome.send = (message: string, args?: unknown[]) => {
      if (message === 'ahoiArcExtensionDiscover') {
        webUIResponse(args![0] as string, true, {
          status: 'ok',
          token: 'fixture-extension-token',
          entries: [],
          targetReady: true,
          classicAvailable: false,
        });
      } else if (message === 'ahoiArcMirrorGet') {
        webUIResponse(args![0] as string, true, {
          enabled: false,
          foldersAsWorkspaces: false,
          status: 'noChanges',
          managedWorkspaces: 0,
          deferredWorkspaces: 0,
        });
      } else if (message === 'ahoiArcCommit') {
        commits.push(args ?? []);
      } else if (message !== 'ahoiArcExtensionCancel') {
        originalChromeSend(message, args);
      }
    };
    const prefs: chrome.settingsPrivate.PrefObject[] = [];
    for (const key of ['import_dialog_history',
                 'import_dialog_bookmarks',
                 'import_dialog_saved_passwords',
                 'import_dialog_search_engine',
                 'import_dialog_autofill_form_data',
    ]) {
      prefs.push({
        key,
        type: chrome.settingsPrivate.PrefType.BOOLEAN,
        value: true,
      });
    }
    PrefsBrowserProxy.setInstance(new TestPrefsBrowserProxy(prefs));
    PrefService.resetInstanceForTesting();
    browserProxy = new TestImportDataBrowserProxy(standardProfiles);
    ImportDataBrowserProxyImpl.setInstance(browserProxy);
    document.body.innerHTML = window.trustedTypes!.emptyHTML;

    dialog = document.createElement('settings-import-data-dialog');
    document.body.appendChild(dialog);
    await PrefService.getInstance().whenInitialized();
    await browserProxy.whenCalled('initializeImportDialog');
    flush();
    await dialog.updateComplete;
    dialog.$.browserSelect.selectedIndex = 1;
    dialog.$.browserSelect.dispatchEvent(new CustomEvent('change'));
    await dialog.updateComplete;
  });

  teardown(() => {
    dialog.remove();
    chrome.send = originalChromeSend;
  });

  function getArcSection(): ConflictSection {
    return (dialog.$ as unknown as {ahoiArcImport: ConflictSection})
        .ahoiArcImport;
  }

  function getConflict(): ConflictElement {
    return getArcSection().shadowRoot!.querySelector<ConflictElement>(
        '#ahoiArcImportConflict')!;
  }

  function query<T extends HTMLElement>(selector: string): T|null {
    return getConflict().shadowRoot!.querySelector<T>(selector);
  }

  async function showPreview(preservedItems: number, token: string) {
    const section = getArcSection();
    section.arcImportStage_ = 'preview';
    section.arcImportPreview_ = {
      ...preview(0),
      snapshotToken: token,
      stats: {...stats, splits: 0, preservedItems},
    };
    section.arcSelectedProfiles_ = ['Default'];
    section.requestUpdate();
    await section.updateComplete;
    await getConflict().updateComplete;
  }

  async function settle() {
    await microtasksFinished();
    await getArcSection().updateComplete;
    await getConflict().updateComplete;
  }

  function commit() {
    getArcSection()
        .shadowRoot!.querySelector<HTMLElement>('#ahoiArcCommit')!.click();
  }

  function policyOptionsHidden(): boolean {
    return getArcSection()
        .shadowRoot!.querySelector<HTMLElement>(
            '#ahoiArcConflictPolicyOptions')!.hidden;
  }

  test('repeatedImportMergesByDefaultAndKeepsDifferingRows', async () => {
    await showPreview(2, 'token-a');

    const notice = query<HTMLElement>('#ahoiArcConflictNotice')!;
    assertTrue(notice.textContent.includes('2'));
    assertTrue(!!query('#ahoiArcReplace'));
    assertFalse(query<DialogElement>('#ahoiArcReplaceDialog')!.open);
    assertFalse(policyOptionsHidden());

    commit();
    assertEquals(1, commits.length);
    // The commit carries the merge default, never the replacement.
    assertEquals('token-a', commits[0]![1]);
    assertEquals('rename', commits[0]![2]);
  });

  test('replaceIsSentOnlyAfterTheDialogIsConfirmed', async () => {
    await showPreview(2, 'token-a');

    query<HTMLElement>('#ahoiArcReplace')!.click();
    await settle();
    assertTrue(query<DialogElement>('#ahoiArcReplaceDialog')!.open);
    assertEquals('rename', getArcSection().arcConflictPolicy_);

    // Cancelling keeps merging.
    query<HTMLElement>('#ahoiArcReplaceCancel')!.click();
    await settle();
    assertFalse(query<DialogElement>('#ahoiArcReplaceDialog')!.open);
    assertEquals('rename', getArcSection().arcConflictPolicy_);

    query<HTMLElement>('#ahoiArcReplace')!.click();
    await settle();
    query<HTMLElement>('#ahoiArcReplaceConfirm')!.click();
    await settle();
    assertFalse(query<DialogElement>('#ahoiArcReplaceDialog')!.open);
    assertEquals('replace', getArcSection().arcConflictPolicy_);
    assertTrue(policyOptionsHidden());
    assertTrue(!!query('#ahoiArcMergeAgain'));

    commit();
    assertEquals(1, commits.length);
    assertEquals('replace', commits[0]![2]);
  });

  test('mergeAgainAndANewPreviewDropTheConfirmation', async () => {
    await showPreview(2, 'token-a');
    query<HTMLElement>('#ahoiArcReplace')!.click();
    await settle();
    query<HTMLElement>('#ahoiArcReplaceConfirm')!.click();
    await settle();
    assertEquals('replace', getArcSection().arcConflictPolicy_);

    query<HTMLElement>('#ahoiArcMergeAgain')!.click();
    await settle();
    assertEquals('rename', getArcSection().arcConflictPolicy_);
    assertFalse(policyOptionsHidden());

    query<HTMLElement>('#ahoiArcReplace')!.click();
    await settle();
    query<HTMLElement>('#ahoiArcReplaceConfirm')!.click();
    await settle();
    assertEquals('replace', getArcSection().arcConflictPolicy_);

    // A confirmation holds for the preview it was given for only.
    await showPreview(3, 'token-b');
    await settle();
    assertEquals('rename', getArcSection().arcConflictPolicy_);
    commit();
    assertEquals('rename', commits[0]![2]);
  });

  test('withoutDifferingRowsNoReplacementIsOffered', async () => {
    await showPreview(0, 'token-a');
    assertFalse(!!query('#ahoiArcConflictNotice'));
    assertFalse(!!query('#ahoiArcReplace'));
    assertFalse(policyOptionsHidden());
  });

  test('resultReportsKeptAndReplacedRows', async () => {
    const section = getArcSection();
    section.arcImportStage_ = 'done';
    section.arcImportResult_ = {
      status: 'noChanges',
      stats: {...stats, preservedItems: 2},
      renamedWorkspaces: 0,
      skippedWorkspaces: 0,
      mergedWorkspaces: 0,
      reconstructedSplits: 0,
      approximatedFourPaneRatios: 0,
    };
    section.requestUpdate();
    await section.updateComplete;
    const root = section.shadowRoot!;
    // Kept rows are shown even when nothing new was added.
    assertEquals(
        '2', root.querySelector('#ahoiArcResultPreserved')!.textContent.trim());
    assertFalse(!!root.querySelector('#ahoiArcResultReplaced'));

    section.arcImportResult_ = {
      status: 'ok',
      stats: {...stats, replacedItems: 3},
      renamedWorkspaces: 0,
      skippedWorkspaces: 0,
      mergedWorkspaces: 0,
      reconstructedSplits: 0,
      approximatedFourPaneRatios: 0,
    };
    section.requestUpdate();
    await section.updateComplete;
    assertEquals(
        '3', root.querySelector('#ahoiArcResultReplaced')!.textContent.trim());
    assertFalse(!!root.querySelector('#ahoiArcResultPreserved'));
  });
});
