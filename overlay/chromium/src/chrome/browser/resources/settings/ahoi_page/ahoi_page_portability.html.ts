// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAhoiPageElement} from './ahoi_page.js';

// Kept separately because export/import has its own asynchronous state and is
// deliberately independent of the surrounding advanced-settings composition.
export function getPortableWorkspaceHtml(this: SettingsAhoiPageElement) {
  return html`
    <settings-section ?hidden="${!this.portableExportOptions_}"
        page-title="${this.portableExportOptions_?.labels.title || ''}">
      <div class="section-intro cr-row first">
        <div class="flex cr-padded-text">
          <div id="ahoiPortableExportTitle" class="secondary">
            ${this.portableExportOptions_?.labels.description || ''}
          </div>
        </div>
      </div>
      <section id="ahoiPortableExport" class="portable-export-card"
          aria-labelledby="ahoiPortableExportTitle"
          aria-busy="${this.portableExportPending_}"
          ?hidden="${!this.portableExportOptions_}">
        <div class="portable-workspace-list">
          ${this.portableExportOptions_?.workspaces.map(workspace => html`
            <label class="portable-workspace-option">
              <input type="checkbox" data-workspace-id="${workspace.id}"
                  .checked="${this.portableSelectedWorkspaceIds_.includes(workspace.id)}"
                  ?disabled="${this.portableExportPending_}"
                  @change="${this.onPortableWorkspaceChange_}">
              <span>${workspace.name}</span>
            </label>`)}
        </div>
        <div class="portable-export-categories">
          <label class="portable-workspace-option">
            <input type="checkbox" .checked="${this.portableIncludeTemporary_}"
                ?disabled="${this.portableExportPending_}"
                @change="${this.onPortableTemporaryChange_}">
            <span>${this.portableExportOptions_?.labels.temporary || ''}</span>
          </label>
          <label class="portable-workspace-option">
            <input type="checkbox" .checked="${this.portableIncludeArchives_}"
                ?disabled="${this.portableExportPending_}"
                @change="${this.onPortableArchivesChange_}">
            <span>${this.portableExportOptions_?.labels.archives || ''}</span>
          </label>
        </div>
        <div class="portable-export-actions">
          <cr-button id="ahoiPortablePreview"
              ?disabled="${!this.portableExportOptions_?.available ||
                  this.portableSelectedWorkspaceIds_.length === 0 ||
                  this.portableExportPending_}"
              @click="${this.onPortablePreviewClick_}">
            ${this.portableExportOptions_?.labels.prepare || ''}
          </cr-button>
        </div>
        ${this.portableExportPreview_ ? html`
          <div class="portable-export-preview" role="status">
            <span>${this.portableExportOptions_?.labels.workspaces}:
              ${this.portableExportPreview_.workspaces}</span>
            <span>${this.portableExportOptions_?.labels.pages}:
              ${this.portableExportPreview_.pages}</span>
            <span>${this.portableExportOptions_?.labels.splits}:
              ${this.portableExportPreview_.splits}</span>
            <span>${this.portableExportOptions_?.labels.archivesCount}:
              ${this.portableExportPreview_.archives}</span>
            <span>${this.portableExportOptions_?.labels.excluded}:
              ${this.portableExportPreview_.excluded}</span>
          </div>
          <p id="ahoiPortableExportWarning" class="secondary">
            ${this.portableExportOptions_?.labels.unencrypted || ''}
          </p>
          <cr-button id="ahoiPortableSave" class="action-button"
              aria-describedby="ahoiPortableExportWarning"
              ?disabled="${this.portableExportPending_}"
              @click="${this.onPortableSaveClick_}">
            ${this.portableExportOptions_?.labels.save || ''}
          </cr-button>` : ''}
        <div class="portable-export-status secondary" role="status"
            aria-live="polite">
          ${this.portableExportStatusText_()}
        </div>
        <div class="portable-import-section">
          <cr-button id="ahoiPortableImportPreview"
              ?disabled="${this.portableImportPending_ ||
                  this.portableExportPending_}"
              @click="${this.onPortableImportClick_}">
            ${this.portableExportOptions_?.labels.importFile || ''}
          </cr-button>
          <div class="secondary" role="status" aria-live="polite">
            ${this.portableImportStatusText_()}
          </div>
          ${this.portableImportPreview_ ? html`
            <div class="portable-import-preview" role="group"
                aria-label="${this.portableExportOptions_?.labels.importDestination || ''}">
              <div>${this.portableExportOptions_?.labels.importDestination}</div>
              <p class="secondary">
                ${this.portableExportOptions_?.labels.importSelectionHint}
              </p>
              ${this.portableImportPreview_.workspaces?.map(workspace => html`
                <label class="portable-workspace-option">
                  <input type="checkbox" data-workspace-id="${workspace.id}"
                      .checked="${this.portableImportSelectedWorkspaceIds_.includes(workspace.id)}"
                      ?disabled="${this.portableImportPending_}"
                      @change="${this.onPortableImportWorkspaceChange_}">
                  <span>${workspace.name} ·
                    ${workspace.destination === 'new' ?
                        this.portableExportOptions_?.labels.importNew :
                        workspace.destination === 'identical' ?
                        this.portableExportOptions_?.labels.importIdentical :
                        this.portableExportOptions_?.labels.importConflict}</span>
                </label>`)}
              <div>${this.portableExportOptions_?.labels.pages}:
                ${this.portableImportPreview_.pages}</div>
              <div>${this.portableExportOptions_?.labels.splits}:
                ${this.portableImportPreview_.splits}</div>
              <div>${this.portableExportOptions_?.labels.archivesCount}:
                ${this.portableImportPreview_.archives}</div>
              <div>${this.portableExportOptions_?.labels.importNew}:
                ${this.portableImportPreview_.newItems}</div>
              <div>${this.portableExportOptions_?.labels.importIdentical}:
                ${this.portableImportPreview_.identicalItems}</div>
              <div>${this.portableExportOptions_?.labels.importConflict}:
                ${this.portableImportPreview_.conflictingItems}</div>
              <cr-button id="ahoiPortableImportCommit" class="action-button"
                  ?disabled="${!this.canCommitPortableImport_()}"
                  @click="${this.onPortableCommitClick_}">
                ${this.portableExportOptions_?.labels.importCommit || ''}
              </cr-button>
            </div>` : ''}
        </div>
      </section>
    </settings-section>`;
}
