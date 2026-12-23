// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';
import type {SettingsAhoiPageElement} from './ahoi_page.js';
import {getHtml as getPortableWorkspaceHtml} from './ahoi_page_portability.html.js';

export function getHtml(this: SettingsAhoiPageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<cr-view-manager id="viewManager" class="cr-centered-card-container">
  <div slot="view" id="parent" route-path="${this.routes_.AHOI.path}">
    <settings-section page-title="$i18n{ahoiPageTitle}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text">
          <div>$i18n{ahoiAppearanceSection}</div>
          <div class="secondary">$i18n{ahoiAppearanceSectionSublabel}</div>
        </div>
      </div>
<if expr="not is_chromeos">
      <div id="ahoiAccentPickerRow" class="ahoi-choice-row cr-row hr"
          style="align-items: start; flex-direction: column;
              padding-bottom: 16px; padding-top: 12px;">
        <div style="align-items: center; display: flex;">
          <cr-icon class="ahoi-row-icon" icon="settings:palette"></cr-icon>
          <div class="cr-padded-text">
            <div>$i18n{ahoiGlobalPrimaryColor}</div>
            <div class="secondary">$i18n{ahoiGlobalPrimaryColorSublabel}</div>
          </div>
        </div>
        <cr-theme-color-picker columns="6"
            style="margin-top: 12px; width: 100%;">
        </cr-theme-color-picker>
      </div>
</if>
      <div class="ahoi-choice-row cr-row hr">
        <cr-icon class="ahoi-row-icon" icon="settings20:dashboard"></cr-icon>
        <div class="flex cr-padded-text">
          <div>$i18n{ahoiSidebarDensity}</div>
          <div class="secondary">$i18n{ahoiSidebarDensitySublabel}</div>
        </div>
        <settings-dropdown-menu id="ahoiSidebarDensity"
            label="$i18n{ahoiSidebarDensity}"
            pref-key="ahoi.appearance.sidebar_density"
            .menuOptions="${this.sidebarDensityOptions_}">
        </settings-dropdown-menu>
      </div>
      <div class="cr-row continuation">
        <cr-button id="ahoiSidebarDensityReset" style="min-height: 32px;"
            ?disabled="${!this.sidebarDensityPref_ ||
                this.sidebarDensityPref_.enforcement ===
                    chrome.settingsPrivate.Enforcement.ENFORCED}"
            @click="${this.onResetSidebarDensityClick_}">
          $i18n{ahoiSidebarDensityReset}
        </cr-button>
        <span class="secondary cr-padded-text" role="status" aria-live="polite">
          ${this.sidebarDensityResetStatus_}
        </span>
      </div>
      <settings-toggle-button id="ahoiGlassEnabled"
          icon="settings20:background-replace"
          pref-key="ahoi.appearance.glass_enabled"
          label="$i18n{ahoiGlassEnabled}"
          sub-label="$i18n{ahoiGlassEnabledSublabel}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiSidebarPageTintEnabled"
          icon="settings20:web"
          pref-key="ahoi.appearance.sidebar_page_tint_enabled"
          label="$i18n{ahoiSidebarPageTintEnabled}"
          sub-label="$i18n{ahoiSidebarPageTintEnabledSublabel}">
      </settings-toggle-button>
      <div id="ahoiBackgroundMotionRow" class="ahoi-choice-row cr-row hr"
          ?hidden="${!this.backgroundMotion_}">
        <cr-icon class="ahoi-row-icon" icon="settings:ahoi-sail"></cr-icon>
        <div class="flex cr-padded-text">
          <div>${this.backgroundMotion_?.label || ''}</div>
          <div class="secondary">${this.backgroundMotionHelp_()}</div>
        </div>
        <select id="ahoiBackgroundMotion" class="md-select"
            aria-label="${this.backgroundMotion_?.label || ''}"
            ?disabled="${!this.backgroundMotion_?.canChange}"
            @change="${this.onBackgroundMotionChange_}">
          ${(this.backgroundMotion_?.levels || []).map(item => html`
          <option value="${item.value}"
              ?selected="${item.value === this.backgroundMotion_?.value}">
            ${item.label}
          </option>`)}
        </select>
      </div>
    </settings-section>

    <settings-section page-title="$i18n{ahoiFloatingNavigation}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text secondary">
          $i18n{ahoiFloatingNavigationSublabel}
        </div>
      </div>
      <div class="list-frame indented-toggles">
        <settings-toggle-button id="ahoiNavigationAutoHide"
            icon="settings:web-asset"
            pref-key="ahoi.navigation.floating_auto_hide_enabled"
            label="$i18n{ahoiNavigationAutoHide}">
        </settings-toggle-button>
        <settings-toggle-button id="ahoiNavigationRevealNotch"
            icon="settings20:lightbulb-2"
            ?hidden="${!this.floatingNavigationAutoHideEnabledPref_?.value}"
            pref-key="ahoi.navigation.floating_reveal_notch_enabled"
            label="$i18n{ahoiNavigationRevealNotch}">
        </settings-toggle-button>
        <div class="ahoi-choice-row cr-row continuation"
            ?hidden="${!this.floatingNavigationAutoHideEnabledPref_?.value}">
          <cr-icon class="ahoi-row-icon" icon="settings20:timer"></cr-icon>
          <div class="flex cr-padded-text" aria-hidden="true">
            $i18n{ahoiNavigationAutoHideDelay}
          </div>
          <settings-dropdown-menu id="ahoiNavigationAutoHideDelay"
              label="$i18n{ahoiNavigationAutoHideDelay}"
              pref-key="ahoi.navigation.floating_auto_hide_delay_ms"
              .menuOptions="${this.floatingNavigationDelayOptions_}">
          </settings-dropdown-menu>
        </div>
      </div>

      <cr-link-row id="ahoiAutoPictureInPictureSettings" class="hr"
          start-icon="settings:picture-in-picture"
          label="$i18n{ahoiAutoPictureInPictureSettings}"
          sub-label="$i18n{ahoiAutoPictureInPictureSublabel}"
          @click="${this.onAutoPictureInPictureClick_}">
      </cr-link-row>

      <details id="ahoiPractice" class="ahoi-disclosure hr"
          ?open="${this.inSearchMode}">
        <summary>
          <cr-icon class="ahoi-row-icon" icon="settings20:lightbulb-tips"></cr-icon>
          <span class="flex">$i18n{ahoiPracticeTitle}</span>
          <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
        </summary>
        <p class="secondary">$i18n{ahoiPracticeSublabel}</p>
        <div id="ahoiPracticeSteps">
          <label class="sync-control-option">
            <input type="checkbox"><span>$i18n{ahoiPracticeWorkspace}</span>
          </label>
          <label class="sync-control-option">
            <input type="checkbox"><span>$i18n{ahoiPracticeFolder}</span>
          </label>
          <label class="sync-control-option">
            <input type="checkbox"><span>$i18n{ahoiPracticeTabs}</span>
          </label>
          <label class="sync-control-option">
            <input type="checkbox"><span>$i18n{ahoiPracticeReturn}</span>
          </label>
        </div>
        <cr-button id="ahoiPracticeReset" @click="${this.onResetPracticeClick_}">
          $i18n{ahoiPracticeReset}
        </cr-button>
      </details>
    </settings-section>

    <settings-section page-title="$i18n{ahoiCommandBarSection}">
      <!-- Opt-in (default off, privacy_defaults.cc). The browser never asks
           the engine from a private window. -->
      <settings-toggle-button id="ahoiCommandBarWebSuggestions"
          icon="settings:search"
          pref-key="search.suggest_enabled"
          label="$i18n{ahoiCommandBarWebSuggestions}"
          sub-label="$i18n{ahoiCommandBarWebSuggestionsSublabel}">
      </settings-toggle-button>
    </settings-section>

    <settings-ahoi-site-groups .inSearchMode="${this.inSearchMode}">
    </settings-ahoi-site-groups>

    <settings-ahoi-link-routing .inSearchMode="${this.inSearchMode}">
    </settings-ahoi-link-routing>

    <settings-ahoi-shortcuts .inSearchMode="${this.inSearchMode}">
    </settings-ahoi-shortcuts>

    <settings-section page-title="$i18n{ahoiSyncSection}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text secondary">
          $i18n{ahoiSyncSectionSublabel}
        </div>
      </div>
      <div id="ahoiCloudKitProvider" class="sync-explanation cr-row"
          ?hidden="${!this.cloudKitAvailable_}">
        <cr-icon class="ahoi-row-icon" icon="settings:cloud-filled"></cr-icon>
        <div class="flex cr-padded-text">
          <div>$i18n{ahoiSyncProviderTitle}</div>
          <div class="secondary">$i18n{ahoiSyncProviderSublabel}</div>
        </div>
      </div>
      <div id="ahoiCloudKitUnavailableStatus"
          class="sync-explanation cr-row" role="status" aria-live="polite"
          ?hidden="${this.remoteControlStatus_ === null || this.cloudKitAvailable_}">
        <cr-icon class="ahoi-row-icon" icon="settings:sync-problem"></cr-icon>
        <div class="flex cr-padded-text">
          <div>$i18n{ahoiCloudKitUnavailableTitle}</div>
          <div class="secondary">$i18n{ahoiCloudKitUnavailableSublabel}</div>
        </div>
      </div>
      <settings-toggle-button id="ahoiSyncEnabled" icon="cr:sync"
          pref-key="ahoi.sync.enabled"
          label="$i18n{ahoiSyncEnabled}"
          sub-label="$i18n{ahoiSyncEnabledSublabel}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiLivePreview" class="hr"
          icon="settings:devices"
          pref-key="ahoi.live_preview.enabled"
          ?disabled="${!this.syncEnabledPref_?.value}"
          label="${this.syncControlsStatus_?.labels.livePreview || ''}"
          sub-label="${this.syncControlsStatus_?.labels.livePreviewHint || ''}">
      </settings-toggle-button>
      <details id="ahoiSyncDetails" class="ahoi-disclosure hr"
          ?open="${this.inSearchMode}">
        <summary>
          <cr-icon class="ahoi-row-icon" icon="settings20:sync-saved-locally"></cr-icon>
          <span class="flex">${this.syncControlsStatus_?.labels.details ||
              loadTimeData.getString('advancedPageTitle')}</span>
          <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
        </summary>
      <div class="list-frame">
        <section id="ahoiSyncControls" class="sync-control-card"
            aria-label="$i18n{ahoiSyncSection}"
            aria-busy="${this.syncControlsActionPending_}">
          <div class="sync-control-status" role="status" aria-live="polite">
            ${this.syncControlsStatus_?.statusLabel ||
                loadTimeData.getString('ahoiBrowserSettingsSyncLoading')}
          </div>
          <div class="sync-control-actions">
            <cr-button id="ahoiSyncNow"
                ?disabled="${!this.syncControlsStatus_?.canSyncNow ||
                    this.syncControlsActionPending_}"
                @click="${this.onSyncNowClick_}">
              ${this.syncControlsStatus_?.labels.syncNow || ''}
            </cr-button>
            <cr-button id="ahoiRetrySyncKey"
                ?hidden="${!this.syncControlsStatus_?.keySetupIssue}"
                ?disabled="${!this.syncControlsStatus_?.canRetryKey ||
                    this.syncControlsActionPending_}"
                @click="${this.onRetrySyncKeyClick_}">
              ${this.syncControlsStatus_?.labels.retryKey || ''}
            </cr-button>
            <cr-button id="ahoiRetainSyncStore"
                ?hidden="${!this.syncControlsStatus_?.canRetainLocalStore}"
                ?disabled="${this.syncControlsActionPending_}"
                @click="${this.onRetainSyncStoreClick_}">
              ${this.syncControlsStatus_?.labels.retainLocalStore || ''}
            </cr-button>
          </div>
          <div class="secondary"
              ?hidden="${!this.syncControlsStatus_?.canRetainLocalStore}">
            ${this.syncControlsStatus_?.labels.retainLocalStoreHint || ''}
          </div>
          <div class="sync-control-options">
            <div class="sync-control-heading">
              ${this.syncControlsStatus_?.labels.bookmarks || ''}
            </div>
            <div id="ahoiBookmarkConsentHint" class="secondary">
              ${this.syncControlsStatus_?.bookmarkSyncEnabled ?
                  this.syncControlsStatus_?.labels.bookmarkStopHint :
                  this.syncControlsStatus_?.labels.bookmarkConsentHint}
            </div>
            <div class="sync-control-actions">
              <cr-button id="ahoiBookmarkSyncConsent"
                  ?disabled="${!this.syncControlsStatus_?.canChangeBookmarkConsent ||
                      this.syncControlsActionPending_}"
                  aria-describedby="ahoiBookmarkConsentHint"
                  @click="${this.onBookmarkSyncClick_}">
                ${this.syncControlsStatus_?.bookmarkSyncEnabled ?
                    this.syncControlsStatus_?.labels.stopBookmarks :
                    this.syncControlsStatus_?.labels.approveBookmarks}
              </cr-button>
            </div>
            <div class="secondary" role="status" aria-live="polite"
                ?hidden="${!this.syncControlsStatus_?.bookmarkIssueLabel}">
              ${this.syncControlsStatus_?.bookmarkIssueLabel || ''}
            </div>
          </div>
          <div class="sync-control-options">
            <div class="sync-control-heading">
              ${this.syncControlsStatus_?.labels.extensions || ''}
            </div>
            <label class="sync-control-option">
              <input id="ahoiExtensionSetupSync" type="checkbox"
                  .checked="${this.syncControlsStatus_?.extensionSetupEnabled ?? false}"
                  ?disabled="${!this.syncControlsStatus_?.canChangeExtensionConsent ||
                      this.syncControlsActionPending_}"
                  @change="${this.onExtensionSetupChange_}">
              <span>${this.syncControlsStatus_?.labels.extensionSetup || ''}</span>
            </label>
            <label class="sync-control-option">
              <input id="ahoiExtensionSettingsSync" type="checkbox"
                  .checked="${this.syncControlsStatus_?.extensionSettingsEnabled ?? false}"
                  ?disabled="${!this.syncControlsStatus_?.canChangeExtensionConsent ||
                      this.syncControlsActionPending_}"
                  @change="${this.onExtensionSettingsChange_}">
              <span>
                ${this.syncControlsStatus_?.labels.extensionSettings || ''}
                <span class="secondary">
                  ${this.syncControlsStatus_?.labels.extensionSettingsHint || ''}
                </span>
              </span>
            </label>
            ${this.syncControlsStatus_?.extensionResults.map(item => html`
              <div class="sync-extension-result">
                <span title="${item.id}">${item.id.slice(0, 8)} · ${item.status}</span>
                <cr-button data-extension-id="${item.id}"
                    ?hidden="${!item.canRetry}"
                    ?disabled="${this.syncControlsActionPending_}"
                    @click="${this.onExtensionRetryClick_}">
                  ${item.needsConfirmation ?
                      this.syncControlsStatus_?.labels.reviewExtension :
                      this.syncControlsStatus_?.labels.retryExtension}
                </cr-button>
              </div>`)}
          </div>
          <div class="sync-recovery-card"
              ?hidden="${!this.syncControlsStatus_?.accountTransitionPending &&
                  !this.syncControlsStatus_?.zoneRecoveryPending}">
            <div class="sync-control-heading">
              ${this.syncControlsStatus_?.labels.recovery || ''}
            </div>
            <div class="secondary"
                ?hidden="${!this.syncControlsStatus_?.accountTransitionPending}">
              ${this.syncControlsStatus_?.labels.accountRecoveryHint || ''}
            </div>
            <div class="sync-control-actions">
              <cr-button ?hidden="${!this.syncControlsStatus_?.accountTransitionPending}"
                  ?disabled="${this.syncControlsActionPending_}"
                  @click="${this.onAccountRecoveryUploadClick_}">
                ${this.syncControlsStatus_?.labels.uploadLocal || ''}
              </cr-button>
              <cr-button ?hidden="${!this.syncControlsStatus_?.accountTransitionPending}"
                  ?disabled="${this.syncControlsActionPending_}"
                  @click="${this.onAccountRecoveryWithoutUploadClick_}">
                ${this.syncControlsStatus_?.labels.withoutUpload || ''}
              </cr-button>
              <cr-button ?hidden="${!this.syncControlsStatus_?.zoneRecoveryPending}"
                  ?disabled="${this.syncControlsActionPending_}"
                  @click="${this.onZoneRecoveryClick_}">
                ${this.syncControlsStatus_?.labels.recoverZone || ''}
              </cr-button>
            </div>
          </div>
          <div class="secondary" role="status" aria-live="polite"
              ?hidden="${!this.syncControlsActionFailed_}">
            $i18n{ahoiBrowserSettingsSyncFailed}
          </div>
        </section>
        <section id="ahoiBrowserSettingsSyncSection"
            class="browser-settings-sync-card"
            aria-labelledby="ahoiBrowserSettingsSyncTitle"
            aria-busy="${this.browserSettingsSyncActionPending_}">
          <label class="browser-settings-sync-option">
            <input id="ahoiBrowserSettingsSyncEnabled" type="checkbox"
                .checked="${this.browserSettingsSyncStatus_?.selection === 'all'}"
                .indeterminate="${this.browserSettingsSyncStatus_?.selection === 'some'}"
                ?disabled="${!this.browserSettingsSyncStatus_?.canChange ||
                    this.browserSettingsSyncActionPending_}"
                aria-labelledby="ahoiBrowserSettingsSyncTitle"
                aria-describedby="ahoiBrowserSettingsSyncDescription ahoiBrowserSettingsSyncStatus"
                @change="${this.onBrowserSettingsSyncChange_}">
            <span class="browser-settings-sync-copy">
              <span id="ahoiBrowserSettingsSyncTitle"
                  class="browser-settings-sync-title">
                $i18n{ahoiBrowserSettingsSync}
              </span>
              <span id="ahoiBrowserSettingsSyncDescription" class="secondary">
                $i18n{ahoiBrowserSettingsSyncDescription}
              </span>
            </span>
          </label>
          <div id="ahoiBrowserSettingsSyncStatus"
              class="browser-settings-sync-status secondary"
              role="status" aria-live="polite">
            ${this.browserSettingsSyncStatusText_()}
            <div ?hidden="${!this.browserSettingsSyncActionFailed_}">
              $i18n{ahoiBrowserSettingsSyncFailed}
            </div>
            <div ?hidden="${!this.browserSettingsSyncStatus_ ||
                this.browserSettingsSyncStatus_.syncEnabled ||
                this.browserSettingsSyncStatus_.selectedCount === 0}">
              $i18n{ahoiBrowserSettingsSyncPaused}
            </div>
          </div>
        </section>
        <settings-toggle-button id="ahoiRemoteControlEnabled"
            icon="settings:devices"
            no-set-pref
            ?disabled="${!this.remoteControlStatus_?.canEnable ||
                this.remoteControlActionPending_}"
            pref-key="ahoi.sync.remote_control.enabled"
            .checked="${this.remoteControlStatus_?.enabled ?? false}"
            label="$i18n{ahoiRemoteControlEnabled}"
            sub-label="${this.remoteControlPrerequisiteText_()}"
            @change="${this.onRemoteControlEnabledChange_}">
        </settings-toggle-button>
        <section id="ahoiRemoteControlPairing" class="remote-pairing-card"
            aria-labelledby="ahoiRemoteControlPairingTitle">
          <div id="ahoiRemoteControlPairingTitle" class="pairing-title">
            $i18n{ahoiRemoteControlPairingTitle}
          </div>
          <div class="secondary">
            $i18n{ahoiRemoteControlPairingSublabel}
          </div>
          <div class="pairing-inputs">
            <cr-input id="ahoiRemoteControlDeviceId"
                label="$i18n{ahoiRemoteControlDeviceId}"
                .value="${this.remoteControlDeviceId_}"
                ?disabled="${!this.remoteControlStatus_?.canPair ||
                    this.remoteControlActionPending_}"
                @input="${this.onRemoteControlDeviceIdInput_}">
            </cr-input>
            <cr-input id="ahoiRemoteControlPublicKey"
                label="$i18n{ahoiRemoteControlPublicKey}"
                .value="${this.remoteControlPublicKey_}"
                ?disabled="${!this.remoteControlStatus_?.canPair ||
                    this.remoteControlActionPending_}"
                @input="${this.onRemoteControlPublicKeyInput_}">
            </cr-input>
          </div>
          <cr-button id="ahoiRemoteControlApprove" class="action-button"
              ?disabled="${!this.canApproveRemoteControlDevice_()}"
              @click="${this.onRemoteControlApproveClick_}">
            $i18n{ahoiRemoteControlApprove}
          </cr-button>
          <div class="pairing-status" role="status" aria-live="polite">
            ${this.remoteControlActionText_() ||
                this.remoteControlPrerequisiteText_()}
          </div>
          ${this.remoteControlStatus_?.approvedDeviceIds.length ? html`
            <div id="ahoiRemoteControlApprovedDevices" class="approved-devices"
                role="list" aria-label="$i18n{ahoiRemoteControlApprovedDevices}">
              ${this.remoteControlStatus_.approvedDeviceIds.map(item =>
                  html`<div class="approved-device-row" role="listitem">
                    <span title="${item}">
                      ${this.shortRemoteControlDeviceId_(item)}
                    </span>
                    <cr-button data-device-id="${item}"
                        ?disabled="${this.remoteControlActionPending_}"
                        @click="${this.onRemoteControlRevokeClick_}">
                      $i18n{ahoiRemoteControlRevoke}
                    </cr-button>
                  </div>`)}
            </div>
          ` : ''}
        </section>
        <div class="ahoi-choice-row cr-row continuation">
          <cr-icon class="ahoi-row-icon" icon="cr:history"></cr-icon>
          <div class="flex cr-padded-text" aria-hidden="true">
            <div>$i18n{ahoiHistoryRetention}</div>
            <div class="secondary">$i18n{ahoiHistoryRetentionSublabel}</div>
          </div>
          <settings-dropdown-menu id="ahoiHistoryRetention"
              ?disabled="${!this.syncEnabledPref_?.value}"
              label="$i18n{ahoiHistoryRetention}"
              pref-key="ahoi.sync.history_retention_days"
              .menuOptions="${this.historyRetentionOptions_}">
          </settings-dropdown-menu>
        </div>
      </div>
      </details>
    </settings-section>

    <!-- #109 direction A: the rarely changed sections wait behind one
         disclosure; settings search opens it to show its matches. -->
    <details id="ahoiAdvanced" class="ahoi-disclosure ahoi-advanced"
        ?open="${this.inSearchMode}">
      <summary>
        <cr-icon class="ahoi-row-icon" icon="settings:build"></cr-icon>
        <span class="flex">$i18n{advancedPageTitle}</span>
        <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
      </summary>
    ${getPortableWorkspaceHtml.call(this)}

    <settings-ahoi-ubo></settings-ahoi-ubo>

    <settings-ahoi-control></settings-ahoi-control>

    <settings-section page-title="$i18n{ahoiDeveloperSection}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text secondary">
          $i18n{ahoiDeveloperSectionSublabel}
        </div>
      </div>
      <settings-toggle-button id="ahoiDeveloperToolkitEnabled"
          icon="settings:build"
          pref-key="ahoi.developer_toolkit.enabled"
          label="$i18n{ahoiDeveloperToolkit}"
          sub-label="$i18n{ahoiDeveloperToolkitSublabel}"
          @change="${this.onAhoiDeveloperToolkitEnabledChange_}">
      </settings-toggle-button>
      <div class="list-frame indented-toggles">
        <settings-toggle-button id="ahoiDeveloperToolbarCookies"
            icon="settings20:filter-list"
            ?disabled="${!this.developerToolkitEnabledPref_?.value}"
            pref-key="ahoi.developer_toolbar.show_cookie_button"
            label="$i18n{ahoiDeveloperToolbarCookies}">
        </settings-toggle-button>
        <settings-toggle-button id="ahoiDeveloperToolbarCache"
            icon="settings20:auto-delete"
            ?disabled="${!this.developerToolkitEnabledPref_?.value}"
            pref-key="ahoi.developer_toolbar.show_cache_button"
            label="$i18n{ahoiDeveloperToolbarCache}">
        </settings-toggle-button>
        <settings-toggle-button id="ahoiDeveloperToolbarHelpers"
            icon="settings20:checklist"
            ?disabled="${!this.developerToolkitEnabledPref_?.value}"
            pref-key="ahoi.developer_toolbar.show_toolkit_button"
            label="$i18n{ahoiDeveloperToolbarHelpers}">
        </settings-toggle-button>
      </div>
    </settings-section>
    </details>
  </div>
</cr-view-manager>
<!--_html_template_end_-->`;
  // clang-format on
}
