import Foundation
import SwiftUI
import AhoiCloudKitSpike

public typealias CompanionRemoteCommandClock = @MainActor @Sendable () -> UInt64
public typealias CompanionRemoteCommandSleeper = @Sendable (UInt64) async -> Void

@MainActor
public final class CompanionAppModel: ObservableObject {
    @Published public internal(set) var snapshot: CompanionSnapshot = .empty
    @Published public private(set) var searchResults: [CompanionSearchResult] = []
    @Published public internal(set) var loadError: String?
    @Published public internal(set) var syncStatus: CloudKitSyncStatus?
    @Published public internal(set) var remoteControlIdentity: RemoteControlProvisioningIdentity?
    @Published public internal(set) var remoteCommandStatus: String?
    @Published public internal(set) var recentRemoteCommands: [CompanionRemoteCommandStatusItem] = []
    @Published public internal(set) var syncSafetyState = CloudKitSyncSafetyState()
    @Published public internal(set) var physicalDeletionRecoveryRequired = false
    @Published public private(set) var historyRetentionDays: Int
    @Published public internal(set) var isSyncConfigured: Bool
    @Published public internal(set) var isBookmarkSyncEnabled: Bool
    @Published public internal(set) var isBrowserSettingsSyncEnabled: Bool
    @Published public internal(set) var isExtensionSetupMetadataApproved: Bool
    @Published public internal(set) var isExtensionStorageMetadataApproved: Bool
    @Published public internal(set) var keyLifecycleStatus: CompanionKeyLifecycleStatus
    @Published public internal(set) var syncSetupIssue: CompanionSyncSetupIssue?
    @Published public internal(set) var syncVisibleEvidence: CompanionSyncVisibleEvidence?
    /// The last Workspace merge, while its one-step undo is offered.
    @Published public internal(set) var pendingWorkspaceMergeUndo: CompanionWorkspaceMergeReceipt?

