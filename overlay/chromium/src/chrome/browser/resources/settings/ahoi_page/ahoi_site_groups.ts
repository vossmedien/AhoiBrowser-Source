// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The website groups card of the Ahoi settings page: the switch, the threshold
// for other websites and the ordered list of groups, backed by the
// ahoiGetSiteGroups / ahoiSiteGroupsAction handler messages.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import '../controls/settings_toggle_button.js';
import '../settings_page/settings_section.js';

import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {sendWithPromise} from 'chrome://resources/js/cr.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsToggleButtonElement} from '../controls/settings_toggle_button.js';

import {getCss} from './ahoi_page.css.js';
import type {SiteGroupRule, SiteGroupsStatusResponse} from './ahoi_page_types.js';
import {getHtml} from './ahoi_site_groups.html.js';

const SettingsAhoiSiteGroupsElementBase = WebUiListenerMixinLit(CrLitElement);

export class SettingsAhoiSiteGroupsElement extends
    SettingsAhoiSiteGroupsElementBase {
  static get is() {
    return 'settings-ahoi-site-groups';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      // Settings search opens the collapsed editor to show its matches.
      inSearchMode: {type: Boolean},
      siteGroups_: {type: Object},
      pending_: {type: Boolean},
      errorRuleId_: {type: String},
      draftName_: {type: String},
      draftDomains_: {type: String},
    };
  }

  accessor inSearchMode: boolean = false;
  protected accessor siteGroups_: SiteGroupsStatusResponse|null = null;
  protected accessor pending_: boolean = false;
  // Where the shown error belongs: a group id, 'new' for the add form.
  private accessor errorRuleId_: string = '';
  protected accessor draftName_: string = '';
  protected accessor draftDomains_: string = '';
  // Tabs of one website that form a group; 0 turns automatic groups off.
  protected readonly thresholds_: number[] = [0, 2, 3, 4, 5, 6, 7, 8, 9, 10];

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener(
        'ahoi-site-groups-changed',
        (status: SiteGroupsStatusResponse) => this.siteGroups_ = status);
    sendWithPromise<SiteGroupsStatusResponse>('ahoiGetSiteGroups')
        .then(status => this.siteGroups_ = status,
              () => this.siteGroups_ = null);
  }

  protected isLocked_(): boolean {
    return this.pending_ || !this.siteGroups_?.canChange;
  }

  protected errorFor_(id: string): string {
    return this.errorRuleId_ === id ? this.siteGroups_?.errorLabel || '' : '';
  }

  protected thresholdLabel_(threshold: number): string {
    const labels = this.siteGroups_?.labels;
    return threshold === 0 ?
        labels?.thresholdOff || '' :
        (labels?.thresholdFrom || '').replace('$1', String(threshold));
  }

  // Answers whether the change was saved.
  private async send_(action: string, payload: object, errorRuleId: string):
      Promise<boolean> {
    if (this.isLocked_()) {
      return false;
    }
    this.pending_ = true;
    this.errorRuleId_ = errorRuleId;
    try {
      const status = await sendWithPromise<SiteGroupsStatusResponse>(
          'ahoiSiteGroupsAction', action, payload);
      this.siteGroups_ = status;
      return !status.error;
    } catch {
      // Keeps the last known groups.
      return false;
    } finally {
      this.pending_ = false;
    }
  }

  protected async onEnabledChange_(event: CustomEvent<boolean>) {
    const toggle = event.currentTarget as SettingsToggleButtonElement;
    await this.send_('setEnabled', {enabled: event.detail}, '');
    toggle.checked = this.siteGroups_?.enabled ?? false;
  }

  protected onThresholdChange_(event: Event) {
    const select = event.currentTarget as HTMLSelectElement;
    void this.send_('setThreshold', {threshold: Number(select.value)}, '');
  }

  protected async onRuleFieldChange_(event: Event) {
    const input = event.currentTarget as HTMLInputElement | HTMLSelectElement;
    const id = input.dataset['ruleId'] || '';
    const field = input.dataset['field'] || '';
    const value = field === 'enabled' ? (input as HTMLInputElement).checked :
                                        input.value;
    const saved = await this.send_('updateRule', {id, [field]: value}, id);
    const rule = this.siteGroups_?.rules.find(item => item.id === id);
    if (saved && rule && field !== 'enabled') {
      // Shows the saved spelling, for example a shortened address.
      input.value = rule[field as 'name' | 'domains' | 'color'];
    }
  }

  protected onRuleSpaceChange_(event: Event) {
    const input = event.currentTarget as HTMLInputElement;
    const id = input.dataset['ruleId'] || '';
    const space = input.dataset['spaceId'] || '';
    const rule = this.siteGroups_?.rules.find(item => item.id === id);
    if (!rule) {
      return;
    }
    // No entry means every Workspace.
    const spaces = space === '' ?
        [] :
        input.checked ? [...rule.spaces, space] :
                        rule.spaces.filter(item => item !== space);
    void this.send_('updateRule', {id, spaces}, id).then(() => {
      this.requestUpdate();
    });
  }

  protected isSpaceChosen_(rule: SiteGroupRule, space: string): boolean {
    return space === '' ? rule.spaces.length === 0 :
                          rule.spaces.includes(space);
  }

  protected onRuleMoveClick_(event: Event) {
    const button = event.currentTarget as HTMLElement;
    const id = button.dataset['ruleId'] || '';
    void this.send_(
        'moveRule', {id, delta: Number(button.dataset['delta'])}, id);
  }

  protected onRuleRemoveClick_(event: Event) {
    const id = (event.currentTarget as HTMLElement).dataset['ruleId'] || '';
    void this.send_('removeRule', {id}, id);
  }

  protected onRestoreClick_() {
    void this.send_('restoreBase', {}, '');
  }

  protected onDraftNameInput_(event: Event) {
    this.draftName_ = (event.currentTarget as HTMLInputElement).value;
  }

  protected onDraftDomainsInput_(event: Event) {
    this.draftDomains_ = (event.currentTarget as HTMLInputElement).value;
  }

  protected async onAddClick_() {
    const payload: {domains: string, name?: string} = {
      domains: this.draftDomains_,
    };
    if (this.draftName_.trim()) {
      payload.name = this.draftName_;
    }
    if (await this.send_('addRule', payload, 'new')) {
      this.draftName_ = '';
      this.draftDomains_ = '';
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-site-groups': SettingsAhoiSiteGroupsElement;
  }
}

customElements.define(
    SettingsAhoiSiteGroupsElement.is, SettingsAhoiSiteGroupsElement);
