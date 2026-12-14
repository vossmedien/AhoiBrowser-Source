// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Shared fixtures for ahoi_arc_import_section_test.ts.

import type {BrowserProfile, ImportDataBrowserProxy} from 'chrome://settings/lazy_load.js';
import {TestBrowserProxy} from 'chrome://webui-test/test_browser_proxy.js';

export type ArcImportStage = 'idle'|'discovering'|'preview'|'committing'|
    'recovering'|'recovered'|'sourceInUse'|'done'|'error';

export interface ArcImportStatsFixture {
  sourceWorkspaces: number;
  sourceItems: number;
  workspaces: number;
  folders: number;
  pages: number;
  splits: number;
  degradedSplits: number;
  topApps: number;
  unsafeUrls: number;
  unsupportedItems: number;
  unreachableItems: number;
  deduplicatedWorkspaces: number;
  deduplicatedItems: number;
  deduplicatedSplits: number;
}

export interface MutableArcImportSection extends HTMLElement {
  arcImportStage_: ArcImportStage;
  arcImportPreview_: object|null;
  arcImportResult_: object|null;
  arcSelectedProfiles_: string[];
  arcSeparatedProfiles_: string[];
  requestUpdate(): void;
  updateComplete: Promise<boolean>;
}

export class TestImportDataBrowserProxy extends TestBrowserProxy implements
    ImportDataBrowserProxy {
  constructor(private readonly profiles_: BrowserProfile[]) {
    super([
      'initializeImportDialog',
      'importFromBookmarksFile',
      'importData',
    ]);
  }

  initializeImportDialog() {
    this.methodCalled('initializeImportDialog');
    return Promise.resolve(this.profiles_.slice());
  }

  importFromBookmarksFile() {
    this.methodCalled('importFromBookmarksFile');
  }

  openFullDiskAccessSettings() {}

  importData(index: number, types: {[type: string]: boolean}) {
    this.methodCalled('importData', [index, types]);
  }
}

export const standardProfiles: BrowserProfile[] = [
  {
    autofillFormData: true,
    favorites: true,
    history: true,
    index: 0,
    name: 'Mozilla Firefox',
    passwords: true,
    profileName: '',
    search: true,
  },
  {
    ahoiImportKind: 'arc',
    available: true,
    autofillFormData: false,
    disabledReason: '',
    favorites: true,
    history: false,
    index: 1,
    name: 'Arc',
    passwords: false,
    present: true,
    profileName: '',
    search: false,
  },
  {
    autofillFormData: false,
    favorites: true,
    history: false,
    index: 2,
    name: 'Bookmarks HTML File',
    passwords: false,
    profileName: '',
    search: false,
  },
];

export const stats: ArcImportStatsFixture = {
  sourceWorkspaces: 2,
  sourceItems: 12,
  workspaces: 2,
  folders: 3,
  pages: 5,
  splits: 0,
  degradedSplits: 1,
  topApps: 0,
  unsafeUrls: 2,
  unsupportedItems: 1,
  unreachableItems: 4,
  deduplicatedWorkspaces: 1,
  deduplicatedItems: 2,
  deduplicatedSplits: 1,
};

export function preview(splits: number) {
  return {
    alreadyImported: false,
    conflictingWorkspaces: 1,
    profiles: ['Default'],
    snapshotToken: 'fixture-token-without-source-data',
    sourceInUse: false,
    stats: {...stats, splits},
    status: 'ok',
    targetWorkspaces: ['Imported workspace'],
  };
}
