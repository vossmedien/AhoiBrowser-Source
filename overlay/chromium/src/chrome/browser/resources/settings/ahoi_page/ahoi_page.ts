// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/cr_elements/cr_input/cr_input.js';
import 'chrome://resources/cr_elements/cr_link_row/cr_link_row.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import '../controls/settings_dropdown_menu.js';
import '../controls/settings_toggle_button.js';
import '../settings_page/settings_section.js';
import './ahoi_control.js';
import './ahoi_ubo.js';
import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js';
// <if expr="not is_chromeos">
import 'chrome://resources/cr_components/theme_color_picker/theme_color_picker.js';
// </if>

import type {CrViewManagerElement} from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';

import type {DropdownMenuOptionList} from '../controls/settings_dropdown_menu.js';
import {loadTimeData} from '../i18n_setup.js';
import {routes} from '../route.js';
import {Router} from '../router.js';
import type {Route, SettingsRoutes} from '../router.js';
import {SearchableViewContainerMixinLit} from '../settings_page/searchable_view_container_mixin_lit.js';

import {getCss} from './ahoi_page.css.js';
import './ahoi_link_routing.js';
import './ahoi_shortcuts.js';

import {getHtml} from './ahoi_page.html.js';
import {SettingsAhoiPageSyncElementBase} from './ahoi_page_sync.js';
import type {BackgroundMotionStatusResponse} from './ahoi_page_types.js';

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>;

export type {RemoteControlStatusResponse, BrowserSettingsSyncStatusResponse,
  PortableExportOptionsResponse, PortableExportPreviewResponse,
  PortableImportPreviewResponse, SyncControlsStatusResponse, LinkRoutingMode,
  LinkRoutingRule, LinkRoutingStatusResponse, ShortcutCommandItem,
  ShortcutLabels, ShortcutStatusResponse, LinkRoutingExampleResponse,
  LinkRoutingDraft} from './ahoi_page_types.js';

export interface SettingsAhoiPageElement {
  $: {
    viewManager: CrViewManagerElement,
  };
}

const SettingsAhoiPageElementBase =
    SearchableViewContainerMixinLit(
        PrefServiceObserverMixinLit(SettingsAhoiPageSyncElementBase));

