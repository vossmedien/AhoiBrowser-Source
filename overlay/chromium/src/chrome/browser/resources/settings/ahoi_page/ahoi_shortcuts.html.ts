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
        page-title="${this.shortcuts_?.labels.guideTitle || ''}">
      <details id="ahoiGuideDetails" class="ahoi-disclosure first"
          ?open="${this.inSearchMode}">
        <summary>
          <cr-icon class="ahoi-row-icon" icon="settings20:lightbulb-tips"></cr-icon>
          <span class="flex">
            <span id="ahoiGuideTitle">${this.shortcuts_?.labels.guideTitle || ''}</span>
            <span class="secondary disclosure-description">
              ${this.shortcuts_?.labels.guideDescription || ''}
            </span>
          </span>
          <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
        </summary>
        <section id="ahoiGuide" class="shortcut-card"
            aria-labelledby="ahoiGuideTitle">
          <input id="ahoiGuideSearch" class="shortcut-search" type="search"
              placeholder="${this.shortcuts_?.labels.guideSearch || ''}"
              aria-label="${this.shortcuts_?.labels.guideSearch || ''}"
              .value="${this.shortcutQuery_}"
              spellcheck="false" autocomplete="off"
              @input="${this.onShortcutSearchInput_}">
          <p class="secondary guide-reopen">
            ${this.shortcuts_?.labels.guideReopen || ''}
          </p>
          <div class="guide-list" role="list">
            ${!(this.filteredGuideChapters_().length) ? html`
              <div class="secondary">${this.shortcuts_?.labels.guideNoMatch || ''}</div>` : ''}
            ${this.filteredGuideChapters_().map(chapter => html`
              <article class="guide-chapter" role="listitem">
                <div class="shortcut-title">${chapter.title}</div>
                <p class="secondary guide-description">${chapter.description}</p>
                ${chapter.shortcuts.length ? html`
                  <div class="guide-shortcuts" role="group"
                      aria-label="${this.shortcuts_?.labels.guideShortcuts || ''}">
                    ${chapter.shortcuts.map(shortcut => html`
                      <span class="guide-shortcut">
                        <span>${shortcut.title}</span>
                        <span class="guide-key">${this.guideShortcutKeysText_(shortcut)}</span>
                      </span>`)}
                  </div>` : ''}
              </article>`)}
          </div>
        </section>
      </details>
    </settings-section>
    <settings-section ?hidden="${!this.shortcuts_}"
        page-title="${this.shortcuts_?.labels.title || ''}">
      <details id="ahoiShortcutsDetails" class="ahoi-disclosure first"
          ?open="${this.inSearchMode || !!this.shortcutQuery_}">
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
        <div id="ahoiShortcutList" class="shortcut-list" role="list">
          ${!(this.filteredShortcuts_().length) ? html`
            <div class="secondary">${this.shortcuts_?.labels.noMatch || ''}</div>` : ''}
          ${this.filteredShortcuts_().map(item => html`
            <div class="shortcut-row" role="listitem"
                data-command-id="${item.id}">
              <div class="shortcut-name">
                <span class="shortcut-title">${item.title}</span>
                <span class="shortcut-helper">${item.categoryLabel}</span>
                <span class="shortcut-helper" ?hidden="${!item.hint}">
                  ${item.hint}
                </span>
              </div>
              <button class="shortcut-keys
                  ${this.isShortcutRecording_(item.id) ? 'recording' : ''}
                  ${this.isShortcutError_(item.id) ? 'invalid' : ''}"
                  data-command-id="${item.id}"
                  aria-label="${item.title}: ${this.shortcutKeysText_(item)}"
                  aria-invalid="${this.isShortcutError_(item.id)}"
                  ?disabled="${!item.rebindable || this.isShortcutLocked_()}"
                  @click="${this.onShortcutChangeClick_}"
                  @keydown="${this.onShortcutRecordKeydown_}"
                  @blur="${this.onShortcutRecordBlur_}">
                ${this.isShortcutRecording_(item.id) ?
                    (this.shortcuts_?.labels.recording || '') :
                    this.shortcutKeysText_(item)}
              </button>
              <span class="secondary" ?hidden="${item.rebindable}">
                ${this.shortcuts_?.labels.fixed || ''}
              </span>
              <cr-button class="shortcut-action"
                  data-command-id="${item.id}"
                  ?hidden="${!item.rebindable}"
                  ?disabled="${this.isShortcutLocked_() || !item.keys.length}"
                  title="${this.shortcuts_?.labels.unbind || ''}"
                  aria-label="${this.shortcuts_?.labels.unbind || ''}: ${item.title}"
                  @click="${this.onShortcutUnbindClick_}">
                <cr-icon icon="cr:close"></cr-icon>
              </cr-button>
              <cr-button class="shortcut-action"
                  data-command-id="${item.id}"
                  ?hidden="${!item.rebindable}"
                  ?disabled="${this.isShortcutLocked_() || !item.customized}"
                  title="${this.shortcuts_?.labels.reset || ''} · ${this.shortcuts_?.labels.defaultIs || ''} ${item.defaultKeys.join('  ')}"
                  aria-label="${this.shortcuts_?.labels.reset || ''}: ${item.title}"
                  @click="${this.onShortcutResetClick_}">
                <cr-icon icon="settings:refresh"></cr-icon>
              </cr-button>
              <div class="shortcut-error" role="alert"
                  ?hidden="${!this.isShortcutError_(item.id)}">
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
