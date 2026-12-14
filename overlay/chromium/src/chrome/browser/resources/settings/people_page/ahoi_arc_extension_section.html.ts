// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiArcExtensionSectionElement} from './ahoi_arc_extension_section.js';

export function getHtml(this: SettingsAhoiArcExtensionSectionElement) {
  return html`<!--_html_template_start_-->
    <section aria-labelledby="extensionHeading">
      <details open>
        <summary id="extensionHeading">
          ${this.text_('Erweiterungen aus Arc', 'Extensions from Arc')}
          (${this.entries_.length})
        </summary>
        <p class="secondary">
          ${this.text_(
              'Erweiterungen werden in dieses Ahoi-Profil neu installiert. Einstellungen, ' +
                  'Anmeldungen und Berechtigungen aus Arc werden nicht übernommen.',
              'Extensions are installed afresh in this Ahoi profile. Arc settings, logins and ' +
                  'permissions are not transferred.')}
        </p>
        <div class="entries">
          ${this.entries_.map(entry => html`
            <div class="entry">
              <cr-checkbox data-id="${entry.id}"
                  .checked="${this.selected_.includes(entry.id)}"
                  ?disabled="${!this.canSelect_(entry)}"
                  @change="${this.onSelectionChange_}">
                <div class="name">${entry.name}</div>
                <div class="secondary">
                  ${this.entryStatus_(entry)} · ${entry.version} ·
                  ${entry.profiles.join(', ')}
                </div>
              </cr-checkbox>
              <details class="identity">
                <summary>${this.text_('Erweiterungs-ID', 'Extension ID')}</summary>
                <code>${entry.id}</code>
              </details>
            </div>
          `)}
        </div>
        <div class="actions">
          <cr-button id="installSelected" class="action-button"
              ?disabled="${!this.canInstall_()}"
              @click="${this.onInstallSelectedClick_}">
            ${this.text_('Auswahl installieren', 'Install selection')}
          </cr-button>
          <cr-button id="refreshExtensions"
              ?disabled="${this.busy_ || this.disabled}"
              @click="${this.onRefreshExtensionsClick_}">
            ${this.text_('Aktualisieren', 'Refresh')}
          </cr-button>
          ${this.busy_ ? html`
            <cr-button id="cancelExtensions" @click="${this.onCancelClick_}">
              ${this.text_('Abbrechen', 'Cancel')}
            </cr-button>
          ` : ''}
        </div>
      </details>
      <div class="status" role="status" aria-live="polite">
        ${this.statusText_()}
      </div>
      <div class="classic">
        <div class="name">uBlock Origin Classic</div>
        <p class="secondary">
          ${this.text_(
              'Ahoi unterstützt Classic standardmäßig. Du installierst es ' +
                  'bewusst aus dem Official GitHub release. Lite ist eine ' +
                  'andere Erweiterung und bleibt erhalten.',
              'Ahoi supports Classic by default. You deliberately install it ' +
                  'from the Official GitHub release. Lite is a different ' +
                  'extension and is retained.')}
        </p>
        <cr-button id="installClassic"
            ?disabled="${this.busy_ || this.disabled || !this.classicAvailable_}"
            @click="${this.onClassicClick_}">
          ${this.text_('Classic-Installation öffnen…', 'Open Classic installation…')}
        </cr-button>
      </div>
    </section>
  <!--_html_template_end_-->`;
}
