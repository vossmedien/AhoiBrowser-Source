// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The local browser control endpoint (ACP/1) of the Ahoi settings page as its
// own element: the switch, the one-time token, the scope grants, the client
// indicator and the audit view, driven by the ahoiGetControlStatus /
// ahoiSetControlEnabled / ahoiSetControlSilentInstall /
// ahoiRotateControlToken / ahoiSetControlScope /
// ahoiRevokeControlToken / ahoiDisconnectControlClients handler messages
// (split from ahoi_page.ts, source line budget).

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import '../controls/settings_toggle_button.js';
import '../settings_page/settings_section.js';

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './ahoi_page.css.js';
import type {ControlStatusResponse} from './ahoi_page_types.js';
import {getHtml} from './ahoi_control.html.js';

const SettingsAhoiControlElementBase = WebUiListenerMixinLit(CrLitElement);

export class SettingsAhoiControlElement extends SettingsAhoiControlElementBase {
  static get is() {
    return 'settings-ahoi-control';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      controlStatus_: {type: Object},
      controlTokenOnce_: {type: String},
      controlTokenError_: {type: String},
      controlActionPending_: {type: Boolean},
    };
  }

  protected accessor controlStatus_: ControlStatusResponse|null = null;
  // The plaintext token, present only in the response that minted it.
  protected accessor controlTokenOnce_: string = '';
  // Why that token is not in the keychain; the handler sends the text.
  protected accessor controlTokenError_: string = '';
  protected accessor controlActionPending_: boolean = false;

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener(
        'ahoi-control-status-changed',
        (status: ControlStatusResponse) => {
          this.applyControlStatus_(status);
        });
    void this.refreshControlStatus_();
  }

  protected controlClientLabel_(): string {
    const clients = this.controlStatus_?.connectedClients ?? 0;
    if (!this.controlStatus_?.enabled) {
      return loadTimeData.getString('ahoiControlIdle');
    }
    return loadTimeData.getStringF('ahoiControlClients', clients);
  }

  protected controlScopeItems_():
      Array<{name: string, label: string, allowed: boolean}> {
    const granted = this.controlStatus_?.scopes ?? [];
    // The scope names are the published contract vocabulary
    // (schemas/control-tools.json, docs/CONTROL.md); showing them verbatim
    // keeps the page and the tool reference from drifting apart.
    return ['read_structure', 'read_content', 'page_script', 'control', 'manage',
            'admin', 'read_private'].map(
        name => ({name, label: name, allowed: granted.includes(name)}));
  }

  private applyControlStatus_(status: ControlStatusResponse) {
    this.controlStatus_ = status;
    if (status.token) {
      this.controlTokenOnce_ = status.token;
      this.controlTokenError_ = '';
    }
    if (status.error) {
      this.controlTokenError_ = status.error;
    }
    if (!status.enabled) {
      this.controlTokenOnce_ = '';
      this.controlTokenError_ = '';
    }
  }

  private async refreshControlStatus_() {
    try {
      this.applyControlStatus_(
          await sendWithPromise<ControlStatusResponse>('ahoiGetControlStatus'));
    } catch {
      this.controlStatus_ = null;
    }
  }

  protected async onControlEnabledChange_(event: CustomEvent<boolean>) {
    const enabled = event.detail;
    this.controlActionPending_ = true;
    try {
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiSetControlEnabled', enabled));
    } catch {
      // A rejected switch must not look enabled; re-read the host state.
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlSilentInstallChange_(event: CustomEvent<boolean>) {
    const allowed = event.detail;
    this.controlActionPending_ = true;
    try {
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiSetControlSilentInstall', allowed));
    } catch {
      // A rejected opt-in must not look granted; re-read the host state.
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlRotateClick_() {
    this.controlActionPending_ = true;
    try {
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiRotateControlToken'));
    } catch {
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlRevokeClick_() {
    this.controlActionPending_ = true;
    try {
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiRevokeControlToken'));
    } catch {
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlDisconnectClick_() {
    this.controlActionPending_ = true;
    try {
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiDisconnectControlClients'));
    } catch {
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlScopeChange_(event: Event) {
    const input = event.target as HTMLInputElement;
    const scope = input.dataset['scope'] ?? '';
    const allowed = input.checked;
    this.controlActionPending_ = true;
    try {
      // `empty` keeps the previous grant: a token without scopes cannot be
      // used, so the host refuses to store one and the switch snaps back.
      this.applyControlStatus_(await sendWithPromise<ControlStatusResponse>(
          'ahoiSetControlScope', scope, allowed));
    } catch {
      await this.refreshControlStatus_();
    } finally {
      this.controlActionPending_ = false;
    }
  }

  protected async onControlCopyTokenClick_() {
    if (!this.controlTokenOnce_) {
      return;
    }
    try {
      await navigator.clipboard.writeText(this.controlTokenOnce_);
    } catch {
      // Clipboard access can be denied; the token stays visible so the user
      // can still select it by hand.
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-control': SettingsAhoiControlElement;
  }
}

customElements.define(SettingsAhoiControlElement.is, SettingsAhoiControlElement);
