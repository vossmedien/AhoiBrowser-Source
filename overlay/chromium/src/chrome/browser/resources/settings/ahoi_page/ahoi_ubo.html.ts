// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Template of <settings-ahoi-ubo> (V2, bundled uBlock Origin).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiUboElement} from './ahoi_ubo.js';

export function getHtml(this: SettingsAhoiUboElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
    <settings-section page-title="${this.uboStatus_?.labels.title || ''}"
        ?hidden="${!this.uboStatus_?.available}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text secondary">
          ${this.uboStatus_?.labels.description || ''}
        </div>
      </div>
      <div id="ahoiUboState" class="cr-row" role="status" aria-live="polite">
        <div class="flex cr-padded-text">
          <div class="${this.uboStatus_?.isError ? 'ubo-error' : ''}">
            ${this.uboStatus_?.stateText || ''}
          </div>
          ${this.uboStatus_?.liteInstalled ? html`
            <div class="secondary">${this.uboStatus_.labels.lite}</div>` : ''}
        </div>
        <cr-button id="ahoiUboRestore" class="action-button"
            ?hidden="${!this.uboStatus_?.canRestore}"
            ?disabled="${this.uboRestorePending_}"
            @click="${this.onUboRestoreClick_}">
          ${this.uboStatus_?.labels.restore || ''}
        </cr-button>
      </div>
    </settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
