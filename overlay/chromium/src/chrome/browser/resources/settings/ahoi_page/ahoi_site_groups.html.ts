// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiSiteGroupsElement} from './ahoi_site_groups.js';

export function getHtml(this: SettingsAhoiSiteGroupsElement) {
  // clang-format off
  return html`
    <settings-section id="ahoiSiteGroups" ?hidden="${!this.siteGroups_}"
        page-title="${this.siteGroups_?.labels.title || ''}">
      <settings-toggle-button id="ahoiSiteGroupsEnabled" no-extension-indicator
          icon="settings20:rule-folder"
          ?disabled="${!this.siteGroups_?.canChange}"
          .checked="${this.siteGroups_?.enabled ?? false}"
          label="${this.siteGroups_?.labels.enabled || ''}"
          sub-label="${this.siteGroups_?.labels.enabledHint || ''}"
          @change="${this.onEnabledChange_}">
      </settings-toggle-button>
      <section class="link-routing-card" aria-busy="${this.pending_}">
        <label class="link-routing-field">
          <span>${this.siteGroups_?.labels.threshold || ''}</span>
          <select id="ahoiSiteGroupsThreshold" class="md-select"
              ?disabled="${this.isLocked_()}"
              @change="${this.onThresholdChange_}">
            ${this.thresholds_.map(item => html`
              <option value="${item}"
                  .selected="${item === this.siteGroups_?.threshold}">
                ${this.thresholdLabel_(item)}
              </option>`)}
          </select>
        </label>
        <details id="ahoiSiteGroupsDetails" class="ahoi-disclosure"
            ?open="${this.inSearchMode}">
          <summary>
            <cr-icon class="ahoi-row-icon" icon="settings20:rule-folder"></cr-icon>
            <span class="flex">
              ${this.siteGroups_?.labels.rules || ''}
              <span class="secondary">
                ${this.siteGroups_?.rules.map(rule => rule.name).join(', ')}
              </span>
            </span>
            <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
          </summary>
          <div id="ahoiSiteGroupsRules" class="link-routing-rules">
            ${this.siteGroups_?.rules.map((rule, index) => html`
              <div class="link-routing-rule ${rule.enabled ? '' : 'disabled-rule'}"
                  role="group" data-rule-id="${rule.id}" aria-label="${rule.name}">
                <label class="link-routing-option">
                  <input type="checkbox" data-rule-id="${rule.id}"
                      data-field="enabled" .checked="${rule.enabled}"
                      ?disabled="${this.isLocked_()}"
                      @change="${this.onRuleFieldChange_}">
                  <span>
                    ${this.siteGroups_?.labels.active || ''}
                    ${rule.base ? html`
                      <span class="secondary">
                        · ${this.siteGroups_?.labels.base || ''}
                      </span>` : ''}
                  </span>
                </label>
                <div class="link-routing-fields">
                  <label class="link-routing-field">
                    <span class="secondary">${this.siteGroups_?.labels.name || ''}</span>
                    <input type="text" data-rule-id="${rule.id}"
                        data-field="name" .value="${rule.name}"
                        autocomplete="off" ?disabled="${this.isLocked_()}"
                        @change="${this.onRuleFieldChange_}">
                  </label>
                  <label class="link-routing-field">
                    <span class="secondary">${this.siteGroups_?.labels.color || ''}</span>
                    <select class="md-select" data-rule-id="${rule.id}"
                        data-field="color" ?disabled="${this.isLocked_()}"
                        @change="${this.onRuleFieldChange_}">
                      ${this.siteGroups_?.colors.map(color => html`
                        <option value="${color.id}"
                            .selected="${color.id === rule.color}">
                          ${color.name}
                        </option>`)}
                    </select>
                  </label>
                </div>
                <label class="link-routing-field">
                  <span class="secondary">${this.siteGroups_?.labels.domains || ''}</span>
                  <input type="text" data-rule-id="${rule.id}"
                      data-field="domains" .value="${rule.domains}"
                      spellcheck="false" autocomplete="off"
                      ?disabled="${this.isLocked_()}"
                      @change="${this.onRuleFieldChange_}">
                </label>
                <div role="group"
                    aria-label="${this.siteGroups_?.labels.spaces || ''}">
                  <div class="secondary">${this.siteGroups_?.labels.spaces || ''}</div>
                  ${[{id: '', name: this.siteGroups_?.labels.allSpaces || ''},
                     ...(this.siteGroups_?.workspaces ?? [])].map(space => html`
                    <label class="link-routing-option">
                      <input type="checkbox" data-rule-id="${rule.id}"
                          data-space-id="${space.id}"
                          .checked="${this.isSpaceChosen_(rule, space.id)}"
                          ?disabled="${this.isLocked_() ||
                              (space.id === '' && rule.spaces.length === 0)}"
                          @change="${this.onRuleSpaceChange_}">
                      <span>${space.name}</span>
                    </label>`)}
                </div>
                <div class="link-routing-actions">
                  <cr-button data-rule-id="${rule.id}" data-delta="-1"
                      ?disabled="${this.isLocked_() || index === 0}"
                      @click="${this.onRuleMoveClick_}">
                    ${this.siteGroups_?.labels.moveUp || ''}
                  </cr-button>
                  <cr-button data-rule-id="${rule.id}" data-delta="1"
                      ?disabled="${this.isLocked_() ||
                          index === (this.siteGroups_?.rules.length ?? 0) - 1}"
                      @click="${this.onRuleMoveClick_}">
                    ${this.siteGroups_?.labels.moveDown || ''}
                  </cr-button>
                  <cr-button data-rule-id="${rule.id}"
                      ?disabled="${this.isLocked_()}"
                      @click="${this.onRuleRemoveClick_}">
                    ${this.siteGroups_?.labels.remove || ''}
                  </cr-button>
                </div>
                <div class="link-routing-error" role="alert"
                    ?hidden="${!this.errorFor_(rule.id)}">
                  ${this.errorFor_(rule.id)}
                </div>
              </div>`)}
          </div>
          <div id="ahoiSiteGroupsAdd" class="link-routing-add" role="group"
              aria-label="${this.siteGroups_?.labels.add || ''}">
            <label class="link-routing-field">
              <span class="secondary">${this.siteGroups_?.labels.domains || ''}</span>
              <input id="ahoiSiteGroupsAddDomains" type="text"
                  .value="${this.draftDomains_}" placeholder="example.com"
                  spellcheck="false" autocomplete="off"
                  ?disabled="${this.isLocked_()}"
                  @input="${this.onDraftDomainsInput_}">
            </label>
            <label class="link-routing-field">
              <span class="secondary">${this.siteGroups_?.labels.name || ''}</span>
              <input id="ahoiSiteGroupsAddName" type="text"
                  .value="${this.draftName_}" autocomplete="off"
                  ?disabled="${this.isLocked_()}"
                  @input="${this.onDraftNameInput_}">
            </label>
            <div class="link-routing-actions">
              <cr-button id="ahoiSiteGroupsAddButton" class="action-button"
                  ?disabled="${this.isLocked_() || !this.draftDomains_.trim()}"
                  @click="${this.onAddClick_}">
                ${this.siteGroups_?.labels.add || ''}
              </cr-button>
            </div>
            <div class="link-routing-error" role="alert"
                ?hidden="${!this.errorFor_('new')}">
              ${this.errorFor_('new')}
            </div>
          </div>
          <div class="link-routing-actions" style="margin-top: 12px;">
            <cr-button id="ahoiSiteGroupsRestore"
                ?disabled="${this.isLocked_()}" @click="${this.onRestoreClick_}">
              ${this.siteGroups_?.labels.restore || ''}
            </cr-button>
          </div>
          <div class="secondary">${this.siteGroups_?.labels.restoreHint || ''}</div>
        </details>
      </section>
    </settings-section>
  `;
  // clang-format on
}