export class SettingsAhoiPageElement extends SettingsAhoiPageElementBase {
  static get is() {
    return 'settings-ahoi-page';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      routes_: {type: Object},
      cloudKitAvailable_: {type: Boolean},
      developerToolkitEnabledPref_: {type: Object},
      floatingNavigationAutoHideEnabledPref_: {type: Object},
      floatingNavigationDelayOptions_: {type: Array},
      sidebarDensityOptions_: {type: Array},
      sidebarDensityPref_: {type: Object},
      sidebarDensityResetStatus_: {type: String},
      backgroundMotion_: {type: Object},
      historyRetentionOptions_: {type: Array},
      syncEnabledPref_: {type: Object},
      browserSettingsSyncStatus_: {type: Object},
      browserSettingsSyncActionPending_: {type: Boolean},
      browserSettingsSyncActionFailed_: {type: Boolean},
      syncControlsStatus_: {type: Object},
      syncControlsActionPending_: {type: Boolean},
      syncControlsActionFailed_: {type: Boolean},
      remoteControlStatus_: {type: Object},
      remoteControlDeviceId_: {type: String},
      remoteControlPublicKey_: {type: String},
      remoteControlActionPending_: {type: Boolean},
      portableExportOptions_: {type: Object},
      portableSelectedWorkspaceIds_: {type: Array},
      portableIncludeTemporary_: {type: Boolean},
      portableIncludeArchives_: {type: Boolean},
      portableExportPreview_: {type: Object},
      portableExportStatus_: {type: String},
      portableExportPending_: {type: Boolean},
      portableImportPreview_: {type: Object},
      portableImportSelectedWorkspaceIds_: {type: Array},
      portableImportStatus_: {type: String},
      portableImportPending_: {type: Boolean},
    };
  }

  protected accessor routes_: SettingsRoutes = routes;
  protected accessor developerToolkitEnabledPref_: PrefObject<boolean>|
      undefined = undefined;
  protected accessor floatingNavigationAutoHideEnabledPref_:
      PrefObject<boolean>|undefined = undefined;
  protected accessor syncEnabledPref_: PrefObject<boolean>|undefined =
      undefined;
  protected accessor sidebarDensityPref_: PrefObject<number>|undefined =
      undefined;
  protected accessor sidebarDensityResetStatus_: string = '';
  protected accessor sidebarDensityOptions_: DropdownMenuOptionList = [
    {value: 0, name: loadTimeData.getString('ahoiSidebarDensityCompact')},
    {value: 1, name: loadTimeData.getString('ahoiSidebarDensityStandard')},
    {value: 2, name: loadTimeData.getString('ahoiSidebarDensityComfortable')},
  ];

  protected accessor backgroundMotion_: BackgroundMotionStatusResponse|null =
      null;

  protected async onBackgroundMotionChange_(event: Event) {
    const select = event.currentTarget as HTMLSelectElement;
    try {
      this.backgroundMotion_ =
          await sendWithPromise<BackgroundMotionStatusResponse>(
              'ahoiSetBackgroundMotion', Number(select.value));
    } catch {
      // Keeps the last known level; the choice snaps back to it below.
    }
    select.value = String(this.backgroundMotion_?.value ?? select.value);
  }

  protected backgroundMotionHelp_(): string {
    const status = this.backgroundMotion_;
    if (!status) {
      return '';
    }
    const level = status.levels.find(l => l.value === status.value);
    return [level?.help, status.description].filter(Boolean).join(' ');
  }

  protected async onResetSidebarDensityClick_() {
    try {
      const reset = await sendWithPromise<boolean>('ahoiResetSidebarDensity');
      this.sidebarDensityResetStatus_ = loadTimeData.getString(
          reset ? 'ahoiSidebarDensityResetDone' : 'ahoiSidebarDensityResetFailed');
    } catch {
      this.sidebarDensityResetStatus_ =
          loadTimeData.getString('ahoiSidebarDensityResetFailed');
    }
  }

  protected onAutoPictureInPictureClick_() {
    Router.getInstance().navigateTo(
        routes.SITE_SETTINGS_AUTO_PICTURE_IN_PICTURE);
  }

  protected onResetPracticeClick_() {
    // Only this optional checklist changes; no browser or Workspace data.
    for (const checkbox of this.shadowRoot.querySelectorAll<HTMLInputElement>(
             '#ahoiPracticeSteps input[type="checkbox"]')) {
      checkbox.checked = false;
    }
  }

  protected accessor floatingNavigationDelayOptions_: DropdownMenuOptionList = [
    {value: 400, name: loadTimeData.getString('ahoiNavigationDelayFast')},
    {
      value: 650,
      name: loadTimeData.getString('ahoiNavigationDelayBalanced'),
    },
    {
      value: 1000,
      name: loadTimeData.getString('ahoiNavigationDelayRelaxed'),
    },
    {value: 2000, name: loadTimeData.getString('ahoiNavigationDelayLong')},
  ];

  protected accessor historyRetentionOptions_: DropdownMenuOptionList = [
    {value: 30, name: loadTimeData.getString('ahoiHistoryRetention30Days')},
    {value: 90, name: loadTimeData.getString('ahoiHistoryRetention90Days')},
    {value: 365, name: loadTimeData.getString('ahoiHistoryRetention365Days')},
    {value: -1, name: loadTimeData.getString('ahoiHistoryRetentionForever')},
  ];

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener('ahoi-background-motion-changed',
        (status: BackgroundMotionStatusResponse) =>
            this.backgroundMotion_ = status);
    sendWithPromise<BackgroundMotionStatusResponse>('ahoiGetBackgroundMotion')
        .then(status => this.backgroundMotion_ = status,
              () => this.backgroundMotion_ = null);
    this.mirrorPrefs({
      'ahoi.appearance.sidebar_density': 'sidebarDensityPref_',
      'ahoi.developer_toolkit.enabled': 'developerToolkitEnabledPref_',
      'ahoi.navigation.floating_auto_hide_enabled':
          'floatingNavigationAutoHideEnabledPref_',
      'ahoi.sync.enabled': 'syncEnabledPref_',
    });
    this.initializeSyncAndPortability_();
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);

    queueMicrotask(() => {
      if (newRoute === routes.AHOI || newRoute === routes.BASIC) {
        this.$.viewManager.switchView('parent', 'no-animation', 'no-animation');
      }
    });
  }

  protected onAhoiDeveloperToolkitEnabledChange_(event: CustomEvent<boolean>) {
    if (!event.detail) {
      return;
    }

    const prefService = PrefService.getInstance();
    const hasVisibleAddressBarAction =
        prefService
            .getPref<boolean>('ahoi.developer_toolbar.show_cookie_button')
            .value ||
        prefService.getPref<boolean>('ahoi.developer_toolbar.show_cache_button')
            .value ||
        prefService
            .getPref<boolean>('ahoi.developer_toolbar.show_toolkit_button')
            .value;
    if (!hasVisibleAddressBarAction) {
      prefService.setPrefValue(
          'ahoi.developer_toolbar.show_toolkit_button', true);
    }
  }

}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-page': SettingsAhoiPageElement;
  }
}

customElements.define(SettingsAhoiPageElement.is, SettingsAhoiPageElement);
