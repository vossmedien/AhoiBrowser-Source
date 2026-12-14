// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

import './ahoi_arc_import_conflict.js';

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {ARC_REPLACE_POLICY, arcConflictText, arcPreservedItems, arcReplacedItems} from './ahoi_arc_import_conflict.js';
import type {SettingsAhoiArcImportSectionElement} from './ahoi_arc_import_section.js';

export function getHtml(this: SettingsAhoiArcImportSectionElement) {
  return html`<!--_html_template_start_-->
    <section id="ahoiArcImportSurface"
        aria-labelledby="ahoiArcImportHeading">
      <div id="ahoiArcImportHeading" class="section-title">
        $i18n{ahoiArcImportTitle}
      </div>
      ${
      this.arcImportStage_ !== 'done' ? html`
        <div class="secondary">$i18n{ahoiArcImportDescription}</div>
        <cr-button id="ahoiArcDiscover" class="action-button"
            ?disabled="${this.isArcBusy_()}"
            @click="${this.onArcDiscoverClick_}">
          $i18n{ahoiArcImportDiscover}
        </cr-button>
      ` :
                                        ''}

      <div id="ahoiArcImportStatus" class="status"
          role="status" aria-live="polite">
        ${this.arcStatusText_()}
      </div>

      <section id="ahoiArcLiveMirror" class="mirror"
          aria-labelledby="ahoiArcMirrorHeading">
        <div id="ahoiArcMirrorHeading" class="subheading">
          ${this.arcMirrorText_('ahoiArcMirrorHeading')}
        </div>
        <cr-checkbox id="ahoiArcMirrorToggle" class="arc-import-checkbox"
            .checked="${this.arcMirrorEnabled_}"
            ?disabled="${this.arcMirrorBusy_}"
            @change="${this.onArcMirrorChange_}">
          ${this.arcMirrorText_('ahoiArcMirrorLabel')}
        </cr-checkbox>
        <div class="secondary">${this.arcMirrorText_('ahoiArcMirrorDescription')}</div>
        <div id="ahoiArcMirrorStatus" class="secondary"
            role="status" aria-live="polite">
          ${this.arcMirrorStatusText_()}
        </div>
      </section>

      ${
      this.showArcRecovery_() ? html`
        <section class="warning recovery" aria-labelledby="ahoiArcRecoveryNotice">
          <div id="ahoiArcRecoveryNotice" class="secondary">
            $i18n{ahoiArcImportRecoveryNotice}
          </div>
          <cr-button id="ahoiArcRecover"
              aria-describedby="ahoiArcRecoveryNotice"
              ?disabled="${this.isArcBusy_()}"
              @click="${this.onArcRecoverClick_}">
            $i18n{ahoiArcImportRecover}
          </cr-button>
          ${this.showArcDismissFailedImport_() ? html`
            ${this.arcMirrorEnabled_ || this.arcMirrorBusy_ ? html`
              <div id="ahoiArcDismissMirrorNotice" class="secondary">
                ${this.arcRecoveryText_('ahoiArcImportDismissMirrorNotice')}
              </div>
            ` : ''}
            <cr-checkbox id="ahoiArcDismissFailedImportConfirm"
                class="arc-import-checkbox"
                .checked="${this.arcDismissFailedImportConfirmed_}"
                ?disabled="${this.isArcBusy_() || this.arcMirrorEnabled_ ||
                    this.arcMirrorBusy_}"
                @change="${this.onArcDismissFailedImportConfirmChange_}">
              ${this.arcRecoveryText_(
                  'ahoiArcImportDismissFailedImportConfirm')}
            </cr-checkbox>
            <cr-button id="ahoiArcDismissFailedImport"
                aria-describedby="ahoiArcRecoveryNotice"
                ?disabled="${this.isArcBusy_() || this.arcMirrorEnabled_ ||
                    this.arcMirrorBusy_ || !this.arcDismissFailedImportConfirmed_}"
                @click="${this.onArcDismissFailedImportClick_}">
              ${this.arcRecoveryText_('ahoiArcImportDismissFailedImport')}
            </cr-button>
          ` : ''}
        </section>
      ` :
                                ''}

      ${
      this.arcImportStage_ === 'sourceInUse' ? html`
        <div class="warning" role="alert">
          <div>$i18n{ahoiArcImportCloseArcTitle}</div>
          <div class="secondary">$i18n{ahoiArcImportCloseArcSublabel}</div>
        </div>
      ` :
                                               ''}

      ${
      this.arcImportPreview_ && this.arcImportStage_ === 'preview' ?
          html`
        <section class="preview" aria-labelledby="ahoiArcPreviewHeading">
          <div id="ahoiArcPreviewHeading" class="subheading">
            $i18n{ahoiArcImportPreview}
          </div>
          <ul class="counts">
            <li><span class="count-label">$i18n{ahoiArcImportWorkspaces}</span>
              <span class="count-value">
                ${this.arcImportPreview_.stats.workspaces}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportFolders}</span>
              <span class="count-value">
                ${this.arcImportPreview_.stats.folders}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportPages}</span>
              <span class="count-value">
                ${this.arcImportPreview_.stats.pages}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportSplits}</span>
              <span class="count-value">
                ${this.arcImportPreview_.stats.splits}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportDegradations}</span>
              <span class="count-value">
                ${this.arcImportPreview_.stats.degradedSplits}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportExcluded}</span>
              <span class="count-value">
                ${this.excludedItemCount_(this.arcImportPreview_.stats)}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportDeduplicated}</span>
              <span class="count-value">
                ${this.deduplicatedItemCount_(this.arcImportPreview_.stats)}
              </span></li>
          </ul>

          <div class="subheading">$i18n{ahoiArcImportTargets}</div>
          <ul class="targets">
            ${
              this.arcImportPreview_.targetWorkspaces.map(
                  workspace => html`<li>${workspace}</li>`)}
          </ul>

          <fieldset class="options">
            <legend>$i18n{ahoiArcImportProfiles}</legend>
            ${this.arcImportPreview_.profiles.map(profile => html`
              <cr-checkbox class="arc-import-checkbox"
                  data-profile="${profile}"
                  .checked="${this.arcSelectedProfiles_.includes(profile)}"
                  ?disabled="${this.isArcBusy_()}"
                  @change="${this.onArcProfileChange_}">
                ${profile}
              </cr-checkbox>
            `)}
          </fieldset>

          ${
              this.arcProfiles_().length > 0 ? html`
            <fieldset id="ahoiArcSeparatedProfiles" class="options">
              <legend>${this.arcSeparatedLegend_()}</legend>
              ${this.arcProfiles_().map(profile => html`
                <cr-checkbox class="arc-import-checkbox arc-separated-profile"
                    data-arc-profile="${profile.name}"
                    .checked="${
                  this.arcSeparatedProfiles_.includes(profile.name)}"
                    ?disabled="${this.isArcBusy_()}"
                    @change="${this.onArcSeparatedProfileChange_}">
                  <div>${this.arcSeparatedLabel_()}</div>
                  <div class="secondary">
                    ${this.arcSeparatedDetail_(profile)}
                  </div>
                </cr-checkbox>
              `)}
            </fieldset>
          ` :
                                               ''}

          <fieldset class="options">
            <legend>$i18n{ahoiArcImportCategories}</legend>
            <cr-checkbox id="ahoiArcImportSidebar"
                class="arc-import-checkbox"
                .checked="${this.arcImportSidebar_}"
                ?disabled="${this.isArcBusy_()}"
                @change="${this.onArcImportSidebarChange_}">
              $i18n{ahoiArcImportSidebarCategory}
            </cr-checkbox>
            ${
              this.showArcHistory_() ? html`
              <cr-checkbox id="ahoiArcImportHistory"
                  class="arc-import-checkbox"
                  .checked="${this.arcImportHistory_}"
                  ?disabled="${this.isArcBusy_()}"
                  @change="${this.onArcImportHistoryChange_}">
                ${this.arcHistoryText_('ahoiArcImportHistoryCategory')}
              </cr-checkbox>
            ` :
                                       ''}
            ${
              this.arcImportPreview_.stats.splits > 0 ? html`
              <cr-checkbox id="ahoiArcReconstructSplits"
                  class="arc-import-checkbox"
                  .checked="${this.arcReconstructSplits_}"
                  ?disabled="${this.isArcBusy_()}"
                  @change="${this.onArcReconstructSplitsChange_}">
                $i18n{ahoiArcImportSplitCategory}
              </cr-checkbox>
            ` :
                                                        ''}
            ${
              this.showArcFoldersAsWorkspaces_() ? html`
              <cr-checkbox id="ahoiArcFoldersAsWorkspaces"
                  class="arc-import-checkbox"
                  .checked="${this.arcFoldersAsWorkspaces_}"
                  ?disabled="${this.isArcBusy_()}"
                  @change="${this.onArcFoldersAsWorkspacesChange_}">
                ${this.arcFoldersAsWorkspacesLabel_()}
              </cr-checkbox>
            ` :
                                                   ''}
          </fieldset>

          <settings-ahoi-arc-import-conflict id="ahoiArcImportConflict"
              .preservedItems="${
              arcPreservedItems(this.arcImportPreview_.stats)}"
              .snapshotToken="${this.arcImportPreview_.snapshotToken}"
              .value="${this.arcConflictPolicy_}"
              ?disabled="${this.isArcBusy_()}"
              @change="${this.onArcConflictPolicyChange_}">
          </settings-ahoi-arc-import-conflict>
          <div id="ahoiArcConflictPolicyOptions"
              ?hidden="${this.arcConflictPolicy_ === ARC_REPLACE_POLICY}">
            <label class="select-label" for="ahoiArcConflictPolicy">
              $i18n{ahoiArcImportConflicts}
            </label>
            <select id="ahoiArcConflictPolicy" class="md-select"
                .value="${this.arcConflictPolicy_}"
                ?disabled="${this.isArcBusy_()}"
                @change="${this.onArcConflictPolicyChange_}">
              <option value="rename">$i18n{ahoiArcImportConflictRename}</option>
              <option value="skip">$i18n{ahoiArcImportConflictSkip}</option>
              <option value="merge">$i18n{ahoiArcImportConflictMerge}</option>
            </select>
            <div class="secondary">
              $i18n{ahoiArcImportConflictCount}
              ${this.arcImportPreview_.conflictingWorkspaces}
            </div>
          </div>

          <div class="exclusions" role="note">
            <div>$i18n{ahoiArcImportPrivacyTitle}</div>
            <div class="secondary">${this.arcPrivacySublabel_()}</div>
          </div>
          <div id="ahoiArcBackupNotice" class="secondary backup-notice"
              role="note">
            $i18n{ahoiArcImportBackupConfirmation}
          </div>
          <cr-button id="ahoiArcCommit" class="action-button"
              aria-describedby="ahoiArcBackupNotice"
              ?disabled="${!this.canCommitArcImport_()}"
              @click="${this.onArcCommitClick_}">
            $i18n{ahoiArcImportCommit}
          </cr-button>
        </section>
      ` :
          ''}

      ${
      this.arcImportPreview_?.status === 'ok' &&
              this.arcSelectedProfiles_.length > 0 ? html`
        <settings-ahoi-arc-extension-section
            .profiles="${this.arcSelectedProfiles_}"
            .disabled="${this.isArcDataBusy_()}"
            @ahoi-arc-extension-busy-changed="${
                this.onAhoiArcExtensionBusyChanged_}">
        </settings-ahoi-arc-extension-section>
      ` :
                                                  ''}

      ${
      this.arcImportStage_ === 'done' && this.arcImportResult_ &&
              (this.arcImportResult_.status === 'ok' ||
               arcPreservedItems(this.arcImportResult_.stats) > 0) ?
          html`
        <section class="result" aria-label="${this.arcStatusText_()}">
          <ul class="counts result-counts">
            <li><span class="count-label">$i18n{ahoiArcImportWorkspaces}</span>
              <span id="ahoiArcResultWorkspaces" class="count-value">
                ${this.arcImportResult_.stats.workspaces}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportFolders}</span>
              <span class="count-value">
                ${this.arcImportResult_.stats.folders}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportPages}</span>
              <span class="count-value">
                ${this.arcImportResult_.stats.pages}
              </span></li>
            <li>
              <span class="count-label">
                $i18n{ahoiArcImportResultSkippedWorkspaces}
              </span>
              <span id="ahoiArcResultSkipped" class="count-value">
                ${this.arcImportResult_.skippedWorkspaces}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportDegradations}</span>
              <span id="ahoiArcResultDegraded" class="count-value">
                ${this.arcImportResult_.stats.degradedSplits}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportExcluded}</span>
              <span id="ahoiArcResultExcluded" class="count-value">
                ${this.excludedItemCount_(this.arcImportResult_.stats)}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportDeduplicated}</span>
              <span id="ahoiArcResultDeduplicated" class="count-value">
                ${this.deduplicatedItemCount_(this.arcImportResult_.stats)}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportResultSplits}</span>
              <span class="count-value">
                ${this.arcImportResult_.reconstructedSplits}
              </span></li>
            <li><span class="count-label">$i18n{ahoiArcImportResultFourPane}</span>
              <span id="ahoiArcResultFourPane" class="count-value">
                ${this.arcImportResult_.approximatedFourPaneRatios}
              </span></li>
            ${
              arcPreservedItems(this.arcImportResult_.stats) > 0 ? html`
            <li><span class="count-label">
                ${arcConflictText('ahoiArcImportResultPreserved')}
              </span>
              <span id="ahoiArcResultPreserved" class="count-value">
                ${arcPreservedItems(this.arcImportResult_.stats)}
              </span></li>
            ` :
                                                                   ''}
            ${
              arcReplacedItems(this.arcImportResult_.stats) > 0 ? html`
            <li><span class="count-label">
                ${arcConflictText('ahoiArcImportResultReplaced')}
              </span>
              <span id="ahoiArcResultReplaced" class="count-value">
                ${arcReplacedItems(this.arcImportResult_.stats)}
              </span></li>
            ` :
                                                                  ''}
            ${
              this.showArcSeparatedResult_() ? html`
            <li><span class="count-label">
                ${this.arcSeparatedResultLabel_()}
              </span>
              <span id="ahoiArcResultSeparated" class="count-value">
                ${
                  (this.arcImportResult_.separatedWorkspaces ?? 0) +
                  (this.arcImportResult_.existingSeparatedWorkspaces ?? 0)}
              </span></li>
            ` :
                                               ''}
          </ul>
          ${
              (this.arcImportResult_.failedSeparatedWorkspaces ?? 0) > 0 ?
                  html`
            <div id="ahoiArcSeparatedFailed" class="warning" role="alert">
              ${this.arcSeparatedFailedText_()}
            </div>
          ` :
                  ''}
        </section>
      ` :
          ''}
      ${
      this.showArcHistoryResult_() ? html`
        <section class="result history-result"
            aria-label="${this.arcStatusText_()}">
          ${
              this.arcHistoryFailed_() ? html`
            <div id="ahoiArcHistoryFailure" class="warning" role="alert">
              ${this.arcHistoryFailureText_()}
            </div>
          ` :
                                         ''}
            <ul class="counts history-counts">
              <li><span class="count-label">
                ${this.arcHistoryText_('ahoiArcImportHistoryAdded')}
              </span>
              <span id="ahoiArcResultHistoryAdded" class="count-value">
                ${this.arcImportResult_!.history!.added}
              </span></li>
              <li><span class="count-label">
                ${this.arcHistoryText_('ahoiArcImportHistoryPresent')}
              </span>
              <span id="ahoiArcResultHistoryPresent" class="count-value">
                ${this.arcImportResult_!.history!.deduplicated}
              </span></li>
              <li><span class="count-label">
                ${this.arcHistoryText_('ahoiArcImportHistorySkipped')}
              </span>
              <span id="ahoiArcResultHistorySkipped" class="count-value">
                ${this.arcImportResult_!.history!.expired +
                  this.arcImportResult_!.history!.excluded}
              </span></li>
            </ul>
        </section>
      ` :
                                     ''}
    </section>
  <!--_html_template_end_-->`;
}