    public let repository: LocalFirstRepository
    /// ADR 0011 step 4: fully separated Workspaces, each synced in its own
    /// zone and session, never merged into `snapshot`.
    public let separatedWorkspaces: SeparatedWorkspaceSyncCoordinator
    public let privateSessionLock: MobilePrivateSessionLock
    let defaults: UserDefaults
    var syncProvider: CloudKitSyncProvider?
    var syncBridge: CompanionSyncBridge?
    let syncRuntimeFactory: CompanionSyncRuntimeFactory?
    var syncActivationAuthorization: CompanionSyncRuntimeAuthorization?
    deinit { syncActivationAuthorization?.revoke() }
    let mobileSessionID: DeviceSessionID?
    let mobileDeviceName: String
    let mobileDeviceKind: DeviceKind
    var providerPrepared = false
    var commandLabels: [UUID: String] = [:]
    var syncGeneration: UInt64 = 0
    private var syncInProgress = false
    var syncRequestedWhileInProgress = false
    private var syncWaiters: [CheckedContinuation<Void, Never>] = []
    var syncRuntimeCancellation: Task<Void, Never>?
    var syncRuntimeCancellationGeneration: UInt64?
    var syncPreferenceIntentGeneration: UInt64 = 0
    var desiredSyncEnabled = false
    var syncActivationInProgress = false
    var syncActivationCompletedIntentGeneration: UInt64?
    var syncActivationWaiters: [CheckedContinuation<Void, Never>] = []
    /// At most one running and one queued event-driven pass, spaced >= 2 s.
    lazy var eventDrivenSync = EventDrivenSyncCoalescer(
        retryDelay: { [weak self] in self?.eventDrivenRetryDelay() },
        shouldRun: { [weak self] in self?.desiredSyncEnabled == true },
        pass: { [weak self] in await self?.runEventDrivenSyncPass() }
    )
    /// The library's current query; a sync refresh must not reset it to "".
    var activeSearchQuery = ""
    var localSnapshotReseedRequired = false
    var mobileSharedIntentTasks: [UUID: Task<Void, Never>] = [:]
    var mobileSharedIntentTokens: [UUID: UUID] = [:]
    var mobileSharedCaptureTask: Task<Void, Never>?
    var mobileSharedCaptureRequested = false
    /// Native shared-tab capture/projection wiring is installed (see
    /// `SharedTabWriterGate`); drives the `shared-normal-tabs-v3` declaration.
    var sharedTabNativeSupportActive = false
    var sharedTabWriterAssessment: SharedTabCapabilityReadiness.Assessment?
    var sharedTabAckRetryGeneration: UInt64?
    var browserSettingsApprovalEpoch: UInt64 = 0
    var extensionSetupMetadataEpoch: UInt64 = 0
    var extensionStorageMetadataEpoch: UInt64 = 0
    var browserSearchMutationTask: Task<Void, Never>?
    var browserSearchMutationToken: UUID?
    var remoteCommandExpiryTask: Task<Void, Never>?
    var remoteCommandExpiryGeneration: UInt64 = 0
    /// Moves the open browser tabs of a merged Workspace (see
    /// `connectWorkspaceMerges(to:)`) and returns their IDs for the undo.
    var workspaceMergeTabMover: ((WorkspaceID, WorkspaceID) -> [UUID])?
    var workspaceMergeTabRestorer: (([UUID], WorkspaceID) -> Void)?
    var workspaceMergeTabIDs: [UUID] = []
    let remoteCommandClock: CompanionRemoteCommandClock
    let remoteCommandSleeper: CompanionRemoteCommandSleeper
#if DEBUG
    var syncVisibleUITestRuntime: CompanionSyncVisibleUITestRuntime?
    /// A UI-test fixture launch replaces the whole tab population (see
    /// `loadUITestFixture`). Passive projection would append a dormant mirror
    /// for every shared page an earlier journey left in the same Simulator's
    /// store and inflate the requested tab count, so the fixture run opts out
    /// of that append step only.
    public var suppressesDormantSharedMirrorsForUITestFixture = false
#endif

    public init(
        repository: LocalFirstRepository,
        syncProvider: CloudKitSyncProvider? = nil,
        syncBridge: CompanionSyncBridge? = nil,
        syncRuntimeFactory: CompanionSyncRuntimeFactory? = nil,
        mobileSessionID: DeviceSessionID? = nil,
        mobileDeviceName: String = "Ahoi Mobile",
        mobileDeviceKind: DeviceKind = .iPhone,
        defaults: UserDefaults = .standard,
        separatedWorkspaces: SeparatedWorkspaceSyncCoordinator? = nil,
        remoteCommandClock: @escaping CompanionRemoteCommandClock = {
            UInt64(max(Date().timeIntervalSince1970 * 1_000, 0))
        },
        remoteCommandSleeper: @escaping CompanionRemoteCommandSleeper = { delay in
            guard delay > 0 else { return }
            try? await Task.sleep(for: .milliseconds(Int64(clamping: delay)))
        }
    ) {
        self.repository = repository
        self.separatedWorkspaces = separatedWorkspaces ?? SeparatedWorkspaceSyncCoordinator()
        self.defaults = defaults
        self.privateSessionLock = MobilePrivateSessionLock(defaults: defaults)
        self.syncProvider = syncProvider
        self.syncBridge = syncBridge
        self.syncRuntimeFactory = syncRuntimeFactory
        self.mobileSessionID = mobileSessionID
        self.mobileDeviceName = mobileDeviceName
        self.mobileDeviceKind = mobileDeviceKind
        self.remoteCommandClock = remoteCommandClock
        self.remoteCommandSleeper = remoteCommandSleeper
        self.isSyncConfigured = syncProvider != nil && syncBridge != nil
        self.isBookmarkSyncEnabled = defaults.bool(forKey: Self.bookmarkSyncApprovalKey)
        self.isBrowserSettingsSyncEnabled = defaults.bool(forKey: Self.browserSettingsApprovalKey)
        self.isExtensionSetupMetadataApproved = defaults.bool(forKey: Self.extensionSetupMetadataKey)
        self.isExtensionStorageMetadataApproved = defaults.bool(forKey: Self.extensionStorageMetadataKey)
        self.desiredSyncEnabled = syncProvider != nil && syncBridge != nil
        self.keyLifecycleStatus = syncProvider != nil && syncBridge != nil
            ? .ready(keyVersion: 1)
            : .disabled
        self.syncSetupIssue = nil
        self.syncVisibleEvidence = nil
        let storedRetention = defaults.integer(
            forKey: CompanionSyncPreferences.historyRetentionDaysKey
        )
        self.historyRetentionDays =
            CompanionSyncPreferences.historyRetentionChoices.contains(storedRetention)
            ? storedRetention
            : CompanionSyncPreferences.defaultHistoryRetentionDays
        bindEventDrivenSync(to: syncProvider)
#if DEBUG
        configureSyncVisibleUITestRuntimeIfRequested()
#endif
    }

