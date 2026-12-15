// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Template of <settings-ahoi-control> (split from ahoi_page.html.ts,
// source line budget).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiControlElement} from './ahoi_control.js';

export function getHtml(this: SettingsAhoiControlElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
    <settings-section page-title="$i18n{ahoiControlSection}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text secondary">
          $i18n{ahoiControlSectionSublabel}
        </div>
      </div>
      <settings-toggle-button id="ahoiControlEnabled" icon="settings20:router"
          no-set-pref
          .checked="${this.controlStatus_?.enabled ?? false}"
          label="$i18n{ahoiControlEnabled}"
          sub-label="$i18n{ahoiControlEnabledSublabel}"
          @change="${this.onControlEnabledChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiControlSilentInstall"
          icon="settings:install-desktop"
          no-set-pref
          .checked="${this.controlStatus_?.silentExtensionInstall ?? false}"
          ?disabled="${!this.controlStatus_?.enabled}"
          label="$i18n{ahoiControlSilentInstall}"
          sub-label="$i18n{ahoiControlSilentInstallSublabel}"
          @change="${this.onControlSilentInstallChange_}">
      </settings-toggle-button>
      <div class="list-frame indented-toggles">
        <div id="ahoiControlClients" class="cr-row hr" role="status"
            aria-live="polite">
          <div class="flex cr-padded-text">
            <span class="ahoi-control-dot"
                ?hidden="${!this.controlStatus_?.connectedClients}"></span>
            <span>${this.controlClientLabel_()}</span>
          </div>
          <cr-button id="ahoiControlDisconnect"
              ?hidden="${!this.controlStatus_?.connectedClients}"
              @click="${this.onControlDisconnectClick_}">
            $i18n{ahoiControlDisconnect}
          </cr-button>
        </div>
        <div class="cr-row hr">
          <div class="flex cr-padded-text">
            <div>$i18n{ahoiControlTokenTitle}</div>
            <div class="secondary">$i18n{ahoiControlTokenSublabel}</div>
          </div>
          <cr-button id="ahoiControlRotate"
              @click="${this.onControlRotateClick_}">
            $i18n{ahoiControlTokenRotate}
          </cr-button>
          <cr-button id="ahoiControlRevoke"
              @click="${this.onControlRevokeClick_}">
            $i18n{ahoiControlTokenRevoke}
          </cr-button>
        </div>
        <div id="ahoiControlTokenOnce" class="cr-row"
            ?hidden="${!this.controlTokenOnce_}">
          <div class="flex cr-padded-text">
            <code class="ahoi-control-token">${this.controlTokenOnce_ || ''}</code>
          </div>
          <cr-button id="ahoiControlCopyToken"
              @click="${this.onControlCopyTokenClick_}">
            $i18n{ahoiControlTokenCopy}
          </cr-button>
        </div>
        <div id="ahoiControlTokenError" class="cr-row"
            ?hidden="${!this.controlTokenError_}">
          <div class="flex cr-padded-text">${this.controlTokenError_}</div>
        </div>
        <div class="cr-row hr ahoi-control-scopes">
          <div class="cr-padded-text">$i18n{ahoiControlScopesTitle}</div>
          ${this.controlScopeItems_().map((item) => html`
            <label class="sync-control-option">
              <input type="checkbox" data-scope="${item.name}"
                  .checked="${item.allowed}"
                  ?disabled="${!this.controlStatus_?.enabled}"
                  @change="${this.onControlScopeChange_}">
              <span>${item.label}</span>
            </label>
          `)}
        </div>
        <div class="cr-row hr ahoi-control-audit">
          <div class="cr-padded-text">
            <div>$i18n{ahoiControlAuditTitle}</div>
            <div class="secondary ahoi-control-audit-path">
              ${this.controlStatus_?.auditPath || ''}
            </div>
          </div>
          <div class="ahoi-control-audit-rows" role="status" aria-live="polite">
            <div class="secondary"
                ?hidden="${(this.controlStatus_?.audit || []).length > 0}">
              $i18n{ahoiControlAuditEmpty}
            </div>
            ${(this.controlStatus_?.audit || []).map((item) => html`
              <div class="ahoi-control-audit-row">
                <span class="ahoi-control-audit-method">${item.method}</span>
                <span class="ahoi-control-audit-client">${item.client}</span>
                <span class="ahoi-control-audit-result">${item.result}</span>
              </div>
            `)}
          </div>
        </div>
      </div>
    </settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
