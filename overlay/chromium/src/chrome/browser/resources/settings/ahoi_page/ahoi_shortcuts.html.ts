// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Template of <settings-ahoi-shortcuts> (split from ahoi_page.html.ts,
// source line budget).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiShortcutsElement} from './ahoi_shortcuts.js';

export function getHtml(this: SettingsAhoiShortcutsElement) {
  // clang-format off
  return html`
    <settings-section ?hidden="${!this.shortcuts_}"
        page-title="${this.shortcuts_?.labels.title || ''}">
      <details id="ahoiShortcutsDetails" class="ahoi-disclosure first"
          ?open="${this.inSearchMode}">
        <summary>
          <cr-icon class="ahoi-row-icon" icon="settings20:keyboard-lock"></cr-icon>
          <span class="flex">
            <span id="ahoiShortcutsTitle">${this.shortcuts_?.labels.change || ''}</span>
            <span class="secondary disclosure-description">
              ${this.shortcuts_?.labels.description || ''}
            </span>
          </span>
          <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
        </summary>
      <section id="ahoiShortcuts" class="shortcut-card"
          aria-labelledby="ahoiShortcutsTitle"
          aria-busy="${this.shortcutPending_}">
        <input id="ahoiShortcutSearch" class="shortcut-search" type="search"
            placeholder="${this.shortcuts_?.labels.search || ''}"
            aria-label="${this.shortcuts_?.labels.search || ''}"
            .value="${this.shortcutQuery_}"
            spellcheck="false" autocomplete="off"
            @input="${this.onShortcutSearchInput_}">
        <div id="ahoiShortcutList" class="shortcut-list" role="list">
          ${!(this.filteredShortcuts_().length) ? html`
            <div class="secondary">${this.shortcuts_?.labels.noMatch || ''}</div>` : ''}
          ${this.filteredShortcuts_().map(command => html`
            <div class="shortcut-row" role="listitem"
                data-command-id="${command.id}">
              <div class="shortcut-name">
                <span class="shortcut-title">${command.title}</span>
                <span class="shortcut-helper">${command.categoryLabel}</span>
                <span class="shortcut-helper" ?hidden="${!command.hint}">
                  ${command.hint}
                </span>
              </div>
              <button class="shortcut-keys
                  ${this.isShortcutRecording_(command.id) ? 'recording' : ''}
                  ${this.isShortcutError_(command.id) ? 'invalid' : ''}"
                  data-command-id="${command.id}"
                  aria-label="${command.title}: ${this.shortcutKeysText_(command)}"
                  aria-invalid="${this.isShortcutError_(command.id)}"
                  ?disabled="${!command.rebindable || this.isShortcutLocked_()}"
                  @click="${this.onShortcutChangeClick_}"
                  @keydown="${this.onShortcutRecordKeydown_}"
                  @blur="${this.onShortcutRecordBlur_}">
                ${this.isShortcutRecording_(command.id) ?
                    (this.shortcuts_?.labels.recording || '') :
                    this.shortcutKeysText_(command)}
              </button>
              <span class="secondary" ?hidden="${command.rebindable}">
                ${this.shortcuts_?.labels.fixed || ''}
              </span>
              <cr-button class="shortcut-action"
                  data-command-id="${command.id}"
                  ?hidden="${!command.rebindable}"
                  ?disabled="${this.isShortcutLocked_() || !command.keys.length}"
                  title="${this.shortcuts_?.labels.unbind || ''}"
                  aria-label="${this.shortcuts_?.labels.unbind || ''}: ${command.title}"
                  @click="${this.onShortcutUnbindClick_}">
                <cr-icon icon="cr:close"></cr-icon>
              </cr-button>
              <cr-button class="shortcut-action"
                  data-command-id="${command.id}"
                  ?hidden="${!command.rebindable}"
                  ?disabled="${this.isShortcutLocked_() || !command.customized}"
                  title="${this.shortcuts_?.labels.reset || ''} · ${this.shortcuts_?.labels.defaultIs || ''} ${command.defaultKeys.join('  ')}"
                  aria-label="${this.shortcuts_?.labels.reset || ''}: ${command.title}"
                  @click="${this.onShortcutResetClick_}">
                <cr-icon icon="settings:refresh"></cr-icon>
              </cr-button>
              <div class="shortcut-error" role="alert"
                  ?hidden="${!this.isShortcutError_(command.id)}">
                ${this.shortcuts_?.errorLabel || ''}
              </div>
            </div>`)}
        </div>
        <cr-button id="ahoiShortcutResetAll"
            ?disabled="${this.isShortcutLocked_()}"
            @click="${this.onShortcutResetAllClick_}">
          ${this.shortcuts_?.labels.resetAll || ''}
        </cr-button>
        <div class="link-routing-error" role="alert"
            ?hidden="${!this.isShortcutError_('')}">
          ${this.shortcuts_?.errorLabel || ''}
        </div>
      </section>
      </details>
    </settings-section>
  `;
  // clang-format on
}