    public convenience init() {
        self.init(repository: LocalFirstRepository(store: InMemoryCompanionStore()))
    }

    public var isRemoteControlAvailable: Bool {
        syncBridge?.remoteControlConfigured == true
    }

    public func load() async {
        do {
            try await repository.load()
            try await publishLocalProjection()
            loadError = nil
            syncStatus = syncProvider?.status()
            syncSafetyState = syncProvider?.safetyState() ?? .init()
            if let syncBridge {
                do {
                    remoteControlIdentity = try await syncBridge.remoteControlIdentity()
                } catch RemoteCommandSignerError.identityRevoked {
                    // Explicit command-key revocation is a stable product
                    // state, not a browser-wide load failure. Settings keeps
                    // the signer facade available only for conscious rotation.
                    remoteControlIdentity = nil
                } catch {
                    presentOperationFailure(error)
                }
            }
        } catch {
            presentOperationFailure(error)
        }
    }

    public func refreshSearch(query: String) async {
        activeSearchQuery = query
        do {
            let results = try await repository.search(query)
            // A slower, older keystroke must not replace a newer query's results.
            guard activeSearchQuery == query else { return }
            if results != searchResults { searchResults = results }
            loadError = nil
        } catch {
            presentOperationFailure(error)
        }
    }

    public func save(_ workspace: Workspace) async {
        _ = await performLocalFirstMutation({
            try await repository.upsert(workspace)
            return workspace
        }, enqueue: { committed in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(committed)
        })
    }

    public func save(_ node: TreeNode) async {
        _ = await performLocalFirstMutation({
            try await repository.upsert(node)
            return node
        }, enqueue: { committed in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(committed)
        })
    }

    @discardableResult
    public func createWorkspace(name: String, icon: String = "") async -> Workspace? {
        await performLocalFirstMutation({
            try await repository.createWorkspace(name: name, icon: icon)
        }, enqueue: { workspace in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(workspace)
        })
    }

    public func renameWorkspace(_ id: WorkspaceID, name: String) async {
        _ = await performLocalFirstMutation({
            try await repository.updateWorkspace(id, name: name)
        }, enqueue: { workspace in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(workspace)
        })
    }

    public func deleteWorkspace(_ id: WorkspaceID) async {
        _ = await performLocalFirstMutation({
            try await repository.deleteWorkspace(id)
        }, enqueue: { deletion in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(deletion.workspace)
            for node in deletion.nodes { try await bridge.enqueue(node) }
        })
    }

    @discardableResult
    public func createFolder(
        workspaceID: WorkspaceID,
        parentID: TreeNodeID? = nil,
        title: String
    ) async -> TreeNode? {
        await createNode(
            workspaceID: workspaceID,
            parentID: parentID,
            kind: .folder,
            title: title,
            url: nil
        )
    }

