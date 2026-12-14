import XCTest
@testable import AhoiMobileCore
import AhoiCloudKitSpike

/// Review row C1 (Crest 2dbdc442): persisted separated-Workspace state this
/// build cannot read fails closed. It is never read as "no Workspaces", so
/// nothing syncs, retires or overwrites it until a later read succeeds.
@MainActor
final class SeparatedWorkspaceStateTests: XCTestCase {
    private let workspaceA = UUID(uuidString: "0f8b2c4e-6a1d-4e3b-9c5f-7d2a1b3c4e5f")!
    private let workspaceB = UUID(uuidString: "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d")!
    private let base = SyncNamespaceIdentifiers(
        zoneName: "AhoiBrowserSyncV3",
        subscriptionIdentifier: "AhoiBrowserSyncSubscription",
        keychainAccount: "payload-key"
    )
    private var factoryContexts: [SeparatedWorkspaceSessionContext] = []
    private var removedStores: [UUID] = []
    private var closedBeforeRemoval: [UUID] = []
    private var removedLocalData: [UUID] = []

    func testMissingStateReadsAsNoWorkspaces() throws {
        let store = UserDefaultsSeparatedWorkspaceStateStore(defaults: try isolatedDefaults())
        XCTAssertEqual(store.loadState(), .records([]))
        XCTAssertEqual(store.load(), [])
    }

    func testStateOfAnotherTypeIsUnreadable() throws {
        let defaults = try isolatedDefaults()
        defaults.set("not data", forKey: UserDefaultsSeparatedWorkspaceStateStore.key)
        let store = UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults)
        XCTAssertEqual(store.loadState(), .unreadable)
        XCTAssertEqual(store.load(), [], "The legacy accessor still reports no records.")
    }

    /// A value this build does not know (here a newer retirement reason) must
    /// not become an empty list that the next persist writes back: that would
    /// lose every opt-in and orphan a retiring Workspace's data store.
    func testUnreadableStateFailsClosedAndKeepsItsBytes() async throws {
        let defaults = try isolatedDefaults()
        let bytes = Data("""
        [{"workspaceID":"0F8B2C4E-6A1D-4E3B-9C5F-7D2A1B3C4E5F","syncEnabled":true,\
        "keyObserved":true,"pendingRetirement":"retiredByAFutureBuild","accountIdentifier":"_me"}]
        """.utf8)
        defaults.set(bytes, forKey: UserDefaultsSeparatedWorkspaceStateStore.key)
        let store = UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults)
        XCTAssertEqual(store.loadState(), .unreadable)

        let (coordinator, dataStores) = makeCoordinator(stateStore: store)
        XCTAssertTrue(coordinator.isStateUnreadable)
        XCTAssertTrue(coordinator.entries.isEmpty)
        XCTAssertFalse(SeparatedWorkspaceSyncCoordinator.stateUnreadableLabel.isEmpty)
        // The data store registry is its own record and stays as it is.
        dataStores.registerSeparatedWorkspace(workspaceA)

        let refreshed = await coordinator.refreshDiscovery(
            using: StateTestZoneLister([zone(workspaceB)], account: "_me")
        )
        XCTAssertFalse(refreshed)
        await coordinator.applyDiscoveredZoneNames([], accountIdentifier: "_me")
        await coordinator.setSyncEnabled(true, for: workspaceA)
        await coordinator.syncEnabledWorkspaces()

        XCTAssertTrue(factoryContexts.isEmpty, "Nothing syncs from a blank state.")
        XCTAssertTrue(removedStores.isEmpty)
        XCTAssertTrue(closedBeforeRemoval.isEmpty)
        XCTAssertTrue(removedLocalData.isEmpty)
        XCTAssertTrue(coordinator.retirements.isEmpty)
        XCTAssertEqual(dataStores.separatedWorkspaceIDs, [workspaceA])
        XCTAssertTrue(coordinator.entries.isEmpty)
        XCTAssertTrue(coordinator.isStateUnreadable)
        XCTAssertEqual(defaults.data(forKey: UserDefaultsSeparatedWorkspaceStateStore.key), bytes,
                       "The unreadable bytes are never overwritten.")
    }

    /// Once the state reads again (for example after an update that knows the
    /// value), the next pass adopts it and resumes.
    func testReadableStateResumesTheNextPass() async throws {
        let defaults = try isolatedDefaults()
        defaults.set(Data("not json".utf8), forKey: UserDefaultsSeparatedWorkspaceStateStore.key)
        let store = UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults)
        let (coordinator, dataStores) = makeCoordinator(stateStore: store)
        XCTAssertTrue(coordinator.isStateUnreadable)

        store.save([SeparatedWorkspaceRecord(
            workspaceID: workspaceA, syncEnabled: true, accountIdentifier: "_me"
        )])
        await coordinator.syncEnabledWorkspaces()
        XCTAssertFalse(coordinator.isStateUnreadable)
        XCTAssertEqual(coordinator.entries.map(\.workspaceID), [workspaceA])
        XCTAssertEqual(factoryContexts.map(\.workspaceID), [workspaceA])
        XCTAssertTrue(dataStores.separatedWorkspaceIDs.contains(workspaceA))
    }

    // MARK: - Helpers

    private func isolatedDefaults() throws -> UserDefaults {
        let suite = "AhoiMobileCoreTests.SeparatedState.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suite))
        defaults.removePersistentDomain(forName: suite)
        return defaults
    }

    private func zone(_ id: UUID) -> String {
        SyncNamespace.separatedWorkspace(id)!.resolve(base)!.zoneName
    }

    private func makeCoordinator(
        stateStore: any SeparatedWorkspaceStateStoring
    ) -> (SeparatedWorkspaceSyncCoordinator, SeparatedWorkspaceDataStoreRegistry<StateTestDataStore>) {
        let dataStores = SeparatedWorkspaceDataStoreRegistry<StateTestDataStore>(
            idStore: InMemorySeparatedWorkspaceIDStore(),
            makeStore: { StateTestDataStore(id: $0) },
            removeStore: { [unowned self] id in removedStores.append(id) }
        )
        dataStores.willRemoveDataStore = { [unowned self] id in closedBeforeRemoval.append(id) }
        let coordinator = SeparatedWorkspaceSyncCoordinator(
            base: base,
            stateStore: stateStore,
            dataStores: dataStores,
            sessionFactory: { [unowned self] context in
                factoryContexts.append(context)
                return .ready(StateTestSession())
            },
            removeLocalData: { [unowned self] id in removedLocalData.append(id) }
        )
        return (coordinator, dataStores)
    }
}


