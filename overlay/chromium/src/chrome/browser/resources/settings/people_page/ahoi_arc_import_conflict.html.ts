// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {arcConflictText} from './ahoi_arc_import_conflict.js';
import type {SettingsAhoiArcImportConflictElement} from './ahoi_arc_import_conflict.js';

export function getHtml(this: SettingsAhoiArcImportConflictElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
    ${this.preservedItems !== 0 ? html`
      <div id="ahoiArcConflictNotice" class="notice" role="note">
        ${arcConflictText(
            this.isReplacing_() ? 'ahoiArcImportReplaceSelected' :
                                  'ahoiArcImportPreservedNotice',
            this.preservedItems)}
      </div>
      ${this.isReplacing_() ? html`
        <cr-button id="ahoiArcMergeAgain" ?disabled="${this.disabled}"
            @click="${this.onMergeClick_}">
          ${arcConflictText('ahoiArcImportMergeButton')}
        </cr-button>
      ` : html`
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
    ` : ''}
<!--_html_template_end_-->`;
  // clang-format on
}
