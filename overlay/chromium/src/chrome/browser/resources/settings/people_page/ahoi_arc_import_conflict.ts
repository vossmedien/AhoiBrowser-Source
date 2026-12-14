// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// #132, user decision E6: a repeated Arc import merges by default. Rows of an
// earlier import that differ from Arc today stay exactly as they are and new
// Arc rows are added; nothing is deleted. Replacing those rows with the Arc
// state is only possible after the explicit confirmation dialog below. The
// element behaves like the conflict <select>: it exposes `value` (the conflict
// policy sent with the commit) and fires `change` when the user changes it.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';

import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import {css, CrLitElement, html} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';

import type {ArcImportStats} from './ahoi_arc_import_section.js';

declare module './ahoi_arc_import_section.js' {
  interface ArcImportStats {
    // Rows of an earlier import that differ from Arc today and stay as they
    // are (merge results only).
    preservedItems?: number;
    // Such rows overwritten after a confirmed replacement.
    replacedItems?: number;
  }
}

// Only the confirmation below produces this policy.
export const ARC_REPLACE_POLICY = 'replace';
// The default policy: new name collisions get a new name, kept rows stay.
const ARC_MERGE_POLICY = 'rename';

// Fallbacks until the proposed Settings strings are part of a strings patch.
// `{n}` is the number of affected rows.
const ARC_CONFLICT_FALLBACK_TEXT: {[key: string]: {de: string, en: string}} = {
  ahoiArcImportPreservedNotice: {
    de: '{n} Einträge aus einem früheren Arc-Import weichen vom aktuellen ' +
        'Arc-Stand ab. Ahoi führt zusammen: Diese Einträge bleiben, wie sie ' +
        'sind, Neues aus Arc kommt hinzu. Gelöscht wird nichts.',
    en: '{n} items from an earlier Arc import differ from Arc today. Ahoi ' +
        'merges: those items stay as they are and new items from Arc are ' +
        'added. Nothing is deleted.',
  },
  ahoiArcImportReplaceSelected: {
    de: 'Ersetzen ist ausgewählt: Bis zu {n} Einträge erhalten den ' +
        'aktuellen Arc-Stand.',
    en: 'Replace is selected: up to {n} items take Arc’s current state.',
  },
  ahoiArcImportReplaceButton: {
    de: 'Stattdessen ersetzen …',
    en: 'Replace instead…',
  },
  ahoiArcImportMergeButton: {
    de: 'Wieder zusammenführen',
    en: 'Merge instead',
  },
  ahoiArcImportReplaceTitle: {
    de: 'Früheren Arc-Import ersetzen?',
    en: 'Replace the earlier Arc import?',
  },
  // Kept rows of another kind, or below a parent deleted in Ahoi, are not
  // overwritten; the result reports the exact number.
  ahoiArcImportReplaceBody: {
    de: 'Ersetzen überschreibt bis zu {n} Einträge mit dem aktuellen ' +
        'Arc-Stand. Deine Änderungen an diesen Einträgen gehen verloren, in ' +
        'Ahoi gelöschte Einträge kommen zurück. Einträge, die es nur in Ahoi ' +
        'gibt, bleiben erhalten. Vor dem Import legt Ahoi eine Sicherung an.',
    en: 'Replacing overwrites up to {n} items with Arc’s current state. ' +
        'Your changes to those items are lost, and items deleted in Ahoi ' +
        'come back. Items that exist only in Ahoi stay. Ahoi creates a ' +
        'backup before the import.',
  },
  ahoiArcImportReplaceCancel: {
    de: 'Abbrechen',
    en: 'Cancel',
  },
  ahoiArcImportReplaceConfirm: {
    de: 'Ersetzen',
    en: 'Replace',
  },
  ahoiArcImportResultPreserved: {
    de: 'Beibehalten (weicht von Arc ab)',
    en: 'Kept (differs from Arc)',
  },
  ahoiArcImportResultReplaced: {
    de: 'Durch den Arc-Stand ersetzt',
    en: 'Replaced with Arc’s state',
  },
};

export function arcConflictText(key: string, count = 0): string {
  let text = '';
  if (loadTimeData.valueExists(key)) {
    text = loadTimeData.getString(key);
  } else {
    const fallback = ARC_CONFLICT_FALLBACK_TEXT[key];
    if (fallback) {
      text = document.documentElement.lang.startsWith('de') ? fallback.de :
                                                              fallback.en;
    }
  }
  return text.replace('{n}', String(count));
}