/// ADR 0015 (#31, V6-AK7, iOS-12): the linked Workspaces of one separated
/// Profile sync in that Profile's namespace and share its website data store.
@MainActor
final class LinkedSeparatedWorkspaceTests: XCTestCase {
    private let kundeA = UUID(uuidString: "0f8b2c4e-6a1d-4e3b-9c5f-7d2a1b3c4e5f")!
    private let recherche = UUID(uuidString: "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d")!
    private let kundeB = UUID(uuidString: "2b3c4d5e-6f70-4b2c-9d3e-4f5a6b7c8d9e")!
    private let base = SyncNamespaceIdentifiers(
        zoneName: "AhoiBrowserSyncV3",
        subscriptionIdentifier: "AhoiBrowserSyncSubscription",
        keychainAccount: "payload-key"
    )
    private let device = DeviceID()
    private var snapshots: [UUID: CompanionSnapshot] = [:]
    private var factoryContexts: [SeparatedWorkspaceSessionContext] = []
    private var removedStores: [UUID] = []
    private var closedBeforeRemoval: [UUID] = []

    func testLinkedWorkspacesShareTheProfileNamespaceAndDataStore() async throws {
        let (coordinator, dataStores) = makeCoordinator(stateStore: InMemorySeparatedWorkspaceStateStore())
        await coordinator.applyDiscoveredZoneNames([base.zoneName, zone(kundeA)],
                                                   accountIdentifier: "_me")
        snapshots[kundeA] = snapshot([
            workspace(kundeA, "Kunde A", joined: 1_000),
            workspace(recherche, "Kunde A – Recherche", joined: 2_000),
        ])
        await coordinator.setSyncEnabled(true, for: kundeA)
        await coordinator.syncEnabledWorkspaces()
        // After the pass the opt-in is reachable through either Workspace.
        await coordinator.setSyncEnabled(true, for: recherche)

        // One session, in the Profile's namespace only.
        XCTAssertEqual(factoryContexts.map(\.workspaceID), [kundeA])
        XCTAssertEqual(factoryContexts.first?.identifiers, coordinator.identifiers(for: kundeA))
        XCTAssertEqual(coordinator.identifiers(for: kundeA)?.zoneName, zone(kundeA))
        // Both Workspaces are listed, in the same separated Profile.
        let entries = coordinator.entries
        XCTAssertEqual(Set(entries.map(\.workspaceID)), [kundeA, recherche])
        XCTAssertEqual(Set(entries.map(\.profileID)), [kundeA])
        XCTAssertEqual(Set(entries.map(\.profileName)), ["Kunde A"])
        XCTAssertEqual(Set(entries.map(\.identifiers.zoneName)), [zone(kundeA)])
        XCTAssertTrue(entries.allSatisfy { $0.syncEnabled && $0.state == .ready })
        XCTAssertEqual(coordinator.profileID(containing: recherche), kundeA)
        // A login in one is a login in the other: the same store object.
        let store = try XCTUnwrap(dataStores.dataStore(for: kundeA))
        XCTAssertTrue(dataStores.dataStore(for: recherche) === store)
        XCTAssertEqual(store.id, kundeA, "The store keeps the Profile id, so logins survive.")
        XCTAssertNil(dataStores.dataStore(for: kundeB), "Other Workspaces keep the normal store.")
    }

