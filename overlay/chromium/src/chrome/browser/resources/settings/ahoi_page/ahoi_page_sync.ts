// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';
import {SearchableViewContainerMixinLit} from '../settings_page/searchable_view_container_mixin_lit.js';

import type {PortableExportOptionsResponse, PortableExportPreviewResponse,
  PortableImportPreviewResponse, RemoteControlStatusResponse,
  SyncControlsStatusResponse, BrowserSettingsSyncStatusResponse} from './ahoi_page_types.js';

// This base keeps the asynchronous sync and portability state out of the page
// composition. Lit merges its properties with those of the page, which also
// takes the settings mixins from here.
const SettingsAhoiPageSyncElementBase = SearchableViewContainerMixinLit(
    PrefServiceObserverMixinLit(WebUiListenerMixinLit(CrLitElement)));

export abstract class SettingsAhoiPageSyncElement extends
    SettingsAhoiPageSyncElementBase {
  // Widened, so that the page can declare only its own properties.
  static override get properties(): typeof CrLitElement.properties {
    return {
      cloudKitAvailable_: {type: Boolean},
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

  protected accessor cloudKitAvailable_: boolean =
      loadTimeData.getBoolean('ahoiCloudKitAvailable');
  protected accessor browserSettingsSyncStatus_:
      BrowserSettingsSyncStatusResponse|null = null;
  protected accessor browserSettingsSyncActionPending_: boolean = false;
  protected accessor browserSettingsSyncActionFailed_: boolean = false;
  protected accessor syncControlsStatus_: SyncControlsStatusResponse|null = null;
  protected accessor syncControlsActionPending_: boolean = false;
  protected accessor syncControlsActionFailed_: boolean = false;
  protected accessor remoteControlStatus_: RemoteControlStatusResponse|null =
      null;
  protected accessor remoteControlDeviceId_: string = '';
  protected accessor remoteControlPublicKey_: string = '';
  protected accessor remoteControlActionPending_: boolean = false;
  protected accessor portableExportOptions_: PortableExportOptionsResponse|null =
      null;
  protected accessor portableSelectedWorkspaceIds_: string[] = [];
  protected accessor portableIncludeTemporary_: boolean = false;
  protected accessor portableIncludeArchives_: boolean = false;
  protected accessor portableExportPreview_: PortableExportPreviewResponse|null =
      null;
  protected accessor portableExportStatus_: string = '';
  protected accessor portableExportPending_: boolean = false;
  protected accessor portableImportPreview_: PortableImportPreviewResponse|null =
      null;
  protected accessor portableImportSelectedWorkspaceIds_: string[] = [];
  protected accessor portableImportStatus_: string = '';
  protected accessor portableImportPending_: boolean = false;

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener(
        'ahoi-browser-settings-sync-status-changed',
        (status: BrowserSettingsSyncStatusResponse) => {
          this.applyBrowserSettingsSyncStatus_(status);
        });
    this.addWebUiListener(
        'ahoi-remote-control-status-changed',
        (status: RemoteControlStatusResponse) => {
          this.applyRemoteControlStatus_(status);
        });
    this.addWebUiListener(
        'ahoi-sync-controls-status-changed',
        (status: SyncControlsStatusResponse) => {
          this.applySyncControlsStatus_(status);
        });
    this.addWebUiListener(
        'ahoi-portable-export-result', (result: {status: string}) => {
          this.portableExportPending_ = false;
          this.portableExportStatus_ = result.status;
          if (result.status === 'saved') {
            this.portableExportPreview_ = null;
          }
        });
    this.addWebUiListener(
        'ahoi-portable-import-result',
        (result: PortableImportPreviewResponse) => {
          this.portableImportPending_ = false;
          this.portableImportPreview_ =
              result.status === 'preview' ? result : null;
          this.portableImportSelectedWorkspaceIds_ =
              result.status === 'preview' ?
              (result.workspaces || [])
                  .filter(workspace => workspace.destination !== 'conflict')
                  .map(workspace => workspace.id) :
              [];
          this.portableImportStatus_ = result.status;
          if (result.status === 'imported') {
            this.portableExportPreview_ = null;
            void this.refreshPortableExportOptions_();
          }
        });
  }

  protected initializeSyncAndPortability_() {
    void this.refreshRemoteControlStatus_();
    void this.refreshBrowserSettingsSyncStatus_();
    void this.refreshSyncControlsStatus_();
    void this.refreshPortableExportOptions_();
  }

  private async refreshPortableExportOptions_() {
    try {
      this.portableExportOptions_ =
          await sendWithPromise<PortableExportOptionsResponse>(
              'ahoiGetPortableExportOptions');
    } catch {
      this.portableExportStatus_ = 'failed';
    }
  }

  protected onPortableWorkspaceChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLInputElement;
    const id = checkbox.dataset['workspaceId'];
    if (!id) {
      return;
    }
    const selected = new Set(this.portableSelectedWorkspaceIds_);
    checkbox.checked ? selected.add(id) : selected.delete(id);
    this.portableSelectedWorkspaceIds_ = [...selected];
    this.portableExportPreview_ = null;
    this.portableExportStatus_ = '';
  }

  protected onPortableTemporaryChange_(event: Event) {
    this.portableIncludeTemporary_ =
        (event.currentTarget as HTMLInputElement).checked;
    this.portableExportPreview_ = null;
    this.portableExportStatus_ = '';
  }

  protected onPortableArchivesChange_(event: Event) {
    this.portableIncludeArchives_ =
        (event.currentTarget as HTMLInputElement).checked;
    this.portableExportPreview_ = null;
    this.portableExportStatus_ = '';
  }

  protected async onPortablePreviewClick_() {
    if (this.portableExportPending_ ||
        this.portableSelectedWorkspaceIds_.length === 0) {
      return;
    }
    this.portableExportPending_ = true;
    this.portableExportPreview_ = null;
    this.portableExportStatus_ = '';
    try {
      const preview = await sendWithPromise<PortableExportPreviewResponse>(
          'ahoiPreparePortableExport', this.portableSelectedWorkspaceIds_,
          this.portableIncludeTemporary_, this.portableIncludeArchives_);
      this.portableExportPreview_ = preview.status === 'ready' ? preview : null;
      this.portableExportStatus_ = preview.status === 'ready' ? '' : 'failed';
    } catch {
      this.portableExportStatus_ = 'failed';
    } finally {
      this.portableExportPending_ = false;
    }
  }

  protected async onPortableSaveClick_() {
    if (this.portableExportPending_ || !this.portableExportPreview_?.token) {
      return;
    }
    this.portableExportPending_ = true;
    this.portableExportStatus_ = '';
    try {
      const result = await sendWithPromise<{status: string}>(
          'ahoiSavePortableExport', this.portableExportPreview_.token);
      if (result.status !== 'dialog') {
        this.portableExportPending_ = false;
        this.portableExportStatus_ = 'failed';
      }
    } catch {
      this.portableExportPending_ = false;
      this.portableExportStatus_ = 'failed';
    }
  }

  protected portableExportStatusText_(): string {
    const labels = this.portableExportOptions_?.labels;
    switch (this.portableExportStatus_) {
      case 'saved': return labels?.saved || '';
      case 'cancelled': return labels?.cancelled || '';
      case 'failed': return labels?.failed || '';
      default: return '';
    }
  }

  protected async onPortableImportClick_() {
    if (this.portableImportPending_ || this.portableExportPending_) {
      return;
    }
    this.portableImportPending_ = true;
    this.portableImportPreview_ = null;
    this.portableImportSelectedWorkspaceIds_ = [];
    this.portableImportStatus_ = '';
    try {
      const result = await sendWithPromise<{status: string}>(
          'ahoiOpenPortableImport');
      if (result.status !== 'dialog') {
        this.portableImportPending_ = false;
        this.portableImportStatus_ = 'failed';
      }
    } catch {
      this.portableImportPending_ = false;
      this.portableImportStatus_ = 'failed';
    }
  }

  protected onPortableImportWorkspaceChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLInputElement;
    const id = checkbox.dataset['workspaceId'];
    if (!id) {
      return;
    }
    const selected = new Set(this.portableImportSelectedWorkspaceIds_);
    checkbox.checked ? selected.add(id) : selected.delete(id);
    this.portableImportSelectedWorkspaceIds_ = [...selected];
  }

  protected canCommitPortableImport_(): boolean {
    if (this.portableImportPending_ || !this.portableImportPreview_?.token ||
        !this.portableImportPreview_.canImport ||
        this.portableImportSelectedWorkspaceIds_.length === 0) {
      return false;
    }
    const selected = new Set(this.portableImportSelectedWorkspaceIds_);
    const chosen = this.portableImportPreview_.workspaces?.filter(
        workspace => selected.has(workspace.id)) || [];
    return selected.size === this.portableImportSelectedWorkspaceIds_.length &&
        chosen.length === selected.size &&
        chosen.every(workspace => workspace.destination !== 'conflict');
  }

  protected async onPortableCommitClick_() {
    if (!this.canCommitPortableImport_()) {
      return;
    }
    this.portableImportPending_ = true;
    this.portableImportStatus_ = '';
    try {
      const result = await sendWithPromise<{status: string}>(
          'ahoiCommitPortableImport', this.portableImportPreview_!.token,
          this.portableImportSelectedWorkspaceIds_);
      this.portableImportStatus_ = result.status;
      this.portableImportPreview_ = null;
      this.portableImportSelectedWorkspaceIds_ = [];
      if (result.status === 'imported' || result.status === 'noChanges') {
        this.portableExportPreview_ = null;
        void this.refreshPortableExportOptions_();
      }
    } catch {
      this.portableImportStatus_ = 'commitFailed';
    } finally {
      this.portableImportPending_ = false;
    }
  }

  protected portableImportStatusText_(): string {
    const labels = this.portableExportOptions_?.labels;
    switch (this.portableImportStatus_) {
      case 'preview': return labels?.importReady || '';
      case 'cancelled': return labels?.cancelled || '';
      case 'failed': return labels?.importFailed || '';
      case 'targetUnavailable': return labels?.importTargetUnavailable || '';
      case 'imported': return labels?.imported || '';
      case 'noChanges': return labels?.noChanges || '';
      case 'conflict': return labels?.importChanged || '';
      case 'commitFailed': return labels?.importCommitFailed || '';
      default: return '';
    }
  }

  private applySyncControlsStatus_(status: SyncControlsStatusResponse) {
    this.syncControlsStatus_ = status;
    this.syncControlsActionFailed_ = status.action === 'blocked';
  }

  private async refreshSyncControlsStatus_() {
    try {
      this.applySyncControlsStatus_(
          await sendWithPromise<SyncControlsStatusResponse>(
              'ahoiGetSyncControlsStatus'));
    } catch {
      this.syncControlsStatus_ = null;
      this.syncControlsActionFailed_ = true;
    }
  }

  private async runSyncControlAction_(action: string, value?: boolean|string) {
    if (this.syncControlsActionPending_ || !this.syncControlsStatus_) {
      return;
    }
    this.syncControlsActionPending_ = true;
    this.syncControlsActionFailed_ = false;
    try {
      const status = value === undefined ?
          await sendWithPromise<SyncControlsStatusResponse>(
              'ahoiSyncControlAction', action) :
          await sendWithPromise<SyncControlsStatusResponse>(
              'ahoiSyncControlAction', action, value);
      this.applySyncControlsStatus_(status);
    } catch {
      await this.refreshSyncControlsStatus_();
      this.syncControlsActionFailed_ = true;
    } finally {
      this.syncControlsActionPending_ = false;
    }
  }

  protected onSyncNowClick_() { void this.runSyncControlAction_('syncNow'); }
  protected onRetrySyncKeyClick_() { void this.runSyncControlAction_('retryKey'); }
  protected onRetainSyncStoreClick_() {
    void this.runSyncControlAction_('retainLocalStore');
  }

  protected onExtensionSetupChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLInputElement;
    const enabled = checkbox.checked;
    checkbox.checked = this.syncControlsStatus_?.extensionSetupEnabled ?? false;
    void this.runSyncControlAction_('extensionSetup', enabled);
  }

  protected onExtensionSettingsChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLInputElement;
    const enabled = checkbox.checked;
    checkbox.checked = this.syncControlsStatus_?.extensionSettingsEnabled ?? false;
    void this.runSyncControlAction_('extensionSettings', enabled);
  }

  protected onExtensionRetryClick_(event: Event) {
    const id = (event.currentTarget as HTMLElement).dataset['extensionId'];
    if (id) {
      void this.runSyncControlAction_('retryExtension', id);
    }
  }

  protected onBookmarkSyncClick_() {
    if (this.syncControlsStatus_) {
      void this.runSyncControlAction_(
          'bookmarkSync', !this.syncControlsStatus_.bookmarkSyncEnabled);
    }
  }

  protected onAccountRecoveryUploadClick_() {
    void this.runSyncControlAction_('confirmAccount', true);
  }
  protected onAccountRecoveryWithoutUploadClick_() {
    void this.runSyncControlAction_('confirmAccount', false);
  }
  protected onZoneRecoveryClick_() { void this.runSyncControlAction_('recoverZone'); }

  private applyBrowserSettingsSyncStatus_(
      status: BrowserSettingsSyncStatusResponse) {
    this.browserSettingsSyncStatus_ = status;
    this.browserSettingsSyncActionFailed_ =
        status.action === 'blocked' || status.action === 'invalidRequest';
  }

  private async refreshBrowserSettingsSyncStatus_() {
    try {
      this.applyBrowserSettingsSyncStatus_(
          await sendWithPromise<BrowserSettingsSyncStatusResponse>(
              'ahoiGetBrowserSettingsSyncStatus'));
    } catch {
      this.browserSettingsSyncStatus_ = null;
      this.browserSettingsSyncActionFailed_ = true;
    }
  }

  protected async onBrowserSettingsSyncChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLInputElement;
    const enabled = checkbox.checked;
    checkbox.checked = this.browserSettingsSyncStatus_?.selection === 'all';
    checkbox.indeterminate =
        this.browserSettingsSyncStatus_?.selection === 'some';
    if (this.browserSettingsSyncActionPending_ ||
        !this.browserSettingsSyncStatus_?.canChange) {
      return;
    }
    this.browserSettingsSyncActionPending_ = true;
    this.browserSettingsSyncActionFailed_ = false;
    try {
      this.applyBrowserSettingsSyncStatus_(
          await sendWithPromise<BrowserSettingsSyncStatusResponse>(
              'ahoiSetBrowserSettingsSyncEnabled', enabled));
    } catch {
      await this.refreshBrowserSettingsSyncStatus_();
      this.browserSettingsSyncActionFailed_ = true;
    } finally {
      this.browserSettingsSyncActionPending_ = false;
    }
  }

  protected browserSettingsSyncStatusText_(): string {
    const status = this.browserSettingsSyncStatus_;
    if (!status) {
      return loadTimeData.getString(
          this.browserSettingsSyncActionFailed_ ?
              'ahoiBrowserSettingsSyncUnavailable' :
              'ahoiBrowserSettingsSyncLoading');
    }
    if (status.supportedCount === 0) {
      return loadTimeData.getString('ahoiBrowserSettingsSyncUnavailable');
    }
    return loadTimeData.getStringF(
        'ahoiBrowserSettingsSyncSelection', status.selectedCount,
        status.supportedCount);
  }

  private applyRemoteControlStatus_(status: RemoteControlStatusResponse) {
    this.remoteControlStatus_ = status;
    this.cloudKitAvailable_ = status.cloudKitAvailable;
  }

  private async refreshRemoteControlStatus_() {
    try {
      this.applyRemoteControlStatus_(
          await sendWithPromise<RemoteControlStatusResponse>(
              'ahoiGetRemoteControlStatus'));
    } catch {
      this.remoteControlStatus_ = null;
      this.cloudKitAvailable_ = false;
    }
  }

  protected async onRemoteControlEnabledChange_(event: CustomEvent<boolean>) {
    if (this.remoteControlActionPending_) {
      return;
    }
    this.remoteControlActionPending_ = true;
    try {
      this.applyRemoteControlStatus_(
          await sendWithPromise<RemoteControlStatusResponse>(
              'ahoiSetRemoteControlEnabled', event.detail));
    } catch {
      await this.refreshRemoteControlStatus_();
    } finally {
      this.remoteControlActionPending_ = false;
    }
  }

  protected onRemoteControlDeviceIdInput_(event: Event) {
    this.remoteControlDeviceId_ =
        (event.currentTarget as HTMLInputElement).value;
  }
  protected onRemoteControlPublicKeyInput_(event: Event) {
    this.remoteControlPublicKey_ =
        (event.currentTarget as HTMLInputElement).value;
  }

  protected canApproveRemoteControlDevice_(): boolean {
    return !!this.remoteControlStatus_?.canPair &&
        !this.remoteControlActionPending_ &&
        this.remoteControlDeviceId_.trim().length > 0 &&
        this.remoteControlPublicKey_.trim().length > 0;
  }

  protected async onRemoteControlApproveClick_() {
    if (!this.canApproveRemoteControlDevice_()) {
      return;
    }
    this.remoteControlActionPending_ = true;
    try {
      const status = await sendWithPromise<RemoteControlStatusResponse>(
          'ahoiApproveRemoteControlDevice', this.remoteControlDeviceId_.trim(),
          this.remoteControlPublicKey_.trim());
      this.applyRemoteControlStatus_(status);
      if (status.action === 'approved') {
        this.remoteControlDeviceId_ = '';
        this.remoteControlPublicKey_ = '';
      }
    } catch {
      await this.refreshRemoteControlStatus_();
    } finally {
      this.remoteControlActionPending_ = false;
    }
  }

  protected async onRemoteControlRevokeClick_(event: Event) {
    const deviceId = (event.currentTarget as HTMLElement).dataset['deviceId'];
    if (!deviceId || this.remoteControlActionPending_) {
      return;
    }
    this.remoteControlActionPending_ = true;
    try {
      this.applyRemoteControlStatus_(
          await sendWithPromise<RemoteControlStatusResponse>(
              'ahoiRevokeRemoteControlDevice', deviceId));
    } catch {
      await this.refreshRemoteControlStatus_();
    } finally {
      this.remoteControlActionPending_ = false;
    }
  }

  protected remoteControlPrerequisiteText_(): string {
    switch (this.remoteControlStatus_?.prerequisite) {
      case 'syncDisabled': return loadTimeData.getString('ahoiRemoteControlNeedsSync');
      case 'transportUnavailable': return loadTimeData.getString('ahoiRemoteControlNeedsCloudKit');
      case 'recoveryPending': return loadTimeData.getString('ahoiRemoteControlNeedsRecovery');
      case 'approvedDeviceRequired': return loadTimeData.getString('ahoiRemoteControlNeedsApproval');
      case 'ready':
        return loadTimeData.getString(
            this.remoteControlStatus_?.enabled ? 'ahoiRemoteControlActive' :
                                                'ahoiRemoteControlReady');
      default: return loadTimeData.getString('ahoiRemoteControlLoading');
    }
  }

  protected remoteControlActionText_(): string {
    switch (this.remoteControlStatus_?.action) {
      case 'approved': return loadTimeData.getString('ahoiRemoteControlApproved');
      case 'invalidApproval': return loadTimeData.getString('ahoiRemoteControlInvalidApproval');
      case 'revoked': return loadTimeData.getString('ahoiRemoteControlRevoked');
      case 'blocked': return this.remoteControlPrerequisiteText_();
      default: return '';
    }
  }

  protected shortRemoteControlDeviceId_(deviceId: string): string {
    return deviceId.slice(0, 8);
  }
}