    @discardableResult
    public func createSavedPage(
        workspaceID: WorkspaceID,
        parentID: TreeNodeID? = nil,
        title: String,
        url: String
    ) async -> TreeNode? {
        await createNode(
            workspaceID: workspaceID,
            parentID: parentID,
            kind: .savedPage,
            title: title,
            url: url
        )
    }

    public func renameTreeNode(_ id: TreeNodeID, title: String) async {
        _ = await performLocalFirstMutation({
            try await repository.updateTreeNode(id, title: title)
        }, enqueue: { node in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(node)
        })
    }

    public func moveTreeNode(
        _ id: TreeNodeID,
        workspaceID: WorkspaceID,
        parentID: TreeNodeID?
    ) async {
        _ = await performLocalFirstMutation({
            try await repository.moveTreeNode(
                id,
                to: workspaceID,
                parentID: parentID
            )
        }, enqueue: { move in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(move.node)
            for node in move.descendants { try await bridge.enqueue(node) }
        })
    }

    public func reorderTreeNode(
        _ id: TreeNodeID,
        before successorID: TreeNodeID?
    ) async {
        _ = await performLocalFirstMutation({
            try await repository.reorderTreeNode(id, before: successorID)
        }, enqueue: { node in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(node)
        })
    }

    public func deleteTreeNode(_ id: TreeNodeID) async {
        _ = await performLocalFirstMutation({
            try await repository.deleteTreeNode(id)
        }, enqueue: { nodes in
            guard let bridge = self.syncBridge else { return }
            for node in nodes { try await bridge.enqueue(node) }
        })
    }

    public func save(_ tab: RemoteTab) async {
        _ = await performLocalFirstMutation({
            try await repository.upsert(tab)
            return tab
        }, enqueue: { committed in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueueSharedTabPresence(committed)
        })
    }

    public func recordMobileNavigation(
        title: String,
        url: String,
        transition: String = "link"
    ) async {
        guard SyncRecordTextFitting.historyURLFits(url) else { return }
        _ = await performLocalFirstMutation({
            try await repository.recordLocalHistoryVisit(
                title: title,
                url: url,
                transition: transition
            )
        }, enqueue: { visit in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(visit)
        })
    }

    public func publishMobileTab(_ tab: MobileTabRecord) async {
        _ = await reconcilePublishedMobileTabs([tab])
    }

    /// Upsert a complete captured set atomically. Missing/filtered rows never
    /// authorize a close; the explicit user close path is separate.
    @discardableResult
    public func reconcilePublishedMobileTabs(
        _ tabs: [MobileTabRecord],
        didBind: @MainActor ([UUID: TreeNode]) -> Void = { _ in }
    ) async -> [UUID: TreeNode]? {
        guard let mobileSessionID else { return nil }
        let result = await performLocalFirstMutation({
            try await repository.captureLocalMobileTabs(
                tabs, sessionID: mobileSessionID,
                deviceName: mobileDeviceName, deviceKind: mobileDeviceKind
            )
        }, didCommit: { didBind($0.bindings) },
        ignoreFailure: { $0 is CancellationError || $0 as? MobileSharedCaptureError == .deferred },
        enqueue: { result in
            guard let bridge = self.syncBridge else { return }
            try await result.outbound.enqueue(using: bridge)
        })
        return result?.bindings
    }

    public func reconcilePublishedMobileTabs(_ browser: MobileBrowserController) async {
        for pending in Array(mobileSharedIntentTasks.values) { await pending.value }
        reconcileBrowserSharedProjection(browser)
        let captured = browser.normalTabs
        _ = await reconcilePublishedMobileTabs(captured) { [weak browser] bindings in
            guard let browser else { return }
            for (runtimeID, node) in bindings {
                guard let original = captured.first(where: { $0.id == runtimeID }),
                      self.mobileSharedIntentTasks[runtimeID] == nil,
                      let current = browser.tabs.first(where: { $0.id == runtimeID && $0.mode == .normal }),
                      current.pendingSharedMutations.isEmpty,
                      original.presenceID == current.presenceID,
                      current.treeNodeID == nil || current.treeNodeID == node.id else { continue }
                _ = browser.bindTab(runtimeID, to: node)
            }
        }
    }