    func testNewestMembershipClockWinsWhateverTheZoneOrder() async throws {
        let cases: [(UInt64, UInt64, UUID)] = [(2_000, 1_000, kundeA), (1_000, 2_000, kundeB)]
        for (aJoined, bJoined, expected) in cases {
            factoryContexts = []
            let (coordinator, dataStores) = makeCoordinator(
                stateStore: InMemorySeparatedWorkspaceStateStore())
            await coordinator.applyDiscoveredZoneNames([zone(kundeA), zone(kundeB)],
                                                       accountIdentifier: "_me")
            // A link in flight on another device: `recherche` is live in both zones.
            snapshots[kundeA] = snapshot([workspace(kundeA, "Kunde A", joined: 500),
                                          workspace(recherche, "Recherche", joined: aJoined)])
            snapshots[kundeB] = snapshot([workspace(kundeB, "Kunde B", joined: 500),
                                          workspace(recherche, "Recherche", joined: bJoined)])
            await coordinator.setSyncEnabled(true, for: kundeA)
            await coordinator.setSyncEnabled(true, for: kundeB)
            await coordinator.syncEnabledWorkspaces()

            XCTAssertEqual(coordinator.profileID(containing: recherche), expected)
            let listed = coordinator.entries.filter { $0.workspaceID == recherche }
            XCTAssertEqual(listed.map(\.profileID), [expected], "Listed once, under the winner.")
            XCTAssertTrue(dataStores.dataStore(for: recherche) === dataStores.dataStore(for: expected))
        }
    }

