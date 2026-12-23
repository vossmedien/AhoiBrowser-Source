// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {IconsetMap} from 'chrome://resources/cr_elements/cr_icon/iconset_map.js';
import {webUIListenerCallback} from 'chrome://resources/js/cr.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import type {SettingsAhoiPageElement, SettingsDropdownMenuElement, SettingsMenuElement, SettingsToggleButtonElement} from 'chrome://settings/settings.js';
import {PrefsBrowserProxy, PrefService, routes} from 'chrome://settings/settings.js';
import {assertEquals, assertFalse, assertTrue} from 'chrome://webui-test/chai_assert.js';
import {microtasksFinished} from 'chrome://webui-test/test_util.js';

import {TestPrefsBrowserProxy} from './test_prefs_browser_proxy.js';

let page: SettingsAhoiPageElement;
let prefService: PrefService;

const AHOI_PREFS: chrome.settingsPrivate.PrefObject[] = [
  {
    key: 'ahoi.appearance.glass_enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: true,
  },
  {
    key: 'ahoi.appearance.sidebar_page_tint_enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.navigation.floating_auto_hide_enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: true,
  },
  {
    key: 'ahoi.navigation.floating_reveal_notch_enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: true,
  },
  {
    key: 'ahoi.navigation.floating_auto_hide_delay_ms',
    type: chrome.settingsPrivate.PrefType.NUMBER,
    value: 650,
  },
  {
    key: 'search.suggest_enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.sync.enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.sync.remote_control.enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.sync.history_retention_days',
    type: chrome.settingsPrivate.PrefType.NUMBER,
    value: 90,
  },
  {
    key: 'ahoi.developer_toolkit.enabled',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.developer_toolbar.show_cookie_button',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.developer_toolbar.show_cache_button',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: false,
  },
  {
    key: 'ahoi.developer_toolbar.show_toolkit_button',
    type: chrome.settingsPrivate.PrefType.BOOLEAN,
    value: true,
  },
];

async function createPage(cloudKitAvailable = false) {
  loadTimeData.overrideValues({ahoiCloudKitAvailable: cloudKitAvailable});
  const prefsBrowserProxy = new TestPrefsBrowserProxy(AHOI_PREFS);
  PrefsBrowserProxy.setInstance(prefsBrowserProxy);
  PrefService.resetInstanceForTesting();
  await PrefService.getInstance().whenInitialized();
  prefService = PrefService.getInstance();

  page = document.createElement('settings-ahoi-page');
  document.body.appendChild(page);
  await microtasksFinished();
}

