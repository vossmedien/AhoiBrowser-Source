// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {webUIResponse} from 'chrome://resources/js/cr.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import {flush} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';
import type {SettingsImportDataDialogElement} from 'chrome://settings/lazy_load.js';
import {ImportDataBrowserProxyImpl} from 'chrome://settings/lazy_load.js';
import {PrefService, PrefsBrowserProxy} from 'chrome://settings/settings.js';
import {assertDeepEquals, assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js';
import {microtasksFinished} from 'chrome://webui-test/test_util.js';

import type {MutableArcImportSection} from './ahoi_arc_import_section_test_support.js';
import {preview, standardProfiles, stats, TestImportDataBrowserProxy} from './ahoi_arc_import_section_test_support.js';
import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js';

suite('AhoiArcStandardImportSurface', () => {
  let dialog: SettingsImportDataDialogElement;
  let browserProxy: TestImportDataBrowserProxy;
  let originalChromeSend: typeof chrome.send;

  setup(async () => {
    // Import fixtures must not depend on the live Arc extension inventory.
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
      } else if (message === 'ahoiArcMirrorSet') {
        webUIResponse(args![0] as string, true, {
          enabled: args![1] as boolean,
          foldersAsWorkspaces: false,
          status: 'ok',
          managedWorkspaces: 0,
          deferredWorkspaces: 0,
        });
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
  });

  teardown(() => {
    dialog.remove();
    chrome.send = originalChromeSend;
  });

  async function selectSource(index: number) {
    dialog.$.browserSelect.selectedIndex = index;
    dialog.$.browserSelect.dispatchEvent(new CustomEvent('change'));
    await dialog.updateComplete;
  }

  function getArcSection(): MutableArcImportSection {
    return (dialog.$ as unknown as {ahoiArcImport: MutableArcImportSection})
        .ahoiArcImport;
  }

  test(
      'arcUsesTheStandardSourceSelectAndCannotCallStandardImport', async () => {
        const optionLabels = Array.from(dialog.$.browserSelect.options)
                                 .map(option => option.textContent.trim());
        assertEquals(3, optionLabels.length);
        assertTrue(optionLabels[1]!.includes('Arc'));
        assertEquals('Bookmarks HTML File', optionLabels[2]);

        await selectSource(1);
        const arcSection = getArcSection();
        assertFalse(arcSection.hidden);
        assertTrue(dialog.$.import.hidden);
        assertTrue(dialog.$.import.disabled);

        dialog.$.import.click();
        assertEquals(0, browserProxy.getCallCount('importData'));
        assertEquals(0, browserProxy.getCallCount('importFromBookmarksFile'));

        await selectSource(2);
        assertTrue(arcSection.hidden);
        assertFalse(dialog.$.import.hidden);
        dialog.$.import.click();
        await browserProxy.whenCalled('importFromBookmarksFile');
        assertEquals(0, browserProxy.getCallCount('importData'));
      });

  test(
      'arcMirrorToggleIsAvailableAndReflectsTheBridgeState', async () => {
        await selectSource(1);
        const arcSection = getArcSection();
        await microtasksFinished();
        const root = arcSection.shadowRoot!;
        const toggle = root.querySelector<HTMLElement&{checked: boolean}>(
            '#ahoiArcMirrorToggle')!;
        assertTrue(!!toggle);
        assertFalse(toggle.checked);
        assertEquals('', root.querySelector('#ahoiArcMirrorStatus')!
                             .textContent.trim());

        toggle.click();
        await microtasksFinished();
        assertTrue(
            (arcSection as unknown as {arcMirrorEnabled_: boolean})
                .arcMirrorEnabled_);
        assertTrue(root.querySelector('#ahoiArcMirrorStatus')!
                       .textContent.trim().length > 0);
      });

  test('arcMirrorReportsCheckingUntilItsFirstPassFinished', async () => {
    await selectSource(1);
    const arcSection = getArcSection();
    await microtasksFinished();
    const mirror = arcSection as unknown as
        {arcMirrorEnabled_: boolean, arcMirrorStatus_: object};
    const state = {status: 'noChanges', deferredWorkspaces: 0};
    mirror.arcMirrorEnabled_ = true;
    mirror.arcMirrorStatus_ = {...state, checking: true};
    await microtasksFinished();
    const status = arcSection.shadowRoot!.querySelector('#ahoiArcMirrorStatus')!;
    const checkingText = status.textContent.trim();
    assertTrue(checkingText.length > 0);

    mirror.arcMirrorStatus_ = {...state, checking: false};
    await microtasksFinished();
    assertFalse(status.textContent.trim() === checkingText);
  });

  test(
      'splitChoiceOnlyAppearsForRealPreviewSplitsAndCommitNeedsSelectedData',
      async () => {
        await selectSource(1);
        const arcSection = getArcSection();
        arcSection.arcImportStage_ = 'preview';
        arcSection.arcImportPreview_ = preview(0);
        arcSection.arcSelectedProfiles_ = [];
        arcSection.requestUpdate();
        await arcSection.updateComplete;

        assertEquals(
            7, arcSection.shadowRoot!.querySelectorAll('.counts > li').length);
        assertFalse(
            !!arcSection.shadowRoot!.querySelector('dt, dd, [role="term"]'));
        assertFalse(!!arcSection.shadowRoot!.querySelector(
            '#ahoiArcReconstructSplits'));
        const commit = arcSection.shadowRoot!.querySelector<HTMLElement&{
          disabled: boolean,
        }>('#ahoiArcCommit')!;
        assertTrue(commit.disabled);

        arcSection.arcImportPreview_ = preview(2);
        arcSection.arcSelectedProfiles_ = ['Default'];
        arcSection.requestUpdate();
        await arcSection.updateComplete;
        assertTrue(!!arcSection.shadowRoot!.querySelector(
            '#ahoiArcReconstructSplits'));

        const checkboxes =
            Array.from(arcSection.shadowRoot!.querySelectorAll<HTMLElement>(
                '.arc-import-checkbox'));
        assertEquals(3, checkboxes.length);
        for (const checkbox of checkboxes) {
          const checkboxStyle = getComputedStyle(checkbox);
          assertEquals('flex', checkboxStyle.display);
          assertEquals('flex-start', checkboxStyle.alignItems);
          assertEquals(
              '12px',
              checkboxStyle
                  .getPropertyValue('--cr-checkbox-label-padding-start')
                  .trim());
          const label = checkbox.shadowRoot!.querySelector<HTMLElement>(
              '#labelContainer')!;
          assertEquals('12px', getComputedStyle(label).paddingInlineStart);
          const box =
              checkbox.shadowRoot!.querySelector<HTMLElement>(
                                      '#checkbox')!.getBoundingClientRect();
          const firstLineCenter = label.getBoundingClientRect().top +
              parseFloat(getComputedStyle(label).lineHeight) / 2;
          assertTrue(Math.abs(box.top + box.height / 2 - firstLineCenter) < 1);
        }

        assertTrue(
            !!arcSection.shadowRoot!.querySelector('#ahoiArcBackupNotice'));
        assertFalse(!!arcSection.shadowRoot!.querySelector(
            '#ahoiArcBackupConfirmation, #ahoiArcCommitConfirmation'));
        assertFalse(commit.disabled);

        const sidebarChoice = arcSection.shadowRoot!.querySelector<HTMLElement>(
            '#ahoiArcImportSidebar')!;
        sidebarChoice.click();
        await microtasksFinished();
        assertTrue(arcSection.shadowRoot!
                       .querySelector<HTMLElement&{disabled: boolean}>(
                           '#ahoiArcCommit')!.disabled);
        sidebarChoice.click();
        await microtasksFinished();
        assertFalse(arcSection.shadowRoot!
                        .querySelector<HTMLElement&{disabled: boolean}>(
                            '#ahoiArcCommit')!.disabled);
      });

  test('primaryClickConfirmsTheCurrentPlanAndBackupOnlyOnce', async () => {
    await selectSource(1);
    const arcSection = getArcSection();
    arcSection.arcImportStage_ = 'preview';
    arcSection.arcImportPreview_ = preview(2);
    arcSection.arcSelectedProfiles_ = ['Default'];
    arcSection.requestUpdate();
    await arcSection.updateComplete;

    const requests: unknown[][] = [];
    const originalSend = chrome.send;
    chrome.send = (message: string, args?: unknown[]) => {
      if (message === 'ahoiArcCommit') {
        requests.push(args ?? []);
      } else {
        originalSend(message, args);
      }
    };
    try {
      const commit =
          arcSection.shadowRoot!.querySelector<HTMLElement>('#ahoiArcCommit')!;
      commit.click();
      commit.click();
      assertEquals(1, requests.length);
      const request = requests[0]!;
      assertEquals('fixture-token-without-source-data', request[1]);
      assertEquals('rename', request[2]);
      assertDeepEquals(['Default'], request[3]);
      assertEquals(true, request[4]);
      assertEquals(true, request[6]);
      assertEquals(true, request[7]);
      assertEquals('committing', arcSection.arcImportStage_);
      webUIResponse(request[0] as string, true, {
        status: 'noChanges',
        stats,
        renamedWorkspaces: 0,
        skippedWorkspaces: 0,
        mergedWorkspaces: 0,
        reconstructedSplits: 0,
        approximatedFourPaneRatios: 0,
      });
      await microtasksFinished();
      assertEquals('done', arcSection.arcImportStage_);
      const root = arcSection.shadowRoot!;
      assertEquals(1, root.querySelectorAll('[role="status"]').length);
      assertEquals(
          loadTimeData.getString('ahoiArcImportNoChanges'),
          root.querySelector('#ahoiArcImportStatus')!.textContent.trim());
      assertFalse(!!root.querySelector('.result-counts, #ahoiArcDiscover'));
    } finally {
      chrome.send = originalSend;
    }
  });

  for (const status of ['ok', 'recoveryRequired']) {
    test(
        `recoveryIsExplicitSingleSubmitWithoutAutoRetry_${status}`,
        async () => {
          await selectSource(1);
          const section = getArcSection();
          section.arcImportStage_ = 'error';
          section.arcImportPreview_ = {
            ...preview(0),
            status: 'recoveryRequired'
          };
          section.requestUpdate();
          await section.updateComplete;
          const requests: Array<{message: string, args: unknown[]}> = [];
          const originalSend = chrome.send;
          chrome.send = (message: string, args?: unknown[]) => {
            if (['ahoiArcRecover', 'ahoiArcDiscover', 'ahoiArcCommit'].includes(
                    message)) {
              requests.push({message, args: args ?? []});
            } else {
              originalSend(message, args);
            }
          };
          try {
            // Rendering the recovery warning must never perform the recovery.
            assertEquals(0, requests.length);
            const recover = section.shadowRoot!.querySelector<HTMLElement>(
                '#ahoiArcRecover')!;
            assertTrue(!!recover);
            assertEquals(
                'ahoiArcRecoveryNotice',
                recover.getAttribute('aria-describedby'));
            recover.click();
            recover.click();
            // A synchronously queued discovery click is locked too.
            section.shadowRoot!.querySelector<HTMLElement>(
                                   '#ahoiArcDiscover')!.click();
            assertEquals(1, requests.length);
            assertEquals('ahoiArcRecover', requests[0]!.message);
            assertEquals(true, requests[0]!.args[1]);
            assertEquals('recovering', section.arcImportStage_);
            await microtasksFinished();
            assertTrue(section.shadowRoot!
                           .querySelector<HTMLElement&{disabled: boolean}>(
                               '#ahoiArcDiscover')!.disabled);
            webUIResponse(
                requests[0]!.args[0] as string, true, {...preview(0), status});
            await microtasksFinished();
            assertEquals(
                status === 'ok' ? 'recovered' : 'error',
                section.arcImportStage_);
            assertEquals(1, requests.length);
            assertEquals(null, section.arcImportResult_);
            assertFalse(
                !!section.shadowRoot!.querySelector('#ahoiArcCommit, .result'));
            assertEquals(
                status !== 'ok',
                !!section.shadowRoot!.querySelector('#ahoiArcRecover'));
          } finally {
            chrome.send = originalSend;
          }
        });
  }

  test('resultReportsImportedSkippedDegradedExcludedAndFourPane', async () => {
    await selectSource(1);
    const arcSection = getArcSection();
    arcSection.arcImportResult_ = {
      approximatedFourPaneRatios: 3,
      mergedWorkspaces: 0,
      reconstructedSplits: 2,
      renamedWorkspaces: 0,
      skippedWorkspaces: 1,
      stats,
      status: 'ok',
    };
    arcSection.arcImportStage_ = 'done';
    arcSection.requestUpdate();
    await arcSection.updateComplete;

    assertEquals(
        1, arcSection.shadowRoot!.querySelectorAll('[role="status"]').length);
    assertFalse(!!arcSection.shadowRoot!.querySelector('#ahoiArcDiscover'));
    const resultText = (id: string) =>
        arcSection.shadowRoot!.querySelector(id)!.textContent.trim();
    assertEquals(
        9,
        arcSection.shadowRoot!.querySelectorAll('.result-counts > li').length);
    assertFalse(
        !!arcSection.shadowRoot!.querySelector('dt, dd, [role="term"]'));
    assertEquals('2', resultText('#ahoiArcResultWorkspaces'));
    assertEquals('1', resultText('#ahoiArcResultSkipped'));
    assertEquals('1', resultText('#ahoiArcResultDegraded'));
    assertEquals('7', resultText('#ahoiArcResultExcluded'));
    assertEquals('4', resultText('#ahoiArcResultDeduplicated'));
    assertEquals('3', resultText('#ahoiArcResultFourPane'));
  });

  // #97: naming the result sections after the live status region made Blink's
  // accessibility tree hit a label-or-description DCHECK (renderer crash with
  // a screen reader on). The sections carry the same name as plain text.
  test('resultSectionsAreNotNamedByALiveRegion', async () => {
    await selectSource(1);
    const arcSection = getArcSection();
    arcSection.arcImportResult_ = {
      approximatedFourPaneRatios: 0,
      mergedWorkspaces: 0,
      reconstructedSplits: 0,
      renamedWorkspaces: 0,
      skippedWorkspaces: 0,
      stats,
      status: 'ok',
      history: {
        selected: true,
        status: 'ok',
        added: 1,
        deduplicated: 0,
        expired: 0,
        excluded: 0,
      },
    };
    arcSection.arcImportStage_ = 'done';
    arcSection.requestUpdate();
    await arcSection.updateComplete;

    const root = arcSection.shadowRoot!;
    const results = root.querySelectorAll<HTMLElement>('section.result');
    assertEquals(2, results.length);
    const live = new Set(
        Array.from(root.querySelectorAll(
                       '[aria-live], [role="status"], [role="alert"]'))
            .map(element => element.id)
            .filter(id => !!id));
    for (const element of root.querySelectorAll(
             '[aria-labelledby], [aria-describedby]')) {
      const ids = [
        ...(element.getAttribute('aria-labelledby') ?? '').split(/\s+/),
        ...(element.getAttribute('aria-describedby') ?? '').split(/\s+/),
      ].filter(id => !!id);
      for (const id of ids) {
        assertFalse(live.has(id), id);
      }
    }
    const status =
        root.querySelector('#ahoiArcImportStatus')!.textContent.trim();
    assertTrue(status.length > 0);
    for (const result of results) {
      assertEquals(status, result.getAttribute('aria-label'));
    }
  });

  test('foldersAsWorkspacesIsAPreviewBoundCategoryOption', async () => {
    await selectSource(1);
    const section = getArcSection();
    section.arcImportStage_ = 'preview';
    section.arcImportPreview_ = preview(0);
    section.arcSelectedProfiles_ = ['Default'];
    section.requestUpdate();
    await section.updateComplete;
    const root = section.shadowRoot!;
    // Only offered when the source has pinned top-level folders.
    assertFalse(!!root.querySelector('#ahoiArcFoldersAsWorkspaces'));

    section.arcImportPreview_ = {
      ...preview(0),
      stats: {...stats, splits: 0, topLevelFolders: 2, folderWorkspaces: 0},
    };
    section.requestUpdate();
    await section.updateComplete;
    const option = root.querySelector<HTMLElement&{checked: boolean}>(
        '#ahoiArcFoldersAsWorkspaces')!;
    assertTrue(!!option);
    assertTrue(option.classList.contains('arc-import-checkbox'));
    assertTrue(!!option.closest('fieldset.options'));
    assertFalse(option.checked);

    const requests: Array<{message: string, args: unknown[]}> = [];
    const originalSend = chrome.send;
    chrome.send = (message: string, args?: unknown[]) => {
      if (['ahoiArcDiscover', 'ahoiArcCommit'].includes(message)) {
        requests.push({message, args: args ?? []});
      } else {
        originalSend(message, args);
      }
    };
    try {
      // Changing the layout never commits; it requests a fresh preview.
      option.click();
      await microtasksFinished();
      assertEquals(1, requests.length);
      assertEquals('ahoiArcDiscover', requests[0]!.message);
      assertEquals(true, requests[0]!.args[1]);
      assertEquals('discovering', section.arcImportStage_);

      webUIResponse(requests[0]!.args[0] as string, true, {
        ...preview(0),
        foldersAsWorkspaces: true,
        stats: {...stats, splits: 0, topLevelFolders: 2, folderWorkspaces: 2},
        targetWorkspaces: ['Crew', 'Alpha', 'Beta'],
      });
      await microtasksFinished();
      assertEquals('preview', section.arcImportStage_);
      assertDeepEquals(['Default'], section.arcSelectedProfiles_);
      assertTrue(root.querySelector<HTMLElement&{checked: boolean}>(
                         '#ahoiArcFoldersAsWorkspaces')!.checked);
      assertEquals(3, root.querySelectorAll('.targets > li').length);

      root.querySelector<HTMLElement>('#ahoiArcCommit')!.click();
      assertEquals(2, requests.length);
      assertEquals('ahoiArcCommit', requests[1]!.message);
      assertEquals(true, requests[1]!.args[8]);
    } finally {
      chrome.send = originalSend;
    }
  });

  // ADR 0011 WS-ISO-10: an Arc profile can become one fully separated
  // Workspace. The choice is per Arc profile, off by default, and travels
  // with the confirmed preview as the tenth commit argument.
  test('arcProfileCanBeImportedAsAFullySeparatedWorkspace', async () => {
    await selectSource(1);
    const section = getArcSection();
    section.arcImportStage_ = 'preview';
    section.arcImportPreview_ = preview(0);
    section.arcSelectedProfiles_ = ['Default'];
    section.arcSeparatedProfiles_ = [];
    section.requestUpdate();
    await section.updateComplete;
    const root = section.shadowRoot!;
    // No Arc profile information, no separation choice.
    assertFalse(!!root.querySelector('#ahoiArcSeparatedProfiles'));

    section.arcImportPreview_ = {
      ...preview(0),
      arcProfiles: [
        {
          name: 'Default',
          spaces: 2,
          workspaceName: 'Arc \u2013 Default',
          alreadySeparated: false,
        },
        {
          name: 'Profile 1',
          spaces: 1,
          workspaceName: 'Kunde',
          alreadySeparated: true,
        },
      ],
    };
    section.requestUpdate();
    await section.updateComplete;
    const choices =
        Array.from(root.querySelectorAll<HTMLElement&{checked: boolean}>(
            '#ahoiArcSeparatedProfiles .arc-separated-profile'));
    assertEquals(2, choices.length);
    assertTrue(!!choices[0]!.closest('fieldset.options'));
    assertFalse(choices[0]!.checked);
    assertFalse(choices[1]!.checked);
    assertEquals('Profile 1', choices[1]!.dataset['arcProfile']);
    assertTrue(choices[1]!.textContent.includes('Kunde'));

    choices[1]!.click();
    await microtasksFinished();
    assertDeepEquals(['Profile 1'], section.arcSeparatedProfiles_);

    const requests: unknown[][] = [];
    const originalSend = chrome.send;
    chrome.send = (message: string, args?: unknown[]) => {
      if (message === 'ahoiArcCommit') {
        requests.push(args ?? []);
      } else {
        originalSend(message, args);
      }
    };
    try {
      root.querySelector<HTMLElement>('#ahoiArcCommit')!.click();
      assertEquals(1, requests.length);
      assertEquals(11, requests[0]!.length);
      assertEquals(false, requests[0]![8]);
      assertDeepEquals(['Profile 1'], requests[0]![9]);
      assertEquals(false, requests[0]![10]);

      // A repeated import finds the earlier separated Workspace instead of
      // creating a second one; the result reports it.
      webUIResponse(requests[0]![0] as string, true, {
        status: 'ok',
        stats,
        renamedWorkspaces: 0,
        skippedWorkspaces: 0,
        mergedWorkspaces: 0,
        reconstructedSplits: 0,
        approximatedFourPaneRatios: 0,
        separatedWorkspaces: 0,
        existingSeparatedWorkspaces: 1,
        failedSeparatedWorkspaces: 0,
      });
      await microtasksFinished();
      assertEquals('done', section.arcImportStage_);
      assertEquals(10, root.querySelectorAll('.result-counts > li').length);
      assertEquals(
          '1',
          root.querySelector('#ahoiArcResultSeparated')!.textContent.trim());
      assertFalse(!!root.querySelector('#ahoiArcSeparatedFailed'));
    } finally {
      chrome.send = originalSend;
    }
  });

  test('historyIsASeparateDefaultOnCategoryWithCountOnlyResult',
       async () => {
         await selectSource(1);
         const section = getArcSection();
         section.arcImportStage_ = 'preview';
         section.arcImportPreview_ = preview(0);
         section.arcSelectedProfiles_ = ['Default'];
         section.requestUpdate();
         await section.updateComplete;
         const root = section.shadowRoot!;
         // Only offered when an Arc profile has a History database.
         assertFalse(!!root.querySelector('#ahoiArcImportHistory'));

         section.arcImportPreview_ = {...preview(0), historyAvailable: true};
         section.requestUpdate();
         await section.updateComplete;
         const history = root.querySelector<HTMLElement&{checked: boolean}>(
             '#ahoiArcImportHistory')!;
         assertTrue(!!history);
         assertTrue(history.checked);
         assertTrue(history.classList.contains('arc-import-checkbox'));
         assertTrue(!!history.closest('fieldset.options'));

         const commit = () =>
             root.querySelector<HTMLElement&{disabled: boolean}>(
                 '#ahoiArcCommit')!;
         // History alone is a valid selection; no category at all is not.
         root.querySelector<HTMLElement>('#ahoiArcImportSidebar')!.click();
         await microtasksFinished();
         assertFalse(commit().disabled);
         history.click();
         await microtasksFinished();
         assertTrue(commit().disabled);
         history.click();
         await microtasksFinished();
         assertFalse(commit().disabled);

         const requests: unknown[][] = [];
         const originalSend = chrome.send;
         chrome.send = (message: string, args?: unknown[]) => {
           if (message === 'ahoiArcCommit') {
             requests.push(args ?? []);
           } else {
             originalSend(message, args);
           }
         };
         try {
           commit().click();
           assertEquals(1, requests.length);
           assertEquals(false, requests[0]![4]);
           assertDeepEquals([], requests[0]![9]);
           assertEquals(true, requests[0]![10]);
           webUIResponse(requests[0]![0] as string, true, {
             status: 'ok',
             stats,
             renamedWorkspaces: 0,
             skippedWorkspaces: 0,
             mergedWorkspaces: 0,
             reconstructedSplits: 0,
             approximatedFourPaneRatios: 0,
             history: {
               selected: true,
               status: 'ok',
               added: 5,
               deduplicated: 2,
               expired: 1,
               excluded: 3,
             },
           });
           await microtasksFinished();
           assertEquals('done', section.arcImportStage_);
           const text = (id: string) =>
               root.querySelector(id)!.textContent.trim();
           assertEquals('5', text('#ahoiArcResultHistoryAdded'));
           assertEquals('2', text('#ahoiArcResultHistoryPresent'));
           assertEquals('4', text('#ahoiArcResultHistorySkipped'));
           assertFalse(!!root.querySelector('#ahoiArcHistoryFailure'));
         } finally {
           chrome.send = originalSend;
         }
       });

  test('historyFailureIsReportedBesideACommittedSidebar', async () => {
    await selectSource(1);
    const section = getArcSection();
    section.arcImportResult_ = {
      approximatedFourPaneRatios: 0,
      mergedWorkspaces: 0,
      reconstructedSplits: 0,
      renamedWorkspaces: 0,
      skippedWorkspaces: 0,
      stats,
      status: 'ok',
      history: {
        selected: true,
        status: 'transactionFailed',
        added: 0,
        deduplicated: 0,
        expired: 0,
        excluded: 0,
      },
    };
    section.arcImportStage_ = 'done';
    section.requestUpdate();
    await section.updateComplete;
    const root = section.shadowRoot!;
    assertEquals(
        loadTimeData.getString('ahoiArcImportSuccess'),
        root.querySelector('#ahoiArcImportStatus')!.textContent.trim());
    assertTrue(!!root.querySelector('.result-counts'));
    assertTrue(!!root.querySelector('#ahoiArcHistoryFailure'));
    assertEquals('0', root.querySelector('#ahoiArcResultHistoryAdded')!
                          .textContent.trim());
  });

  test('unsupportedArcSchemaHasSpecificFailClosedStatus', async () => {
    await selectSource(1);
    const arcSection = getArcSection();
    arcSection.arcImportPreview_ = {
      ...preview(0),
      status: 'malformedSerializedMap',
    };
    arcSection.arcImportStage_ = 'error';
    arcSection.requestUpdate();
    await arcSection.updateComplete;

    assertEquals(
        loadTimeData.getString('ahoiArcImportUnsupportedData'),
        arcSection.shadowRoot!.querySelector(
                                  '#ahoiArcImportStatus')!.textContent.trim());
  });
});
