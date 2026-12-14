// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The bundled uBlock Origin of the Ahoi settings page (V2) as its own
// element: whether the profile's built-in copy is active, the error of a
// rejected or missing app-bundle package, and "uBlock Origin
// wiederherstellen" after the user removed it. Driven by the
// ahoiGetUboStatus / ahoiRestoreUbo handler messages; the handler sends the
// texts.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import '../settings_page/settings_section.js';

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './ahoi_page.css.js';
import type {UboStatusResponse} from './ahoi_page_types.js';
import {getHtml} from './ahoi_ubo.html.js';

const SettingsAhoiUboElementBase = WebUiListenerMixinLit(CrLitElement);

export class SettingsAhoiUboElement extends SettingsAhoiUboElementBase {
  static get is() {
    return 'settings-ahoi-ubo';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      uboStatus_: {type: Object},
      uboRestorePending_: {type: Boolean},
    };
  }

  protected accessor uboStatus_: UboStatusResponse|null = null;
  protected accessor uboRestorePending_: boolean = false;

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener(
        'ahoi-ubo-changed',
        (status: UboStatusResponse) => this.uboStatus_ = status);
    sendWithPromise<UboStatusResponse>('ahoiGetUboStatus')
        .then(status => this.uboStatus_ = status, () => this.uboStatus_ = null);
  }

  protected async onUboRestoreClick_() {
    this.uboRestorePending_ = true;
    try {
      this.uboStatus_ =
          await sendWithPromise<UboStatusResponse>('ahoiRestoreUbo');
    } catch {
      // The next ahoi-ubo-changed shows the real state.
    } finally {
      this.uboRestorePending_ = false;
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-ubo': SettingsAhoiUboElement;
  }
}

customElements.define(SettingsAhoiUboElement.is, SettingsAhoiUboElement);