suite('AhoiPage', () => {
  setup(async () => {
    document.body.innerHTML = window.trustedTypes!.emptyHTML;
    await createPage();
  });

  teardown(() => {
    document.body.innerHTML = window.trustedTypes!.emptyHTML;
    PrefService.resetInstanceForTesting();
  });

  test('ownsAhoiAppearanceNavigationSyncAndDeveloperControls', () => {
    const ids = [
      '#ahoiGlassEnabled',
      '#ahoiSidebarPageTintEnabled',
      '#ahoiNavigationAutoHide',
      '#ahoiNavigationRevealNotch',
      '#ahoiNavigationAutoHideDelay',
      '#ahoiSyncEnabled',
      '#ahoiRemoteControlEnabled',
      '#ahoiHistoryRetention',
      '#ahoiDeveloperToolkitEnabled',
      '#ahoiDeveloperToolbarCookies',
      '#ahoiDeveloperToolbarCache',
      '#ahoiDeveloperToolbarHelpers',
    ];
    for (const id of ids) {
      assertTrue(!!page.shadowRoot.querySelector(id), id);
    }
  });

  test('hasDedicatedRouteAndTopLevelMenuItem', async () => {
    assertEquals('/ahoi', routes.AHOI.path);
    assertEquals('ahoi', routes.AHOI.section);

    const menu: SettingsMenuElement = document.createElement('settings-menu');
    document.body.appendChild(menu);
    await microtasksFinished();

    const item = menu.shadowRoot.querySelector<HTMLAnchorElement>('#ahoi');
    assertTrue(!!item);
    assertEquals('/ahoi', item.getAttribute('href'));
  });

  // #109 review 23 Nov: rows asked for 20 px icons in the 24 px "settings"
  // set, which has none of them, and stayed blank beside rows with icons.
  test('everyRowIconExistsInItsIconset', () => {
    const names = new Set<string>();
    const collect = (root: ParentNode) => {
      for (const element of root.querySelectorAll('*')) {
        for (const attribute of ['icon', 'start-icon']) {
          const name = element.getAttribute(attribute);
          if (name) {
            names.add(name);
          }
        }
        if (element.shadowRoot) {
          collect(element.shadowRoot);
        }
      }
    };
    collect(page.shadowRoot);
    assertTrue(names.size > 20, `${names.size} icons`);
    for (const name of names) {
      const [set, icon] = name.split(':');
      const iconset = IconsetMap.getInstance().get(set!);
      assertTrue(!!iconset, name);
      assertTrue(!!iconset.createIcon(icon!), name);
    }
  });

  test('doesNotOwnASeparateArcImportAssistant', () => {
    assertFalse(!!page.shadowRoot.querySelector('#ahoiArcImportAssistant'));
  });

  test('syncOptInCanPrepareLocalStateWithoutCloudKitTransport', async () => {
    const sync = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiSyncEnabled')!;
    const remote = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiRemoteControlEnabled')!;
    const retention =
        page.shadowRoot.querySelector<SettingsDropdownMenuElement>(
            '#ahoiHistoryRetention')!;

    const unavailable = page.shadowRoot.querySelector<HTMLElement>(
        '#ahoiCloudKitUnavailableStatus')!;

    assertFalse(unavailable.hidden);
    assertFalse(sync.checked);
    assertFalse(sync.disabled);
    assertTrue(remote.disabled);
    assertTrue(retention.disabled);

    sync.click();
    await microtasksFinished();

    assertTrue(prefService.getPref<boolean>('ahoi.sync.enabled').value);
    assertTrue(sync.checked);
    assertFalse(sync.disabled);
    assertTrue(remote.disabled);
    assertFalse(retention.disabled);
  });

  test('sidebarPageTintIsOptionalAndPersistsUserChoice', async () => {
    const tint = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiSidebarPageTintEnabled')!;

    assertFalse(tint.checked);
    tint.click();
    await microtasksFinished();

    assertTrue(
        prefService
            .getPref<boolean>('ahoi.appearance.sidebar_page_tint_enabled')
            .value);
  });

  test('commandBarWebSuggestionsAreOptIn', async () => {
    const toggle = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiCommandBarWebSuggestions')!;
    assertTrue(!!toggle);
    assertFalse(toggle.checked);
    toggle.click();
    await microtasksFinished();
    assertTrue(prefService.getPref<boolean>('search.suggest_enabled').value);
  });

  test('futureCloudKitAvailabilityUnlocksSafeSyncPrefs', async () => {
    const sync = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiSyncEnabled')!;
    const remote = page.shadowRoot.querySelector<SettingsToggleButtonElement>(
        '#ahoiRemoteControlEnabled')!;
    const retention =
        page.shadowRoot.querySelector<SettingsDropdownMenuElement>(
            '#ahoiHistoryRetention')!;
    const unavailable = page.shadowRoot.querySelector<HTMLElement>(
        '#ahoiCloudKitUnavailableStatus')!;

    assertFalse(unavailable.hidden);
    webUIListenerCallback('ahoi-remote-control-status-changed', {
      action: '',
      prerequisite: 'syncDisabled',
      syncEnabled: false,
      cloudKitAvailable: true,
      canPair: false,
      canEnable: false,
      enabled: false,
      approvedDeviceIds: [],
    });
    await microtasksFinished();

    assertTrue(unavailable.hidden);
    assertFalse(sync.disabled);
    sync.click();
    await microtasksFinished();

    assertTrue(prefService.getPref<boolean>('ahoi.sync.enabled').value);
    assertFalse(retention.disabled);
    assertEquals(
        90,
        prefService.getPref<number>('ahoi.sync.history_retention_days').value);

    webUIListenerCallback('ahoi-remote-control-status-changed', {
      action: '',
      prerequisite: 'approvedDeviceRequired',
      syncEnabled: true,
      cloudKitAvailable: true,
      canPair: true,
      canEnable: false,
      enabled: false,
      approvedDeviceIds: [],
    });
    await microtasksFinished();
    assertTrue(remote.disabled);

    webUIListenerCallback('ahoi-remote-control-status-changed', {
      action: '',
      prerequisite: 'ready',
      syncEnabled: true,
      cloudKitAvailable: true,
      canPair: true,
      canEnable: true,
      enabled: false,
      approvedDeviceIds: ['10000000-0000-4000-8000-000000000001'],
    });
    await microtasksFinished();
    assertFalse(remote.disabled);
    // A named div without a role is a prohibited accessible name and trips
    // the WebUI DCHECK once a paired device is listed.
    const approved = page.shadowRoot.querySelector<HTMLElement>(
        '#ahoiRemoteControlApprovedDevices')!;
    assertEquals('list', approved.getAttribute('role'));
    assertEquals(
        1, approved.querySelectorAll('.approved-device-row[role="listitem"]')
               .length);
  });

  test('enablingToolkitKeepsOneRecoverableAddressBarEntry', async () => {
    await prefService.setPrefValue(
        'ahoi.developer_toolbar.show_toolkit_button', false);
    const developer =
        page.shadowRoot.querySelector<SettingsToggleButtonElement>(
            '#ahoiDeveloperToolkitEnabled')!;

    developer.click();
    await microtasksFinished();

    assertTrue(
        prefService.getPref<boolean>('ahoi.developer_toolkit.enabled').value);
    assertTrue(
        prefService
            .getPref<boolean>('ahoi.developer_toolbar.show_toolkit_button')
            .value);
  });

  test('websiteGroupsCardShowsAndSavesGroups', async () => {
    const card = page.shadowRoot.querySelector('settings-ahoi-site-groups')!;
    const status = {
      enabled: true,
      canChange: true,
      threshold: 4,
      rules: [{
        id: 'base-x',
        name: 'X',
        domains: 'x.com, twitter.com',
        color: 'grey',
        enabled: true,
        base: true,
        spaces: [],
      }],
      colors: [{id: 'grey', name: 'Grey'}, {id: 'blue', name: 'Blue'}],
      workspaces: [{id: 'w1', name: 'Work'}],
      error: '',
      errorLabel: '',
      labels: {title: 'Site groups', thresholdFrom: 'From $1 tabs'},
    };
    webUIListenerCallback('ahoi-site-groups-changed', status);
    await microtasksFinished();

    const root = card.shadowRoot;
    assertFalse(root.querySelector<HTMLElement>('#ahoiSiteGroups')!.hidden);
    assertEquals(
        '4',
        root.querySelector<HTMLSelectElement>(
                '#ahoiSiteGroupsThreshold')!.value);
    assertEquals(1, root.querySelectorAll('.link-routing-rule').length);
    const domains = root.querySelector<HTMLInputElement>(
        'input[data-field="domains"]')!;
    assertEquals('x.com, twitter.com', domains.value);
    // "All Workspaces" is chosen and cannot be cleared by itself.
    const all = root.querySelector<HTMLInputElement>('[data-space-id=""]')!;
    assertTrue(all.checked);
    assertTrue(all.disabled);
    // Adding needs a website first.
    const add = root.querySelector<HTMLButtonElement>(
        '#ahoiSiteGroupsAddButton')!;
    assertTrue(add.disabled);
    const draft = root.querySelector<HTMLInputElement>(
        '#ahoiSiteGroupsAddDomains')!;
    draft.value = 'example.com';
    draft.dispatchEvent(new Event('input'));
    await microtasksFinished();
    assertFalse(add.disabled);
  });
});