    func testMembershipRuleIsDeterministicAndTombstonesStayInTheirZone() {
        let later = HybridLogicalClock(physicalMilliseconds: 2_000, nodeID: device)
        let earlier = HybridLogicalClock(physicalMilliseconds: 1_000, nodeID: device)
        let (low, high) = kundeA.uuidString.lowercased() < kundeB.uuidString.lowercased()
            ? (kundeA, kundeB) : (kundeB, kundeA)
        let tie = [
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: high, clock: later),
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: low, clock: later),
        ]
        XCTAssertEqual(LinkedWorkspaceMembership.resolve(tie)[recherche], low)
        XCTAssertEqual(LinkedWorkspaceMembership.resolve(Array(tie.reversed()))[recherche], low)
        // Leaving Profile A (newer tombstone there) never pulls it back to A.
        let left = [
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: kundeA,
                                            clock: later, tombstone: true),
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: kundeB,
                                            clock: earlier),
        ]
        XCTAssertEqual(LinkedWorkspaceMembership.resolve(left)[recherche], kundeB)
        XCTAssertNil(LinkedWorkspaceMembership.resolve(Array(left.prefix(1)))[recherche])
        // A clock beats a missing one (state written before the clock existed).
        let unclocked = [
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: low, clock: nil),
            LinkedWorkspaceMembership.Claim(workspaceID: recherche, profileID: high, clock: earlier),
        ]
        XCTAssertEqual(LinkedWorkspaceMembership.resolve(unclocked)[recherche], high)
    }

    /// iOS-12 (1): pages restored at launch open in the Profile's store before
    /// the first pass; (3): the v1 store ids stay as they were.
    func testRelaunchRestoresLinkedStoresBeforeTheFirstPass() async throws {
        let defaults = try isolatedDefaults()
        let stateStore = UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults)
        let idStore = UserDefaultsSeparatedWorkspaceIDStore(defaults: defaults)
        let (coordinator, _) = makeCoordinator(stateStore: stateStore, idStore: idStore)
        await coordinator.applyDiscoveredZoneNames([zone(kundeA)], accountIdentifier: "_me")
        snapshots[kundeA] = snapshot([workspace(kundeA, "Kunde A", joined: 1_000),
                                      workspace(recherche, "Recherche", joined: 2_000)])
        await coordinator.setSyncEnabled(true, for: kundeA)
        await coordinator.syncEnabledWorkspaces()
        XCTAssertEqual(defaults.stringArray(forKey: UserDefaultsSeparatedWorkspaceIDStore.key),
                       [kundeA.uuidString.lowercased()],
                       "Only the Profile owns a WebKit store; no new identifier appears.")

        factoryContexts = []
        let (relaunched, dataStores) = makeCoordinator(
            stateStore: UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults),
            idStore: UserDefaultsSeparatedWorkspaceIDStore(defaults: defaults))
        XCTAssertTrue(factoryContexts.isEmpty)
        XCTAssertEqual(relaunched.profileID(containing: recherche), kundeA)
        XCTAssertEqual(dataStores.dataStore(for: recherche)?.id, kundeA)
        XCTAssertEqual(Set(relaunched.entries.map(\.workspaceID)), [kundeA, recherche])
    }

    /// iOS-12 (3): an unreadable link map is rebuilt in memory and never
    /// written over, so a rollback to the build that wrote it finds it intact.
    func testUnreadableLinkMapIsNeverOverwritten() throws {
        let defaults = try isolatedDefaults()
        defaults.set(["not-a-uuid": "x"], forKey: UserDefaultsSeparatedWorkspaceIDStore.linksKey)
        let idStore = UserDefaultsSeparatedWorkspaceIDStore(defaults: defaults)
        XCTAssertNil(idStore.loadLinks())
        let registry = SeparatedWorkspaceDataStoreRegistry<StateTestDataStore>(
            idStore: idStore, makeStore: { StateTestDataStore(id: $0) }, removeStore: { _ in })
        registry.registerLinkedWorkspace(recherche, profileID: kundeA)
        XCTAssertEqual(registry.dataStore(for: recherche)?.id, kundeA)
        XCTAssertEqual(defaults.dictionary(forKey: UserDefaultsSeparatedWorkspaceIDStore.linksKey)
            as? [String: String], ["not-a-uuid": "x"])
    }

    /// iOS-12 (2): state written by an app without ADR 0015 has no `members`;
    /// it still decodes, and its zone lists as one Workspace.
    func testStateOfAnOlderAppDecodesAndListsOneWorkspace() async throws {
        let defaults = try isolatedDefaults()
        defaults.set(Data("""
        [{"workspaceID":"\(kundeA.uuidString)","syncEnabled":false,"keyObserved":true,\
        "name":"Kunde A","accountIdentifier":"_me"}]
        """.utf8), forKey: UserDefaultsSeparatedWorkspaceStateStore.key)
        let (coordinator, _) = makeCoordinator(
            stateStore: UserDefaultsSeparatedWorkspaceStateStore(defaults: defaults))
        XCTAssertFalse(coordinator.isStateUnreadable)
        XCTAssertEqual(coordinator.entries.map(\.workspaceID), [kundeA])
        XCTAssertEqual(coordinator.entries.first?.profileName, "Kunde A")
    }

    /// The Profile and its store go only with its last live Workspace.
    func testProfileRetiresOnlyWithItsLastLiveWorkspace() async throws {
        let (coordinator, dataStores) = makeCoordinator(stateStore: InMemorySeparatedWorkspaceStateStore())
        await coordinator.applyDiscoveredZoneNames([zone(kundeA)], accountIdentifier: "_me")
        await coordinator.setSyncEnabled(true, for: kundeA)
        snapshots[kundeA] = snapshot([workspace(kundeA, "Kunde A", joined: 1_000, deleted: true),
                                      workspace(recherche, "Recherche", joined: 2_000)])
        await coordinator.syncEnabledWorkspaces()
        XCTAssertNil(coordinator.retirements[kundeA])
        XCTAssertTrue(removedStores.isEmpty)
        XCTAssertEqual(coordinator.entries.map(\.workspaceID), [recherche])
        XCTAssertEqual(dataStores.dataStore(for: recherche)?.id, kundeA)

        snapshots[kundeA] = snapshot([workspace(kundeA, "Kunde A", joined: 1_000, deleted: true),
                                      workspace(recherche, "Recherche", joined: 2_000, deleted: true)])
        await coordinator.syncEnabledWorkspaces()
        XCTAssertEqual(coordinator.retirements[kundeA], .tombstoned)
        XCTAssertEqual(removedStores, [kundeA])
        XCTAssertTrue(closedBeforeRemoval.contains(recherche), "Linked pages close first.")
        XCTAssertTrue(coordinator.entries.isEmpty)
    }

    // MARK: - Helpers

    private func zone(_ id: UUID) -> String {
        SyncNamespace.separatedProfile(id)!.resolve(base)!.zoneName
    }

    private func workspace(_ id: UUID, _ name: String, joined: UInt64,
                           deleted: Bool = false) -> Workspace {
        let clock = HybridLogicalClock(physicalMilliseconds: joined, nodeID: device)
        return Workspace(
            workspaceID: WorkspaceID(rawValue: id), name: name, icon: "briefcase",
            version: SyncVersion(modifiedAt: clock, modifiedBy: device,
                                 fieldVersions: ["tombstone": clock]),
            tombstone: deleted ? Tombstone(
                entityID: id, deletedAt: clock, deletedBy: device, originalParentID: nil,
                originalOrderKey: nil, purgeAfterMilliseconds: 0
            ) : nil
        )
    }

    private func snapshot(_ workspaces: [Workspace]) -> CompanionSnapshot {
        CompanionSnapshot(workspaces: workspaces)
    }

    private func isolatedDefaults() throws -> UserDefaults {
        let suite = "AhoiMobileCoreTests.LinkedSeparated.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suite))
        defaults.removePersistentDomain(forName: suite)
        return defaults
    }

    private func makeCoordinator(
        stateStore: any SeparatedWorkspaceStateStoring,
        idStore: any SeparatedWorkspaceIDStoring = InMemorySeparatedWorkspaceIDStore()
    ) -> (SeparatedWorkspaceSyncCoordinator, SeparatedWorkspaceDataStoreRegistry<StateTestDataStore>) {
        let dataStores = SeparatedWorkspaceDataStoreRegistry<StateTestDataStore>(
            idStore: idStore,
            makeStore: { StateTestDataStore(id: $0) },
            removeStore: { [unowned self] id in removedStores.append(id) }
        )
        dataStores.willRemoveDataStore = { [unowned self] id in closedBeforeRemoval.append(id) }
        let coordinator = SeparatedWorkspaceSyncCoordinator(
            base: base,
            stateStore: stateStore,
            dataStores: dataStores,
            sessionFactory: { [unowned self] context in
                factoryContexts.append(context)
                return .ready(LinkedTestSession { [unowned self] in
                    snapshots[context.workspaceID] ?? .empty
                })
            },
            removeLocalData: { _ in }
        )
        return (coordinator, dataStores)
    }
}

private final class StateTestDataStore {
    let id: UUID
    init(id: UUID) { self.id = id }
}

private final class StateTestZoneLister: CloudKitRecordZoneListing, @unchecked Sendable {
    let names: [String]
    let account: String?
    init(_ names: [String], account: String?) {
        self.names = names
        self.account = account
    }
    func allRecordZoneNames() async throws -> [String] { names }
    func currentAccountIdentifier() async throws -> String? { account }
}

@MainActor
private final class StateTestSession: SeparatedWorkspaceSyncSession {
    func sync() async throws -> CompanionSnapshot { .empty }
    func isKeyPresent() async throws -> Bool { true }
    func cancel() async {}
}

@MainActor
private final class LinkedTestSession: SeparatedWorkspaceSyncSession {
    private let current: @MainActor () -> CompanionSnapshot
    init(_ current: @escaping @MainActor () -> CompanionSnapshot) { self.current = current }
    func sync() async throws -> CompanionSnapshot { current() }
    func isKeyPresent() async throws -> Bool { true }
    func cancel() async {}
}
