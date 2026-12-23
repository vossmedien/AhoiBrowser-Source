// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Response and draft shapes exchanged between the Ahoi settings page and its
// C++ handler (split from ahoi_page.ts, source line budget).

export interface RemoteControlStatusResponse {
  action: string;
  prerequisite: string;
  syncEnabled: boolean;
  cloudKitAvailable: boolean;
  syncStatusLabel?: string;
  canPair: boolean;
  canEnable: boolean;
  enabled: boolean;
  approvedDeviceIds: string[];
}

export interface BrowserSettingsSyncStatusResponse {
  action: string;
  selection: 'none'|'some'|'all';
  supportedCount: number;
  selectedCount: number;
  canChange: boolean;
  syncEnabled: boolean;
}

export interface PortableExportOptionsResponse {
  available: boolean;
  workspaces: Array<{id: string, name: string}>;
  labels: {
    title: string,
    description: string,
    temporary: string,
    archives: string,
    prepare: string,
    save: string,
    unencrypted: string,
    workspaces: string,
    pages: string,
    splits: string,
    archivesCount: string,
    excluded: string,
    saved: string,
    cancelled: string,
    failed: string,
    importFile: string,
    importReady: string,
    importFailed: string,
    importNew: string,
    importIdentical: string,
    importConflict: string,
    importDestination: string,
    importTargetUnavailable: string,
    importCommit: string,
    importSelectionHint: string,
    imported: string,
    noChanges: string,
    importChanged: string,
    importCommitFailed: string,
  };
}

export interface PortableExportPreviewResponse {
  status: 'ready'|'blocked';
  token?: string;
  bytes?: number;
  workspaces?: number;
  pages?: number;
  splits?: number;
  archives?: number;
  excluded?: number;
}

export interface PortableImportPreviewResponse {
  status: 'preview'|'failed'|'cancelled'|'targetUnavailable'|
      'imported'|'noChanges'|'conflict'|'commitFailed';
  token?: string;
  canImport?: boolean;
  workspaces?: Array<{
    id: string,
    name: string,
    destination: 'new'|'identical'|'conflict',
  }>;
  pages?: number;
  splits?: number;
  archives?: number;
  newItems?: number;
  identicalItems?: number;
  conflictingItems?: number;
}

export interface SyncControlsStatusResponse {
  action: 'requested'|'blocked'|'';
  statusLabel: string;
  syncEnabled: boolean;
  providerAvailable: boolean;
  keySetupIssue: string;
  localStoreIssue: string;
  accountTransitionPending: boolean;
  zoneRecoveryPending: boolean;
  canSyncNow: boolean;
  canRetryKey: boolean;
  canRetainLocalStore: boolean;
  canChangeExtensionConsent: boolean;
  extensionSetupEnabled: boolean;
  extensionSettingsEnabled: boolean;
  bookmarkSyncEnabled: boolean;
  canChangeBookmarkConsent: boolean;
  bookmarkIssueLabel: string;
  extensionResults: Array<{
    id: string,
    status: string,
    canRetry: boolean,
    needsConfirmation: boolean,
  }>;
  labels: {
    details: string,
    livePreview: string,
    livePreviewHint: string,
    syncNow: string,
    retryKey: string,
    extensions: string,
    extensionSetup: string,
    extensionSettings: string,
    extensionSettingsHint: string,
    bookmarks: string,
    bookmarkConsentHint: string,
    bookmarkStopHint: string,
    approveBookmarks: string,
    stopBookmarks: string,
    retryExtension: string,
    reviewExtension: string,
    recovery: string,
    accountRecoveryHint: string,
    uploadLocal: string,
    withoutUpload: string,
    recoverZone: string,
    retainLocalStore: string,
    retainLocalStoreHint: string,
  };
}

export type LinkRoutingMode = 'normal_tab'|'quick_window';

export interface LinkRoutingRule {
  id: string;
  enabled: boolean;
  host: string;
  includeSubdomains: boolean;
  path: string;
  target: string;
  mode: LinkRoutingMode;
  targetAvailable: boolean;
  targetName: string;
}

export interface LinkRoutingStatusResponse {
  available: boolean;
  canChange: boolean;
  enabled: boolean;
  rules: LinkRoutingRule[];
  defaultRoute: {target: string, mode: LinkRoutingMode, targetAvailable: boolean};
  workspaces: Array<{id: string, name: string, separated: boolean}>;
  action: 'saved'|'invalid'|'blocked'|'';
  error: string;
  errorLabel: string;
  labels: {
    title: string,
    description: string,
    enabled: string,
    rules: string,
    noRules: string,
    ruleEnabled: string,
    host: string,
    hostPortHint: string,
    includeSubdomains: string,
    path: string,
    target: string,
    mode: string,
    normalTab: string,
    quickWindow: string,
    add: string,
    delete: string,
    moveUp: string,
    moveDown: string,
    reset: string,
    resetHint: string,
    resetConfirm: string,
    defaultRoute: string,
    defaultRouteHint: string,
    lastActive: string,
    unavailableTarget: string,
    separated: string,
    example: string,
    examplePlaceholder: string,
    rememberHint: string,
    saved: string,
  };
}

// Clean copied links, the command bar's calculator, `*.new` shortcuts and
// !bangs, and its "search first" choice; ahoiSetQuickAnswerSetting takes one
// of these keys.
export type QuickAnswerSwitchKey =
    'cleanLinks'|'calculator'|'newDocuments'|'bangs'|'searchFirst';

