// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Template of <settings-ahoi-link-routing>: the default target, ordered
// rules and the example tester (split from ahoi_page.html.ts, source line
// budget).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiLinkRoutingElement} from './ahoi_link_routing.js';

export function getHtml(this: SettingsAhoiLinkRoutingElement) {
  // clang-format off
  return html`
    ${(this.viewSwitches_?.groups || []).map(group => html`
    <settings-section id="ahoiViewSwitches-${group.id}"
        page-title="${group.title}">
      ${group.switches.map(row => html`
      <settings-toggle-button id="ahoiViewSwitch-${row.key}" no-set-pref
          data-view-switch="${row.key}" icon="${row.icon}"
          ?disabled="${!row.canChange}" .checked="${row.enabled}"
          label="${row.label}" @change="${this.onViewSwitchChange_}">
      </settings-toggle-button>`)}
    </settings-section>`)}
    <settings-section id="ahoiPeek" ?hidden="${!this.peek_}"
        page-title="${this.peek_?.labels.title || ''}">
      <settings-toggle-button id="ahoiPeekShiftClick" no-set-pref
          data-peek="shiftClick" icon="settings20:link"
          ?disabled="${!this.peek_?.shiftClick.canChange}"
          .checked="${this.peek_?.shiftClick.enabled ?? false}"
          label="${this.peek_?.labels.shiftClick || ''}"
          sub-label="${this.peek_?.labels.shiftClickDescription || ''}"
          @change="${this.onPeekChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiPeekSavedPages" no-set-pref
          data-peek="savedPages" icon="settings20:summarize"
          ?disabled="${!this.peek_?.savedPages.canChange}"
          .checked="${this.peek_?.savedPages.enabled ?? false}"
          label="${this.peek_?.labels.savedPages || ''}"
          sub-label="${this.peek_?.labels.savedPagesDescription || ''}"
          @change="${this.onPeekChange_}">
      </settings-toggle-button>
    </settings-section>
    <settings-section id="ahoiQuickAnswers" ?hidden="${!this.quickAnswers_}"
        page-title="${this.quickAnswers_?.labels.title || ''}">
      <settings-toggle-button id="ahoiCleanCopiedLinks" no-set-pref
          icon="settings20:link"
          data-quick-answer="cleanLinks"
          ?disabled="${!this.quickAnswers_?.cleanLinks.canChange}"
          .checked="${this.quickAnswers_?.cleanLinks.enabled ?? false}"
          label="${this.quickAnswers_?.labels.cleanLinks || ''}"
          sub-label="${this.quickAnswers_?.labels.cleanLinksDescription || ''}"
          @change="${this.onQuickAnswerChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiCommandBarCalculator" no-set-pref
          icon="settings20:finance"
          data-quick-answer="calculator"
          ?disabled="${!this.quickAnswers_?.calculator.canChange}"
          .checked="${this.quickAnswers_?.calculator.enabled ?? false}"
          label="${this.quickAnswers_?.labels.calculator || ''}"
          sub-label="${this.quickAnswers_?.labels.calculatorDescription || ''}"
          @change="${this.onQuickAnswerChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiNewDocumentShortcuts" no-set-pref
          icon="settings20:edit-square"
          data-quick-answer="newDocuments"
          ?disabled="${!this.quickAnswers_?.newDocuments.canChange}"
          .checked="${this.quickAnswers_?.newDocuments.enabled ?? false}"
          label="${this.quickAnswers_?.labels.newDocuments || ''}"
          sub-label="${this.quickAnswers_?.labels.newDocumentsDescription || ''}"
          @change="${this.onQuickAnswerChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiCommandBarBangs" no-set-pref
          icon="settings:forward"
          data-quick-answer="bangs"
          ?disabled="${!this.quickAnswers_?.bangs.canChange}"
          .checked="${this.quickAnswers_?.bangs.enabled ?? false}"
          label="${this.quickAnswers_?.labels.bangs || ''}"
          sub-label="${this.quickAnswers_?.labels.bangsDescription || ''}"
          @change="${this.onQuickAnswerChange_}">
      </settings-toggle-button>
      <settings-toggle-button id="ahoiCommandBarSearchFirst" no-set-pref
          icon="cr:search"
          data-quick-answer="searchFirst"
          ?disabled="${!this.quickAnswers_?.searchFirst.canChange}"
          .checked="${this.quickAnswers_?.searchFirst.enabled ?? false}"
          label="${this.quickAnswers_?.labels.searchFirst || ''}"
          sub-label="${this.quickAnswers_?.labels.searchFirstDescription || ''}"
          @change="${this.onQuickAnswerChange_}">
      </settings-toggle-button>
    </settings-section>
    <settings-section id="ahoiMediaHandoff" ?hidden="${!this.mediaHandoff_}"
        page-title="${this.mediaHandoff_?.labels.title || ''}">
      <div class="link-routing-card">
        <div class="secondary">${this.mediaHandoff_?.labels.description || ''}</div>
        ${(['safari', 'noNotice'] as const).map(list => html`
          <div class="link-routing-heading">
            ${this.mediaHandoff_?.labels[list] || ''}
          </div>
          <div class="approved-devices" id="ahoiMediaHandoff-${list}"
              role="list" aria-label="${this.mediaHandoff_?.labels[list] || ''}">
            ${(this.mediaHandoff_?.[list].length ?? 0) === 0 ? html`
              <div class="secondary" role="listitem">
                ${this.mediaHandoff_?.labels.empty || ''}
              </div>` : ''}
            ${(this.mediaHandoff_?.[list] ?? []).map(site => html`
              <div class="approved-device-row" role="listitem">
                <span>${site}</span>
                <cr-button data-list="${list}" data-site="${site}"
                    aria-label="${this.mediaHandoff_?.labels.remove || ''} ${site}"
                    @click="${this.onMediaHandoffRemoveClick_}">
                  ${this.mediaHandoff_?.labels.remove || ''}
                </cr-button>
              </div>`)}
          </div>`)}
      </div>
    </settings-section>
    <settings-section ?hidden="${!this.linkRouting_}"
        page-title="${this.linkRouting_?.labels?.title || ''}">
      <section id="ahoiLinkRouting" class="link-routing-card"
          aria-labelledby="ahoiLinkRoutingTitle"
          aria-busy="${this.linkRoutingPending_}">
        <div id="ahoiLinkRoutingTitle" class="secondary">
          ${this.linkRouting_?.labels?.description || ''}
        </div>
        <label class="link-routing-option link-routing-master">
          <cr-icon class="ahoi-row-icon" icon="cr:open-in-new"></cr-icon>
          <input id="ahoiLinkRoutingEnabled" type="checkbox"
              .checked="${this.linkRouting_?.enabled ?? false}"
              ?disabled="${this.isLinkRoutingLocked_()}"
              @change="${this.onLinkRoutingEnabledChange_}">
          <span>${this.linkRouting_?.labels?.enabled || ''}</span>
        </label>
        <details id="ahoiLinkRoutingDetails" class="ahoi-disclosure"
          ?open="${this.inSearchMode}">
        <summary>
          <cr-icon class="ahoi-row-icon" icon="settings20:rule-folder"></cr-icon>
          <span class="flex">
            ${this.linkRouting_?.labels?.rules || ''}
            <span class="secondary">
              · ${this.linkRouting_?.rules.length ?? 0}
            </span>
          </span>
          <cr-icon class="disclosure-chevron" icon="cr:keyboard-arrow-down"></cr-icon>
        </summary>
        <div id="ahoiLinkRoutingRules" class="link-routing-rules">
          ${!(this.linkRouting_?.rules.length) ? html`
            <div class="secondary">${this.linkRouting_?.labels?.noRules || ''}</div>` : ''}
          ${this.linkRouting_?.rules.map((rule, index) => html`
            <div class="link-routing-rule
                ${rule.id === this.linkRoutingExample_?.ruleId ? 'winning' : ''}
                ${rule.enabled ? '' : 'disabled-rule'}"
                role="group" data-rule-id="${rule.id}"
                aria-label="${rule.host}${rule.path}">
              <label class="link-routing-option">
                <input type="checkbox" data-rule-id="${rule.id}"
                    data-field="enabled" .checked="${rule.enabled}"
                    ?disabled="${this.isLinkRoutingLocked_()}"
                    @change="${this.onLinkRoutingRuleFieldChange_}">
                <span>${this.linkRouting_?.labels?.ruleEnabled || ''}</span>
              </label>
              <div class="link-routing-fields">
                <label class="link-routing-field">
                  <span class="secondary">${this.linkRouting_?.labels?.host || ''}</span>
                  <input type="text" data-rule-id="${rule.id}"
                      data-field="host" .value="${rule.host}"
                      spellcheck="false" autocomplete="off"
                      ?disabled="${this.isLinkRoutingLocked_()}"
                      @change="${this.onLinkRoutingRuleFieldChange_}">
                  <span class="secondary">
                    ${this.linkRouting_?.labels?.hostPortHint || ''}
                  </span>
                </label>
                <label class="link-routing-field">
                  <span class="secondary">${this.linkRouting_?.labels?.path || ''}</span>
                  <input type="text" data-rule-id="${rule.id}"
                      data-field="path" .value="${rule.path}"
                      spellcheck="false" autocomplete="off"
                      ?disabled="${this.isLinkRoutingLocked_()}"
                      @change="${this.onLinkRoutingRuleFieldChange_}">
                </label>
              </div>
              <label class="link-routing-option">
                <input type="checkbox" data-rule-id="${rule.id}"
                    data-field="includeSubdomains"
                    .checked="${rule.includeSubdomains}"
                    ?disabled="${this.isLinkRoutingLocked_()}"
                    @change="${this.onLinkRoutingRuleFieldChange_}">
                <span>${this.linkRouting_?.labels?.includeSubdomains || ''}</span>
              </label>
              <div class="link-routing-fields">
                <label class="link-routing-field">
                  <span class="secondary">${this.linkRouting_?.labels?.target || ''}</span>
                  <select class="md-select" data-rule-id="${rule.id}"
                      data-field="target" ?disabled="${this.isLinkRoutingLocked_()}"
                      @change="${this.onLinkRoutingRuleFieldChange_}">
                    ${!(rule.targetAvailable) ? html`
                      <option value="${rule.target}" .selected="${true}">
                        ${this.linkRouting_?.labels?.unavailableTarget || ''}
                      </option>` : ''}
                    ${this.linkRouting_?.workspaces.map(workspace => html`
                      <option value="${workspace.id}"
                          .selected="${workspace.id === rule.target}">
                        ${this.linkRoutingWorkspaceLabel_(workspace)}
                      </option>`)}
                  </select>
                </label>
                <label class="link-routing-field">
                  <span class="secondary">${this.linkRouting_?.labels?.mode || ''}</span>
                  <select class="md-select" data-rule-id="${rule.id}"
                      data-field="mode" ?disabled="${this.isLinkRoutingLocked_()}"
                      @change="${this.onLinkRoutingRuleFieldChange_}">
                    <option value="normal_tab"
                        .selected="${rule.mode === 'normal_tab'}">
                      ${this.linkRouting_?.labels?.normalTab || ''}
                    </option>
                    <option value="quick_window"
                        .selected="${rule.mode === 'quick_window'}">
                      ${this.linkRouting_?.labels?.quickWindow || ''}
                    </option>
                  </select>
                </label>
              </div>
              <div class="link-routing-warning secondary"
                  ?hidden="${rule.targetAvailable}">
                ${this.linkRouting_?.labels?.rememberHint || ''}
              </div>
              <div class="link-routing-actions">
                <cr-button data-rule-id="${rule.id}"
                    ?disabled="${this.isLinkRoutingLocked_() || index === 0}"
                    @click="${this.onLinkRoutingRuleMoveUpClick_}">
                  ${this.linkRouting_?.labels?.moveUp || ''}
                </cr-button>
                <cr-button data-rule-id="${rule.id}"
                    ?disabled="${this.isLinkRoutingLocked_() ||
                        index === (this.linkRouting_?.rules.length ?? 0) - 1}"
                    @click="${this.onLinkRoutingRuleMoveDownClick_}">
                  ${this.linkRouting_?.labels?.moveDown || ''}
                </cr-button>
                <cr-button data-rule-id="${rule.id}"
                    ?disabled="${this.isLinkRoutingLocked_()}"
                    @click="${this.onLinkRoutingRuleDeleteClick_}">
                  ${this.linkRouting_?.labels?.delete || ''}
                </cr-button>
              </div>
              <div class="link-routing-error" role="alert"
                  ?hidden="${!this.isLinkRoutingError_(rule.id)}">
                ${this.linkRouting_?.errorLabel || ''}
              </div>
            </div>`)}
        </div>

        <div id="ahoiLinkRoutingAddRule" class="link-routing-add" role="group"
            aria-label="${this.linkRouting_?.labels?.add || ''}">
          <div class="link-routing-fields">
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.host || ''}</span>
              <input id="ahoiLinkRoutingAddHost" type="text" data-field="host"
                  .value="${this.linkRoutingDraft_.host}"
                  spellcheck="false" autocomplete="off"
                  aria-describedby="ahoiLinkRoutingAddPortHint"
                  ?disabled="${this.isLinkRoutingLocked_()}"
                  @input="${this.onLinkRoutingDraftInput_}">
              <span id="ahoiLinkRoutingAddPortHint" class="secondary">
                ${this.linkRouting_?.labels?.hostPortHint || ''}
              </span>
            </label>
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.path || ''}</span>
              <input id="ahoiLinkRoutingAddPath" type="text" data-field="path"
                  .value="${this.linkRoutingDraft_.path}"
                  spellcheck="false" autocomplete="off"
                  ?disabled="${this.isLinkRoutingLocked_()}"
                  @input="${this.onLinkRoutingDraftInput_}">
            </label>
          </div>
          <label class="link-routing-option">
            <input id="ahoiLinkRoutingAddSubdomains" type="checkbox"
                data-field="includeSubdomains"
                .checked="${this.linkRoutingDraft_.includeSubdomains}"
                ?disabled="${this.isLinkRoutingLocked_()}"
                @change="${this.onLinkRoutingDraftChange_}">
            <span>${this.linkRouting_?.labels?.includeSubdomains || ''}</span>
          </label>
          <div class="link-routing-fields">
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.target || ''}</span>
              <select id="ahoiLinkRoutingAddTarget" class="md-select"
                  data-field="target" ?disabled="${this.isLinkRoutingLocked_()}"
                  @change="${this.onLinkRoutingDraftChange_}">
                ${this.linkRouting_?.workspaces.map(workspace => html`
                  <option value="${workspace.id}"
                      .selected="${workspace.id === this.linkRoutingDraft_.target}">
                    ${this.linkRoutingWorkspaceLabel_(workspace)}
                  </option>`)}
              </select>
            </label>
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.mode || ''}</span>
              <select id="ahoiLinkRoutingAddMode" class="md-select"
                  data-field="mode" ?disabled="${this.isLinkRoutingLocked_()}"
                  @change="${this.onLinkRoutingDraftChange_}">
                <option value="normal_tab"
                    .selected="${this.linkRoutingDraft_.mode === 'normal_tab'}">
                  ${this.linkRouting_?.labels?.normalTab || ''}
                </option>
                <option value="quick_window"
                    .selected="${this.linkRoutingDraft_.mode === 'quick_window'}">
                  ${this.linkRouting_?.labels?.quickWindow || ''}
                </option>
              </select>
            </label>
          </div>
          <div class="link-routing-actions">
            <cr-button id="ahoiLinkRoutingAdd" class="action-button"
                ?disabled="${this.isLinkRoutingLocked_() ||
                    !this.linkRoutingDraft_.host.trim() ||
                    !this.linkRoutingDraft_.target}"
                @click="${this.onLinkRoutingAddClick_}">
              ${this.linkRouting_?.labels?.add || ''}
            </cr-button>
          </div>
          <div class="link-routing-error" role="alert"
              ?hidden="${!this.isLinkRoutingError_('new')}">
            ${this.linkRouting_?.errorLabel || ''}
          </div>
        </div>

        <div id="ahoiLinkRoutingDefault" class="link-routing-default"
            role="group" aria-label="${this.linkRouting_?.labels?.defaultRoute || ''}">
          <div class="link-routing-heading">
            ${this.linkRouting_?.labels?.defaultRoute || ''}
          </div>
          <div class="secondary">${this.linkRouting_?.labels?.defaultRouteHint || ''}</div>
          <div class="link-routing-fields">
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.target || ''}</span>
              <select id="ahoiLinkRoutingDefaultTarget" class="md-select"
                  data-field="target" ?disabled="${this.isLinkRoutingLocked_()}"
                  @change="${this.onLinkRoutingDefaultChange_}">
                <option value="last_active"
                    .selected="${this.linkRouting_?.defaultRoute.target === 'last_active'}">
                  ${this.linkRouting_?.labels?.lastActive || ''}
                </option>
                ${!(this.linkRouting_?.defaultRoute.targetAvailable) ? html`
                  <option value="${this.linkRouting_?.defaultRoute.target || ''}"
                      .selected="${true}">
                    ${this.linkRouting_?.labels?.unavailableTarget || ''}
                  </option>` : ''}
                ${this.linkRouting_?.workspaces.map(workspace => html`
                  <option value="${workspace.id}"
                      .selected="${workspace.id === this.linkRouting_?.defaultRoute.target}">
                    ${this.linkRoutingWorkspaceLabel_(workspace)}
                  </option>`)}
              </select>
            </label>
            <label class="link-routing-field">
              <span class="secondary">${this.linkRouting_?.labels?.mode || ''}</span>
              <select id="ahoiLinkRoutingDefaultMode" class="md-select"
                  data-field="mode" ?disabled="${this.isLinkRoutingLocked_()}"
                  @change="${this.onLinkRoutingDefaultChange_}">
                <option value="normal_tab"
                    .selected="${this.linkRouting_?.defaultRoute.mode === 'normal_tab'}">
                  ${this.linkRouting_?.labels?.normalTab || ''}
                </option>
                <option value="quick_window"
                    .selected="${this.linkRouting_?.defaultRoute.mode === 'quick_window'}">
                  ${this.linkRouting_?.labels?.quickWindow || ''}
                </option>
              </select>
            </label>
          </div>
          <div class="link-routing-error" role="alert"
              ?hidden="${!this.isLinkRoutingError_('default')}">
            ${this.linkRouting_?.errorLabel || ''}
          </div>
        </div>

        <div class="link-routing-example">
          <label class="link-routing-field">
            <span class="link-routing-heading">
              ${this.linkRouting_?.labels?.example || ''}
            </span>
            <input id="ahoiLinkRoutingExample" type="text"
                .value="${this.linkRoutingExampleInput_}"
                placeholder="${this.linkRouting_?.labels?.examplePlaceholder || ''}"
                spellcheck="false" autocomplete="off"
                aria-describedby="ahoiLinkRoutingExampleResult"
                @input="${this.onLinkRoutingExampleInput_}">
          </label>
          <div id="ahoiLinkRoutingExampleResult" class="secondary"
              role="status" aria-live="polite">
            ${this.linkRoutingExample_?.text || ''}
          </div>
        </div>

        <div class="link-routing-actions" style="margin-top: 12px;">
          <cr-button id="ahoiLinkRoutingReset"
              aria-describedby="ahoiLinkRoutingResetHint"
              ?disabled="${this.isLinkRoutingLocked_()}"
              @click="${this.onLinkRoutingResetClick_}">
            ${this.linkRoutingResetArmed_ ? this.linkRouting_?.labels?.resetConfirm :
                                            this.linkRouting_?.labels?.reset}
          </cr-button>
        </div>
        <div id="ahoiLinkRoutingResetHint" class="secondary">
          ${this.linkRouting_?.labels?.resetHint || ''}
        </div>
        <div id="ahoiLinkRoutingError" class="link-routing-error" role="alert"
            ?hidden="${!this.isLinkRoutingError_('')}">
          ${this.linkRouting_?.errorLabel || ''}
        </div>
        </details>
      </section>
    </settings-section>
  `;
  // clang-format on
}
