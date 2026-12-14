// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js';

import {sendWithPromise} from 'chrome://resources/js/cr.js';
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './ahoi_arc_extension_section.css.js';
import {getHtml} from './ahoi_arc_extension_section.html.js';

export interface ArcExtensionEntry {
  id: string;
  name: string;
  version: string;
  profiles: string[];
  route: 'webStore'|'pinnedClassic'|'unsupported';
  unavailableReason: string;
  alreadyInstalled: boolean;
}

export interface ArcExtensionInventoryResponse {
  status: string;
  token?: string;
  entries?: ArcExtensionEntry[];
  targetReady?: boolean;
  classicAvailable?: boolean;
}

interface ArcExtensionInstallResponse {
  status: string;
}

// Embedded in the existing Arc import preview. Installations are separate,
// explicit Chromium operations, never part of the sidebar/history transaction.
export class SettingsAhoiArcExtensionSectionElement extends CrLitElement {
  static get is() {
    return 'settings-ahoi-arc-extension-section';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      profiles: {type: Array},
      disabled: {type: Boolean},
      entries_: {type: Array},
      selected_: {type: Array},
      busy_: {type: Boolean},
      status_: {type: String},
      targetReady_: {type: Boolean},
      classicAvailable_: {type: Boolean},
    };
  }

  accessor profiles: string[] = [];
  // Only the OTHER import operation's busy state; do not feed this section's
  // own busy notification back into disabled.
  accessor disabled: boolean = false;
  protected accessor entries_: ArcExtensionEntry[] = [];
  protected accessor selected_: string[] = [];
  protected accessor busy_: boolean = false;
  protected accessor status_: string = '';
  protected accessor targetReady_: boolean = false;
  protected accessor classicAvailable_: boolean = false;
  private token_: string = '';
  private generation_: number = 0;
  private loadedProfiles_: string = '';

  override disconnectedCallback() {
    this.cancel();
    super.disconnectedCallback();
  }

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    if (changed.has('profiles') || changed.has('disabled')) {
      const key = JSON.stringify(this.profiles);
      if (key !== this.loadedProfiles_) {
        this.cancel();
        this.entries_ = [];
        this.selected_ = [];
        this.token_ = '';
        this.loadedProfiles_ = '';
      }
      if (this.disabled && this.busy_) {
        this.cancel();
      }
      if (!this.disabled && this.profiles.length &&
          key !== this.loadedProfiles_ && !this.busy_) {
        void this.onRefreshExtensionsClick_();
      }
    }
  }

  isBusy(): boolean {
    return this.busy_;
  }

  cancel() {
    ++this.generation_;
    chrome.send('ahoiArcExtensionCancel');
    if (this.busy_) {
      this.status_ = 'cancelled';
      this.setBusy_(false);
    }
  }

  protected onCancelClick_() {
    this.cancel();
  }

  protected async onRefreshExtensionsClick_() {
    if (this.busy_ || this.disabled || !this.profiles.length) {
      return;
    }
    const generation = ++this.generation_;
    this.loadedProfiles_ = JSON.stringify(this.profiles);
    this.token_ = '';
    this.entries_ = [];
    this.selected_ = [];
    this.targetReady_ = false;
    this.classicAvailable_ = false;
    this.status_ = 'discovering';
    this.setBusy_(true);
    try {
      const result = await sendWithPromise<ArcExtensionInventoryResponse>(
          'ahoiArcExtensionDiscover', [...this.profiles]);
      if (!this.isConnected || generation !== this.generation_) {
        return;
      }
      this.status_ = result.status;
      this.entries_ = result.status === 'ok' ? (result.entries ?? []) : [];
      this.token_ = result.token ?? '';
      this.targetReady_ = !!result.targetReady;
      this.classicAvailable_ = !!result.classicAvailable;
      if (result.status === 'ok' && !this.targetReady_) {
        this.status_ = 'targetUnavailable';
      }
    } catch {
      if (this.isConnected && generation === this.generation_) {
        this.status_ = 'unavailable';
      }
    } finally {
      if (this.isConnected && generation === this.generation_) {
        this.setBusy_(false);
      }
    }
  }

  protected onSelectionChange_(event: Event) {
    const checkbox = event.currentTarget as HTMLElement & {checked: boolean};
    const id = checkbox.dataset['id'];
    const entry = this.entries_.find(entry => entry.id === id);
    if (!entry || !this.canSelect_(entry)) {
      return;
    }
    this.selected_ = checkbox.checked ?
        [...new Set([...this.selected_, entry.id])] :
        this.selected_.filter(selected => selected !== entry.id);
  }

  protected canSelect_(entry: ArcExtensionEntry): boolean {
    return !this.busy_ && !this.disabled && this.targetReady_ &&
        !entry.alreadyInstalled && entry.route !== 'unsupported';
  }

  protected canInstall_(): boolean {
    return !this.busy_ && !this.disabled && this.targetReady_ &&
        !!this.token_ && this.selected_.length > 0;
  }

  protected async onInstallSelectedClick_() {
    if (!this.canInstall_()) {
      return;
    }
    const generation = ++this.generation_;
    const ids = [...this.selected_];
    this.status_ = 'installing';
    this.setBusy_(true);
    try {
      // One native prompt at a time. Stop at cancellation/failure, retaining
      // earlier explicitly confirmed, complete installations.
      for (const id of ids) {
        const result = await sendWithPromise<ArcExtensionInstallResponse>(
            'ahoiArcExtensionInstall', this.token_, id);
        if (!this.isConnected || generation !== this.generation_) {
          return;
        }
        if (result.status !== 'installed' &&
            result.status !== 'alreadyInstalled') {
          this.status_ = result.status;
          return;
        }
        this.entries_ = this.entries_.map(entry => entry.id === id ?
            {...entry, alreadyInstalled: true} : entry);
        this.selected_ = this.selected_.filter(selected => selected !== id);
      }
      this.status_ = 'done';
    } catch {
      if (this.isConnected && generation === this.generation_) {
        this.status_ = 'failed';
      }
    } finally {
      if (this.isConnected && generation === this.generation_) {
        this.setBusy_(false);
      }
    }
  }

  protected async onClassicClick_() {
    if (this.busy_ || this.disabled || !this.classicAvailable_) {
      return;
    }
    const generation = ++this.generation_;
    this.setBusy_(true);
    try {
      const result = await sendWithPromise<ArcExtensionInstallResponse>(
          'ahoiArcExtensionClassic');
      if (this.isConnected && generation === this.generation_) {
        this.status_ = result.status;
      }
    } catch {
      if (this.isConnected && generation === this.generation_) {
        this.status_ = 'failed';
      }
    } finally {
      if (this.isConnected && generation === this.generation_) {
        this.setBusy_(false);
      }
    }
  }

  protected text_(de: string, en: string): string {
    return document.documentElement.lang.startsWith('de') ? de : en;
  }

  protected entryStatus_(entry: ArcExtensionEntry): string {
    if (entry.alreadyInstalled) {
      return this.text_('Bereits in diesem Ahoi-Profil installiert',
                        'Already installed in this Ahoi profile');
    }
    const reason = entry.unavailableReason;
    if (reason === 'manifestV2') {
      return this.text_('Manifest V2 wird nicht unterstützt',
                        'Manifest V2 is not supported');
    }
    if (reason === 'formerClassic') {
      return this.text_(
          'Historisches Store-Paket. Nutze den Classic-Einstieg unten.',
          'Historical Store package. Use the Classic action below.');
    }
    if (reason === 'incompatible') {
      return this.text_('Benötigt eine neuere Chromium-Version',
                        'Requires a newer Chromium version');
    }
    if (reason) {
      return this.text_('Quelle oder Paketidentität nicht verfügbar/verifiziert',
                        'Source or package identity unavailable/unverified');
    }
    return entry.route === 'pinnedClassic' ? 'Official GitHub release' :
                                           'Chrome Web Store';
  }

  protected statusText_(): string {
    switch (this.status_) {
      case 'discovering':
        return this.text_('Arc-Erweiterungen werden gelesen…',
                          'Reading Arc extensions…');
      case 'ok':
        return this.entries_.length ?
            this.text_('Wähle die Erweiterungen, die du installieren möchtest.',
                        'Select the extensions you want to install.') :
            this.text_('Keine Nutzererweiterungen in den gewählten Arc-Profilen.',
                        'No user extensions in the selected Arc profiles.');
      case 'installing':
        return this.text_('Bitte Chromiums Berechtigungsdialog bestätigen.',
                          'Please confirm Chromium’s permission dialog.');
      case 'done':
        return this.text_('Ausgewählte Erweiterungen wurden installiert.',
                          'Selected extensions were installed.');
      case 'cancelled':
        return this.text_('Abgebrochen. Bereits bestätigte Installationen bleiben erhalten.',
                          'Cancelled. Previously confirmed installations are retained.');
      case 'sourceInUse':
        return this.text_('Beende Arc vollständig und lade die Auswahl erneut.',
                          'Quit Arc completely and reload the selection.');
      case 'staleSelection':
        return this.text_('Arc hat sich geändert. Lade die Auswahl erneut.',
                          'Arc has changed. Reload the selection.');
      case 'confirmationRequired':
        return this.text_('Classic im geöffneten Installationsdialog bestätigen. Danach die Auswahl aktualisieren.',
                          'Confirm Classic in its installation dialog. Then refresh the selection.');
      case 'alreadyInstalled':
        return this.text_('Bereits in diesem Ahoi-Profil installiert.',
                          'Already installed in this Ahoi profile.');
      case 'blockedByPolicy':
        return this.text_('Diese Installation wird durch eine Richtlinie verhindert.',
                          'A policy prevents this installation.');
      case 'failed':
        return this.text_('Installation fehlgeschlagen. Bereits bestätigte Installationen bleiben erhalten.',
                          'Installation failed. Previously confirmed installations are retained.');
      case 'invalidMetadata':
      case 'unavailable':
        return this.text_('Die Erweiterungsauswahl ist derzeit nicht verfügbar.',
                          'Extension selection is currently unavailable.');
      case 'targetUnavailable':
        return this.text_('Die Erweiterungsverwaltung dieses Profils ist noch nicht bereit. Bitte aktualisieren.',
                          'This profile’s extension manager is not ready yet. Please refresh.');
      default:
        return '';
    }
  }

  private setBusy_(busy: boolean) {
    this.busy_ = busy;
    this.fire('ahoi-arc-extension-busy-changed', {busy});
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-arc-extension-section':
        SettingsAhoiArcExtensionSectionElement;
  }
}

customElements.define(SettingsAhoiArcExtensionSectionElement.is,
                      SettingsAhoiArcExtensionSectionElement);