export function arcPreservedItems(stats?: ArcImportStats|null): number {
  return stats?.preservedItems ?? 0;
}

export function arcReplacedItems(stats?: ArcImportStats|null): number {
  return stats?.replacedItems ?? 0;
}

export class SettingsAhoiArcImportConflictElement extends CrLitElement {
  static get is() {
    return 'settings-ahoi-arc-import-conflict';
  }

  static override get styles() {
    return css`
      :host {
        display: block;
        margin-block: 12px;
      }

      :host([hidden]) {
        display: none;
      }

      .notice {
        color: var(--cr-secondary-text-color);
        margin-block-end: 8px;
      }
    `;
  }

  static override get properties() {
    return {
      preservedItems: {type: Number},
      snapshotToken: {type: String},
      value: {type: String},
      disabled: {type: Boolean},
    };
  }

  accessor preservedItems: number = 0;
  // The preview a confirmed replacement belongs to.
  accessor snapshotToken: string = '';
  accessor value: string = ARC_MERGE_POLICY;
  accessor disabled: boolean = false;
  private confirmedToken_: string = '';

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    // A confirmation holds for the one preview it was given for. A new
    // preview, or one without differing rows, falls back to merging.
    if (this.value === ARC_REPLACE_POLICY &&
        (this.preservedItems === 0 ||
         this.confirmedToken_ !== this.snapshotToken)) {
      this.setPolicy_(ARC_MERGE_POLICY);
    }
  }

  override render() {
    if (this.preservedItems === 0) {
      return html``;
    }
    const replacing = this.value === ARC_REPLACE_POLICY;
    return html`
      <div id="ahoiArcConflictNotice" class="notice" role="note">
        ${
        arcConflictText(
            replacing ? 'ahoiArcImportReplaceSelected' :
                        'ahoiArcImportPreservedNotice',
            this.preservedItems)}
      </div>
      ${
        replacing ? html`
        <cr-button id="ahoiArcMergeAgain" ?disabled="${this.disabled}"
            @click="${this.onMergeClick_}">
          ${arcConflictText('ahoiArcImportMergeButton')}
        </cr-button>
      ` :
                    html`
        <cr-button id="ahoiArcReplace" ?disabled="${this.disabled}"
            @click="${this.onReplaceClick_}">
          ${arcConflictText('ahoiArcImportReplaceButton')}
        </cr-button>
      `}
      <cr-dialog id="ahoiArcReplaceDialog">
        <div slot="title">${arcConflictText('ahoiArcImportReplaceTitle')}</div>
        <div slot="body">
          ${arcConflictText('ahoiArcImportReplaceBody', this.preservedItems)}
        </div>
        <div slot="button-container">
          <cr-button id="ahoiArcReplaceCancel" class="cancel-button"
              @click="${this.onCancelClick_}">
            ${arcConflictText('ahoiArcImportReplaceCancel')}
          </cr-button>
          <cr-button id="ahoiArcReplaceConfirm" class="action-button"
              @click="${this.onConfirmClick_}">
            ${arcConflictText('ahoiArcImportReplaceConfirm')}
          </cr-button>
        </div>
      </cr-dialog>
    `;
  }

  private getDialog_(): CrDialogElement {
    return this.shadowRoot.querySelector<CrDialogElement>(
        '#ahoiArcReplaceDialog')!;
  }

  protected onReplaceClick_() {
    if (!this.disabled) {
      this.getDialog_().showModal();
    }
  }

  protected onCancelClick_() {
    this.getDialog_().cancel();
  }

  protected onConfirmClick_() {
    this.getDialog_().close();
    if (this.disabled) {
      return;
    }
    this.confirmedToken_ = this.snapshotToken;
    this.setPolicy_(ARC_REPLACE_POLICY);
  }

  protected onMergeClick_() {
    this.setPolicy_(ARC_MERGE_POLICY);
  }

  private setPolicy_(policy: string) {
    if (policy !== ARC_REPLACE_POLICY) {
      this.confirmedToken_ = '';
    }
    this.value = policy;
    this.dispatchEvent(new CustomEvent('change'));
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-ahoi-arc-import-conflict': SettingsAhoiArcImportConflictElement;
  }
}

customElements.define(
    SettingsAhoiArcImportConflictElement.is,
    SettingsAhoiArcImportConflictElement);