    public func closePublishedMobileTab(_ id: UUID) async {
        _ = await performLocalFirstMutation({
            try await repository.closeLocalMobileTab(id)
        }, enqueue: { closed in
            guard let bridge = self.syncBridge, let closed else { return }
            try await bridge.enqueueSharedTabPresence(closed)
        })
    }

#if DEBUG
    /// A UI-test fixture launch replaces the whole tab population. Presence
    /// rows that earlier journeys published for this device stay open in the
    /// store although their tabs are gone, so the fixture closes them through
    /// the product path. This tombstones the presence only; shared page nodes
    /// stay, which is why the fixture also opts out of dormant mirrors.
    public func closeAllPublishedMobileTabs() async {
        let deviceID = repository.localDeviceID
        let open = await repository.snapshot.remoteTabs.filter {
            $0.deviceID == deviceID
                && $0.context == .normal
                && $0.isOpen
                && !$0.isDeleted
        }
        for tab in open {
            await closePublishedMobileTab(tab.tabID.rawValue)
        }
    }
#endif

    public func sync() async {
#if DEBUG
        if syncVisibleUITestRuntime != nil {
            await refreshSyncVisibleUITestEvidenceIfNeeded()
            return
        }
#endif
        if syncInProgress {
            syncRequestedWhileInProgress = true
            await withCheckedContinuation { continuation in
                syncWaiters.append(continuation)
            }
            return
        }
        syncInProgress = true
        defer {
            syncInProgress = false
            let completedWaiters = syncWaiters
            syncWaiters.removeAll()
            completedWaiters.forEach { $0.resume() }
        }

        repeat {
            syncRequestedWhileInProgress = false
            await performSync()
        } while syncRequestedWhileInProgress && syncProvider != nil
    }