export interface QuickAnswerStatusResponse {
  cleanLinks: {enabled: boolean, canChange: boolean};
  calculator: {enabled: boolean, canChange: boolean};
  newDocuments: {enabled: boolean, canChange: boolean};
  bangs: {enabled: boolean, canChange: boolean};
  searchFirst: {enabled: boolean, canChange: boolean};
  labels: {
    title: string,
    cleanLinks: string,
    cleanLinksDescription: string,
    calculator: string,
    calculatorDescription: string,
    newDocuments: string,
    newDocumentsDescription: string,
    bangs: string,
    bangsDescription: string,
    searchFirst: string,
    searchFirstDescription: string,
  };
}

// The sidebar and navigation switches (#109, #110): the same prefs as the
// Space menu's "Ansicht ›"; ahoiSetViewSwitch takes a row's key.
export interface ViewSwitchRow {
  key: string;
  icon: string;
  label: string;
  enabled: boolean;
  canChange: boolean;
}

// "Bewegung des Hintergrunds" (#120); ahoiSetBackgroundMotion takes a value.
export interface BackgroundMotionStatusResponse {
  label: string;
  description: string;
  value: number;
  canChange: boolean;
  levels: Array<{value: number, label: string, help: string}>;
}

export interface ViewSwitchStatusResponse {
  groups: Array<{id: string, title: string, switches: ViewSwitchRow[]}>;
}

// The Link-Peek switches; ahoiSetPeekSetting takes one of these keys.
export type PeekSwitchKey = 'shiftClick'|'savedPages';

// The bundled uBlock Origin (V2); the handler sends every text.
export type UboBundledStateKey = 'notApplicable'|'installing'|'installed'|
    'userRemoved'|'missing'|'rejected'|'failed'|'conflict';

export interface UboStatusResponse {
  available: boolean;
  state: UboBundledStateKey;
  stateText: string;
  isError: boolean;
  canRestore: boolean;
  liteInstalled: boolean;
  version?: string;
  labels: {
    title: string,
    description: string,
    restore: string,
    lite: string,
  };
}

export interface PeekStatusResponse {
  shiftClick: {enabled: boolean, canChange: boolean};
  savedPages: {enabled: boolean, canChange: boolean};
  labels: {
    title: string,
    shiftClick: string,
    shiftClickDescription: string,
    savedPages: string,
    savedPagesDescription: string,
  };
}

// The Safari handoff lists; ahoiRemoveMediaHandoffSite takes one of these
// keys and a listed site.
export type MediaHandoffListKey = 'safari'|'noNotice';

export interface MediaHandoffStatusResponse {
  safari: string[];
  noNotice: string[];
  labels: {
    title: string,
    description: string,
    safari: string,
    noNotice: string,
    empty: string,
    remove: string,
  };
}

export interface ShortcutCommandItem {
  id: string;
  category: string;
  categoryLabel: string;
  title: string;
  keys: string[];
  defaultKeys: string[];
  customized: boolean;
  rebindable: boolean;
  // A helper line for commands whose key behaves differently ('' if none).
  hint: string;
}

export interface GuideShortcutItem {
  id: string;
  title: string;
  keys: string[];
}

export interface GuideChapter {
  id: string;
  title: string;
  description: string;
  shortcuts: GuideShortcutItem[];
}

export interface ShortcutLabels {
  title: string;
  description: string;
  search: string;
  change: string;
  recording: string;
  unbind: string;
  reset: string;
  resetAll: string;
  none: string;
  fixed: string;
  customized: string;
  defaultIs: string;
  noMatch: string;
  guideTitle: string;
  guideDescription: string;
  guideSearch: string;
  guideNoMatch: string;
  guideShortcuts: string;
  guideReopen: string;
}

export interface ShortcutStatusResponse {
  labels: ShortcutLabels;
  guide: GuideChapter[];
  commands: ShortcutCommandItem[];
  canChange: boolean;
  action: string;
  errorLabel: string;
}

export interface LinkRoutingExampleResponse {
  status: 'empty'|'invalidUrl'|'notRoutable'|'disabled'|'routed'|'needsChoice';
  ruleIndex: number;
  allPorts: boolean;
  ruleId: string;
  targetId: string;
  text: string;
}

export interface LinkRoutingDraft {
  host: string;
  includeSubdomains: boolean;
  path: string;
  target: string;
  mode: LinkRoutingMode;
}

// Website groups of the open tabs (ahoi_site_groups.ts).
export interface SiteGroupRule {
  id: string;
  name: string;
  domains: string;
  color: string;
  enabled: boolean;
  base: boolean;
  // Empty: every Workspace.
  spaces: string[];
}

export interface SiteGroupsStatusResponse {
  enabled: boolean;
  canChange: boolean;
  threshold: number;
  rules: SiteGroupRule[];
  colors: Array<{id: string, name: string}>;
  workspaces: Array<{id: string, name: string}>;
  error: string;
  errorLabel: string;
  labels: {
    title: string,
    enabled: string,
    enabledHint: string,
    threshold: string,
    thresholdOff: string,
    thresholdFrom: string,
    rules: string,
    active: string,
    base: string,
    name: string,
    domains: string,
    color: string,
    spaces: string,
    allSpaces: string,
    add: string,
    moveUp: string,
    moveDown: string,
    remove: string,
    restore: string,
    restoreHint: string,
  };
}

// Local browser control endpoint (ACP/1). The token is only present in the
// response that minted it; every later status omits it.
export interface ControlAuditRow {
  ts?: string;
  client?: string;
  method?: string;
  result?: string;
}

export interface ControlStatusResponse {
  action: string;
  enabled: boolean;
  silentExtensionInstall: boolean;
  running: boolean;
  connectedClients: number;
  socketPath: string;
  tokenCount: number;
  scopes: string[];
  auditPath: string;
  audit: ControlAuditRow[];
  status?: string;
  token?: string;
  error?: string;
}