    private func performSync() async {
        guard let syncProvider else { return }
        guard let bridge = syncBridge else {
            loadError = CompanionL10n.string(
                "sync.configuration_missing",
                fallback: "CloudKit is not fully configured. Local data remains available."
            )
            return
        }
        let generation = syncGeneration
        do {
            await bridge.setBookmarkSyncEnabled(isBookmarkSyncEnabled)
            await bridge.setBrowserSettingsSyncEnabled(
                isBrowserSettingsSyncEnabled, epoch: browserSettingsApprovalEpoch
            )
            await bridge.setExtensionSetupMetadataApproved(
                isExtensionSetupMetadataApproved, epoch: extensionSetupMetadataEpoch
            )
            await bridge.setExtensionStorageMetadataApproved(
                isExtensionStorageMetadataApproved, epoch: extensionStorageMetadataEpoch
            )
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else { return }
            if !providerPrepared {
                try await syncProvider.prepare()
                guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                    return
                }
                try await bridge.restorePersistedRemoteCommandStates()
                guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                    return
                }
                try await bridge.enqueueLocalSnapshot()
                guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                    return
                }
                localSnapshotReseedRequired = false
                providerPrepared = true
            } else if localSnapshotReseedRequired {
                try await bridge.enqueueLocalSnapshot()
                guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                    return
                }
                localSnapshotReseedRequired = false
            }
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            // Control metadata follows the Device record and is never gated.
            await publishLocalSharedTabCapability(using: bridge)
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            try await bridge.syncNow()
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            // A completed bounded pass is this runtime's initial fetch.
            if await refreshSharedTabWriterGate(using: bridge, generation: generation) {
                syncRequestedWhileInProgress = true
            }
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            try await publishLocalProjection()
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            await refreshRemoteCommandStates(using: bridge)
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            if separatedWorkspaces.isConfigured {
                await separatedWorkspaces.refreshDiscovery(using: syncProvider)
                guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                    return
                }
                await separatedWorkspaces.syncEnabledWorkspaces()
            }
        } catch {
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
                return
            }
            presentOperationFailure(error)
        }
        guard isCurrentSyncRuntime(syncProvider, generation: generation) else {
            return
        }
        // Unchanged values must not republish: each assignment re-renders
        // every observing view on the main actor.
        let status = syncProvider.status()
        if status != syncStatus { syncStatus = status }
        let safety = syncProvider.safetyState()
        if safety != syncSafetyState { syncSafetyState = safety }
        let deletionRecovery = await syncProvider.hasPhysicalDeletionQuarantine()
        if deletionRecovery != physicalDeletionRecoveryRequired {
            physicalDeletionRecoveryRequired = deletionRecovery
        }
    }

    func isCurrentSyncRuntime(
        _ provider: CloudKitSyncProvider,
        generation: UInt64
    ) -> Bool {
        syncGeneration == generation && syncProvider === provider
    }

    func bindEventDrivenSync(to provider: CloudKitSyncProvider?) {
        provider?.setEventDrivenSyncHandler { [weak self] in
            Task { @MainActor [weak self] in
                self?.scheduleEventDrivenSync()
            }
        }
    }

    func scheduleEventDrivenSync() {
        guard desiredSyncEnabled else { return }
        // Requests raised by a running pass (a follow-up, an enqueue after
        // its bounded section) queue behind it instead of restarting the
        // pass immediately; the coalescer spaces and backs off chained passes.
        eventDrivenSync.request()
    }

    /// Waits for a user-started or in-flight sync to finish instead of
    /// joining it: joining would mark it for an immediate, unspaced repeat.
    func runEventDrivenSyncPass() async {
        while syncInProgress {
            await withCheckedContinuation { continuation in
                syncWaiters.append(continuation)
            }
        }
        guard desiredSyncEnabled else { return }
        await sync()
    }

    func eventDrivenRetryDelay() -> Duration? {
        guard let status = syncProvider?.status(),
              status.phase == .retryScheduled else { return nil }
        let rawDelay = status.retryAfterSeconds ?? 0
        let boundedDelay = rawDelay.isFinite && rawDelay > 0
            ? min(rawDelay, 3_600)
            : 2
        let delayMilliseconds = Int64((max(boundedDelay, 2) * 1_000).rounded(.up))
        return .milliseconds(delayMilliseconds)
    }

    public func setHistoryRetentionDays(_ days: Int) async {
        guard CompanionSyncPreferences.historyRetentionChoices.contains(days) else {
            loadError = CompanionL10n.string(
                "sync.retention.invalid",
                fallback: "This retention period is not supported."
            )
            return
        }
        let tombstones = await performLocalFirstMutation({
            let committed = try await repository.applyHistoryRetention(days: days)
            defaults.set(days, forKey: CompanionSyncPreferences.historyRetentionDaysKey)
            historyRetentionDays = days
            return committed
        }, enqueue: { committed in
            guard let bridge = self.syncBridge else { return }
            for visit in committed { try await bridge.enqueue(visit) }
        })
        if let tombstones, !tombstones.isEmpty {
            await sync()
        }
    }

    public func deleteHistoryVisit(_ id: HistoryVisitID) async {
        if let tombstone = await performLocalFirstMutation({
            try await repository.deleteHistoryVisit(id)
        }, enqueue: { tombstone in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(tombstone)
        }) {
            await syncIfNeeded(afterDeleting: [tombstone])
        }
    }

    public func deleteHistory(sinceMilliseconds: UInt64) async {
        if let tombstones = await performLocalFirstMutation({
            try await repository.deleteHistory(
                sinceMilliseconds: sinceMilliseconds
            )
        }, enqueue: { tombstones in
            guard let bridge = self.syncBridge else { return }
            for tombstone in tombstones { try await bridge.enqueue(tombstone) }
        }) {
            await syncIfNeeded(afterDeleting: tombstones)
        }
    }

    private func syncIfNeeded(afterDeleting tombstones: [HistoryVisit]) async {
        guard !tombstones.isEmpty, syncBridge != nil else { return }
        await sync()
    }

    public func confirmAccountTransition(allowLocalUpload: Bool) async {
        guard let syncProvider else { return }
        let generation = syncGeneration
        if !allowLocalUpload {
            browserSettingsApprovalEpoch &+= 1
            isBrowserSettingsSyncEnabled = false
            defaults.set(false, forKey: Self.browserSettingsApprovalKey)
            syncProvider.setBrowserSettingApprovedIDs([], epoch: browserSettingsApprovalEpoch)
            await syncBridge?.setBrowserSettingsSyncEnabled(
                false, epoch: browserSettingsApprovalEpoch
            )
            guard isCurrentSyncRuntime(syncProvider, generation: generation) else { return }
        }
        do {
            try await syncProvider.confirmAccountTransition(
                allowLocalUpload: allowLocalUpload
            )
            syncSafetyState = syncProvider.safetyState()
            syncStatus = syncProvider.status()
            if allowLocalUpload { await sync() }
        } catch {
            presentOperationFailure(error)
            syncStatus = syncProvider.status()
            syncSafetyState = syncProvider.safetyState()
        }
    }

    public func confirmZoneRecovery() async {
        guard let syncProvider else { return }
        do {
            try await syncProvider.confirmZoneRecovery()
            syncSafetyState = syncProvider.safetyState()
            await sync()
        } catch {
            presentOperationFailure(error)
            syncStatus = syncProvider.status()
            syncSafetyState = syncProvider.safetyState()
        }
    }

    public func retryQuarantinedSyncRecords() async {
        guard let syncProvider else { return }
        do {
            try await syncProvider.retryQuarantinedRecords()
            await sync()
        } catch {
            guard self.syncProvider === syncProvider else { return }
            presentOperationFailure(error)
            syncStatus = syncProvider.status()
        }
        guard self.syncProvider === syncProvider else { return }
        physicalDeletionRecoveryRequired = await syncProvider
            .hasPhysicalDeletionQuarantine()
    }

    public func restorePhysicallyDeletedSyncRecords() async {
        guard let syncProvider, let syncBridge else { return }
        do {
            try await syncBridge.restorePhysicallyDeletedRecords()
            await sync()
        } catch {
            guard self.syncProvider === syncProvider else { return }
            presentOperationFailure(error)
            syncStatus = syncProvider.status()
        }
        guard self.syncProvider === syncProvider else { return }
        physicalDeletionRecoveryRequired = await syncProvider
            .hasPhysicalDeletionQuarantine()
    }

    private func createNode(
        workspaceID: WorkspaceID,
        parentID: TreeNodeID?,
        kind: TreeNodeKind,
        title: String,
        url: String?
    ) async -> TreeNode? {
        await performLocalFirstMutation({
            try await repository.createTreeNode(
                workspaceID: workspaceID,
                parentID: parentID,
                kind: kind,
                title: title,
                url: url
            )
        }, enqueue: { node in
            guard let bridge = self.syncBridge else { return }
            try await bridge.enqueue(node)
        })
    }

    func refreshLocalState() async throws {
        try await publishLocalProjection()
        loadError = nil
    }

    /// Publishes the repository projection only where it changed, and keeps
    /// the library's active query instead of resetting it to all results.
    func publishLocalProjection() async throws {
        let current = try await repository.currentSnapshot()
        if current != snapshot { snapshot = current }
        applySharedBrowserSettings()
        let query = activeSearchQuery
        let results = try await repository.search(query)
        if query == activeSearchQuery, results != searchResults {
            searchResults = results
        }
    }

}
