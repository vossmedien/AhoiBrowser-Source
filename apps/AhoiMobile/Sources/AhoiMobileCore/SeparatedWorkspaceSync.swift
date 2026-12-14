import Foundation
import AhoiCloudKitSpike

// ADR 0011 step 4 on the Companion: every fully separated Workspace of the Mac
// syncs into its own private-database zone `<main zone>-ws-<uuid>`. The
// Companion discovers those zones, lists each as its own Workspace (level
// "Vollständig getrennt"), syncs one only after the user enabled it here, keeps
// its records in its own repository and never merges them into the main tree.

/// Lists the zone names of the private database. Implemented by the CloudKit
/// provider; tests substitute a fake.
public protocol CloudKitRecordZoneListing: AnyObject, Sendable {
    func allRecordZoneNames() async throws -> [String]
    /// The iCloud account the listing belongs to (`userRecordID().recordName`),
    /// or nil when unknown.
    func currentAccountIdentifier() async throws -> String?
}

extension CloudKitRecordZoneListing {
    public func currentAccountIdentifier() async throws -> String? { nil }
}

public enum SeparatedWorkspaceSyncState: String, Codable, Sendable {
    case off
    case activating
    case ready
    case waitingForKey
    /// A ready key was seen before and is missing now (e.g. iCloud Keychain
    /// turned off). The session is paused; pages, website data store and local
    /// data stay, and it resumes when the key returns.
    case keyMissing
    /// The current iCloud account is not the one this Workspace was found in
    /// (handoff 024 M1). Paused like `keyMissing`: pages, website data store
    /// and logins stay, and it resumes when that account returns.
    case otherAccount
    case failed

    public var localizedLabel: String? {
        switch self {
        case .keyMissing:
            CompanionL10n.string("workspace.separated.key_missing", fallback: "Key missing")
        case .otherAccount:
            CompanionL10n.string(
                "workspace.separated.other_account", fallback: "Other iCloud account"
            )
        default:
            nil
        }
    }
}

public enum SeparatedWorkspaceRetirementReason: String, Codable, Sendable {
    /// The Workspace record is tombstoned in its own zone.
    case tombstoned
    /// A successful zone listing no longer contains its zone.
    case zoneRemoved
    // A missing key never retires a Workspace (sync-owner decision): it only
    // pauses the session, see `SeparatedWorkspaceSyncState.keyMissing`.
}

/// One separated Workspace as the Workspace list presents it. ADR 0015: a
/// separated Profile (one zone) lists each of its linked Workspaces.
public struct SeparatedWorkspaceEntry: Identifiable, Hashable, Sendable {
    public let workspaceID: UUID
    public let identifiers: SyncNamespaceIdentifiers
    public var name: String?
    public var icon: String?
    public var syncEnabled: Bool
    public var state: SeparatedWorkspaceSyncState
    /// The separated Profile (zone) id; sync is opted in per Profile.
    public var profileID: UUID
    /// The Profile's name: its founding Workspace's last known name.
    public var profileName: String?

    public var id: UUID { workspaceID }

    public var displayName: String {
        if let name, !name.isEmpty { return name }
        return CompanionL10n.string(
            "workspace.separated.unnamed",
            fallback: "Separated workspace"
        )
    }

    /// ADR 0011 level `isolated`.
    public static var isolationLevelLabel: String {
        CompanionL10n.string("workspace.isolation.isolated", fallback: "Fully separated")
    }
}

/// ADR 0015: one live linked Workspace found in a separated Profile's zone.
public struct SeparatedWorkspaceMember: Codable, Hashable, Sendable {
    public var workspaceID: UUID
    public var name: String?
    public var icon: String?
    /// The record's merged `tombstone` field-group clock: when it joined.
    public var membershipClock: HybridLogicalClock?

    public init(workspaceID: UUID, name: String? = nil, icon: String? = nil,
                membershipClock: HybridLogicalClock? = nil) {
        self.workspaceID = workspaceID
        self.name = name
        self.icon = icon
        self.membershipClock = membershipClock
    }
}

/// ADR 0015 (#31), the Swift mirror of the desktop's
/// `ResolveLinkedWorkspaceMembership`: without a new sync field, a Workspace
/// belongs to the Profile whose zone holds its live record with the newest
/// `tombstone` field-group clock; equal clocks go to the smaller Profile id.
/// A tombstone only ends membership inside its own zone, whose merge already
/// keeps it against an older live copy.
public enum LinkedWorkspaceMembership {
    public struct Claim: Hashable, Sendable {
        public var workspaceID: UUID
        public var profileID: UUID
        public var clock: HybridLogicalClock?
        public var tombstone: Bool

        public init(workspaceID: UUID, profileID: UUID,
                    clock: HybridLogicalClock?, tombstone: Bool = false) {
            self.workspaceID = workspaceID
            self.profileID = profileID
            self.clock = clock
            self.tombstone = tombstone
        }
    }

    /// Workspace -> the Profile that carries it; absent without a live claim.
    public static func resolve(_ claims: [Claim]) -> [UUID: UUID] {
        var winners: [UUID: Claim] = [:]
        for claim in claims where !claim.tombstone {
            guard let current = winners[claim.workspaceID] else {
                winners[claim.workspaceID] = claim
                continue
            }
            if wins(claim, over: current) { winners[claim.workspaceID] = claim }
        }
        return winners.mapValues(\.profileID)
    }

    private static func wins(_ candidate: Claim, over current: Claim) -> Bool {
        switch (candidate.clock, current.clock) {
        case let (lhs?, rhs?) where lhs != rhs: return lhs > rhs
        case (.some, nil): return true
        case (nil, .some): return false
        default:
            return candidate.profileID.uuidString.lowercased()
                < current.profileID.uuidString.lowercased()
        }
    }
}

/// Durable per-Workspace state. Sync is opt-in per Workspace and off for a
/// newly discovered zone. ADR 0015: the record is the separated Profile's
/// (keyed by its zone id) and lists its linked Workspaces.
public struct SeparatedWorkspaceRecord: Codable, Hashable, Sendable {
    public var workspaceID: UUID
    public var syncEnabled: Bool
    /// True once a ready key was seen; a later missing key then shows
    /// `keyMissing` (paused) instead of `waitingForKey`. Never retires.
    public var keyObserved: Bool
    public var name: String?
    public var icon: String?
    /// Set when a retirement could not finish (e.g. the data store was still
    /// in use); retried on the next refresh.
    public var pendingRetirement: SeparatedWorkspaceRetirementReason?
    /// The iCloud account whose zone listing contained this Workspace. A
    /// listing of another account never retires it (handoff 024 M1).
    public var accountIdentifier: String?
    /// ADR 0015: the zone's live Workspaces after the last pass; nil before
    /// the first (the zone then lists as its one Workspace). Optional, so
    /// older state decodes and older apps ignore it.
    public var members: [SeparatedWorkspaceMember]?

    public init(
        workspaceID: UUID,
        syncEnabled: Bool = false,
        keyObserved: Bool = false,
        name: String? = nil,
        icon: String? = nil,
        pendingRetirement: SeparatedWorkspaceRetirementReason? = nil,
        accountIdentifier: String? = nil,
        members: [SeparatedWorkspaceMember]? = nil
    ) {
        self.workspaceID = workspaceID
        self.syncEnabled = syncEnabled
        self.keyObserved = keyObserved
        self.name = name
        self.icon = icon
        self.pendingRetirement = pendingRetirement
        self.accountIdentifier = accountIdentifier
        self.members = members
    }
}

/// What a state store found. `unreadable` is persisted state this build cannot
/// decode; it is never the same as no state (Crest 2dbdc442, review row C1).
public enum SeparatedWorkspaceStateLoad: Equatable, Sendable {
    case records([SeparatedWorkspaceRecord])
    case unreadable
}

public protocol SeparatedWorkspaceStateStoring: AnyObject, Sendable {
    func load() -> [SeparatedWorkspaceRecord]
    /// Distinguishes absent state (`.records([])`) from state that exists but
    /// cannot be read. The default reads `load()`, which cannot fail.
    func loadState() -> SeparatedWorkspaceStateLoad
    func save(_ records: [SeparatedWorkspaceRecord])
}

extension SeparatedWorkspaceStateStoring {
    public func loadState() -> SeparatedWorkspaceStateLoad { .records(load()) }
}

public final class InMemorySeparatedWorkspaceStateStore: SeparatedWorkspaceStateStoring,
    @unchecked Sendable {
    private let lock = NSLock()
    private var records: [SeparatedWorkspaceRecord]

    public init(_ records: [SeparatedWorkspaceRecord] = []) { self.records = records }
    public func load() -> [SeparatedWorkspaceRecord] { lock.withLock { records } }
    public func save(_ records: [SeparatedWorkspaceRecord]) {
        lock.withLock { self.records = records }
    }
}

public final class UserDefaultsSeparatedWorkspaceStateStore: SeparatedWorkspaceStateStoring,
    @unchecked Sendable {
    public static let key = "AhoiMobile.SeparatedWorkspaces.State.v1"
    private let defaults: UserDefaults

    public init(defaults: UserDefaults) { self.defaults = defaults }

    public func load() -> [SeparatedWorkspaceRecord] {
        guard case let .records(records) = loadState() else { return [] }
        return records
    }

    /// A missing key is no state yet. Bytes that do not decode, or a value of
    /// another type, are unreadable: the coordinator then must neither sync
    /// nor overwrite them, because that would lose every opt-in and pending
    /// retirement for good.
    public func loadState() -> SeparatedWorkspaceStateLoad {
        guard let stored = defaults.object(forKey: Self.key) else { return .records([]) }
        guard let data = stored as? Data,
              let records = try? JSONDecoder().decode(
                  [SeparatedWorkspaceRecord].self, from: data
              ) else { return .unreadable }
        return .records(
            records.filter { SyncNamespace.separatedWorkspace($0.workspaceID) != nil }
        )
    }

    public func save(_ records: [SeparatedWorkspaceRecord]) {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys]
        guard let data = try? encoder.encode(records) else { return }
        defaults.set(data, forKey: Self.key)
    }
}

/// One Workspace's own sync session: its own zone, subscription, key and
/// local repository. It never touches the main namespace.
@MainActor
public protocol SeparatedWorkspaceSyncSession: AnyObject {
    /// One bounded pass over this Workspace's zone; returns its own snapshot.
    func sync() async throws -> CompanionSnapshot
    /// Whether this namespace's canonical end-to-end key is still present.
    func isKeyPresent() async throws -> Bool
    func cancel() async
}

public struct SeparatedWorkspaceSessionContext: Hashable, Sendable {
    public let namespace: SyncNamespace
    public let identifiers: SyncNamespaceIdentifiers
    public var workspaceID: UUID { namespace.workspaceID! }
}

public enum SeparatedWorkspaceSessionActivation {
    case ready(any SeparatedWorkspaceSyncSession)
    /// The key has not arrived (yet); nothing is synced.
    case waitingForKey
    /// No canonical key exists for this namespace.
    case keyMissing
}

public typealias SeparatedWorkspaceSessionFactory = @MainActor (
    SeparatedWorkspaceSessionContext
) async throws -> SeparatedWorkspaceSessionActivation

@MainActor
public final class SeparatedWorkspaceSyncCoordinator: ObservableObject {
    @Published public private(set) var entries: [SeparatedWorkspaceEntry] = []
    /// The persisted opt-ins could not be read. Nothing is synced, retired or
    /// persisted until a later read succeeds, so the unreadable bytes and the
    /// data store registry stay exactly as they are.
    @Published public private(set) var isStateUnreadable = false
    /// Most recent retirements, for diagnostics and tests.
    public private(set) var retirements: [UUID: SeparatedWorkspaceRetirementReason] = [:]

    private let base: SyncNamespaceIdentifiers?
    private let stateStore: any SeparatedWorkspaceStateStoring
    private let dataStores: (any SeparatedWorkspaceDataStoreLifecycle)?
    private let sessionFactory: SeparatedWorkspaceSessionFactory?
    private let removeLocalData: (@MainActor (UUID) async -> Void)?
    private var records: [UUID: SeparatedWorkspaceRecord]
    private var sessions: [UUID: any SeparatedWorkspaceSyncSession] = [:]
    private var states: [UUID: SeparatedWorkspaceSyncState] = [:]
    private var passInProgress = false
    /// Account of the most recent successful listing, when known.
    private var currentAccountIdentifier: String?

    /// An unconfigured coordinator (no base identifiers) lists nothing and
    /// never creates a session.
    public init(
        base: SyncNamespaceIdentifiers? = nil,
        stateStore: any SeparatedWorkspaceStateStoring = InMemorySeparatedWorkspaceStateStore(),
        dataStores: (any SeparatedWorkspaceDataStoreLifecycle)? = nil,
        sessionFactory: SeparatedWorkspaceSessionFactory? = nil,
        removeLocalData: (@MainActor (UUID) async -> Void)? = nil
    ) {
        // A base that cannot derive a separated namespace disables the feature.
        self.base = base.flatMap { base in
            SyncNamespace.separatedWorkspace(UUID())?.resolve(base) == nil ? nil : base
        }
        self.stateStore = stateStore
        self.dataStores = dataStores
        self.sessionFactory = sessionFactory
        self.removeLocalData = removeLocalData
        self.records = [:]
        if self.base != nil { adoptPersistedState() }
        publish()
    }

    /// Reads the persisted state. Readable state replaces the in-memory one and
    /// registers its data stores; unreadable state keeps everything paused.
    @discardableResult
    private func adoptPersistedState() -> Bool {
        switch stateStore.loadState() {
        case .unreadable:
            isStateUnreadable = true
            return false
        case let .records(loaded):
            isStateUnreadable = false
            records = Dictionary(
                loaded.map { ($0.workspaceID, $0) }, uniquingKeysWith: { lhs, _ in lhs }
            )
            for id in records.keys { dataStores?.registerSeparatedWorkspace(id) }
            // ADR 0015: restored pages of linked Workspaces open in their
            // Profile's store before the first pass, never in the default one.
            for (workspaceID, profileID) in memberOwners() {
                dataStores?.registerLinkedWorkspace(workspaceID, profileID: profileID)
            }
            return true
        }
    }

    /// While the state is unreadable, reads it again; true once it is readable.
    private func stateIsReadable() -> Bool {
        guard isStateUnreadable else { return true }
        let readable = adoptPersistedState()
        if readable { publish() }
        return readable
    }

    public var isConfigured: Bool { base != nil }

    public var hasActiveSessions: Bool { !sessions.isEmpty }

    public static var stateUnreadableLabel: String {
        CompanionL10n.string(
            "workspace.separated.state_unreadable",
            fallback: "Separated workspace settings can't be read on this device, so their sync is paused."
        )
    }

    public func isSeparatedWorkspace(_ workspaceID: UUID) -> Bool {
        profileID(containing: workspaceID) != nil
    }

    /// The separated Profile (zone) a Workspace belongs to on this device:
    /// its own zone, or the zone that lists it as a linked Workspace.
    /// A zone listing the Workspace as a member wins over its own zone id,
    /// which a founding Workspace keeps after joining another Profile.
    public func profileID(containing workspaceID: UUID) -> UUID? {
        if let owner = memberOwners()[workspaceID] { return owner }
        if records[workspaceID].map({ $0.pendingRetirement == nil }) == true {
            return workspaceID
        }
        return nil
    }

    /// Each listed Workspace's Profile by the membership rule, the same one
    /// the list shows it under.
    private func memberOwners() -> [UUID: UUID] {
        LinkedWorkspaceMembership.resolve(records.values
            .filter { $0.pendingRetirement == nil }
            .flatMap { record in
                (record.members ?? []).map {
                    .init(workspaceID: $0.workspaceID, profileID: record.workspaceID,
                          clock: $0.membershipClock)
                }
            })
    }

    public func identifiers(for workspaceID: UUID) -> SyncNamespaceIdentifiers? {
        guard let base, let namespace = SyncNamespace.separatedWorkspace(workspaceID) else {
            return nil
        }
        return namespace.resolve(base)
    }

    /// Lists the private database's zones. A listing failure changes nothing:
    /// only a successful listing without a zone retires that Workspace.
    @discardableResult
    public func refreshDiscovery(using lister: any CloudKitRecordZoneListing) async -> Bool {
        guard isConfigured, stateIsReadable() else { return false }
        let zoneNames: [String]
        do {
            zoneNames = try await lister.allRecordZoneNames()
        } catch {
            return false
        }
        // An unknown current account (lookup failed or no account) retires
        // nothing: only a listing of a Workspace's own, known account can
        // delete its logins (handoff 026).
        let account = try? await lister.currentAccountIdentifier()
        await applyDiscoveredZoneNames(zoneNames, accountIdentifier: account ?? nil)
        return true
    }

    /// Applies one complete zone listing: new separated zones appear with sync
    /// off; a known Workspace whose zone is gone is retired. The main zone,
    /// foreign zones and malformed names are ignored.
    ///
    /// Assumption (handoff 024 M2): CloudKit's `allRecordZones` is complete
    /// whenever it succeeds, so a missing zone in a successful listing of the
    /// Workspace's own account means the zone was deleted (tombstone retention
    /// on the Mac). Listings of another account pause instead (M1).
    ///
    /// Handoff 026: a missing zone retires its Workspace only when both the
    /// listing's account and the Workspace's recorded owner are known and
    /// equal. Without a known account the listing decides nothing for missing
    /// zones; a Workspace without a recorded owner (created before 024 M1) or
    /// of another owner is paused, never retired. A tombstone in the
    /// Workspace's own zone still retires it (`syncEnabledWorkspaces`).
    public func applyDiscoveredZoneNames(
        _ zoneNames: [String], accountIdentifier account: String? = nil
    ) async {
        guard let base, stateIsReadable() else { return }
        let discovered = Set(zoneNames.compactMap {
            SyncNamespace.separatedWorkspace(fromZoneName: $0, base: base)?.workspaceID
        })
        currentAccountIdentifier = account
        for id in records.keys.sorted(by: { $0.uuidString < $1.uuidString })
            where !discovered.contains(id) {
            guard let account else { continue }
            if records[id]?.accountIdentifier == account {
                await retire(id, reason: .zoneRemoved)
            } else {
                await pauseForOtherAccount(id)
            }
        }
        for id in discovered {
            if records[id] == nil {
                records[id] = SeparatedWorkspaceRecord(workspaceID: id)
                dataStores?.registerSeparatedWorkspace(id)
            }
            if let account { records[id]?.accountIdentifier = account }
            if states[id] == .otherAccount { states[id] = .off }
        }
        await retryPendingRetirements()
        persist()
        publish()
    }

    /// The user's per-Workspace opt-in. Disabling keeps its local data.
    public func setSyncEnabled(_ enabled: Bool, for anyWorkspaceID: UUID) async {
        // ADR 0015: the opt-in belongs to the Profile of a linked Workspace.
        let workspaceID = profileID(containing: anyWorkspaceID) ?? anyWorkspaceID
        guard stateIsReadable(),
              var record = records[workspaceID], record.pendingRetirement == nil else {
            return
        }
        record.syncEnabled = enabled
        records[workspaceID] = record
        persist()
        if enabled {
            await activateIfNeeded(workspaceID)
        } else {
            await sessions.removeValue(forKey: workspaceID)?.cancel()
            states[workspaceID] = .off
        }
        publish()
    }

    /// One pass over every enabled separated Workspace, each in its own
    /// session. Applies tombstones and key loss.
    public func syncEnabledWorkspaces() async {
        guard isConfigured, !passInProgress, stateIsReadable() else { return }
        passInProgress = true
        defer { passInProgress = false }
        await retryPendingRetirements()
        for id in records.keys.sorted(by: { $0.uuidString < $1.uuidString }) {
            guard let record = records[id], record.syncEnabled,
                  record.pendingRetirement == nil else { continue }
            if let account = currentAccountIdentifier,
               let owner = record.accountIdentifier, owner != account {
                await pauseForOtherAccount(id)
                continue
            }
            await activateIfNeeded(id)
            guard let session = sessions[id] else { continue }
            if let present = try? await session.isKeyPresent(), !present {
                await pauseForMissingKey(id)
                continue
            }
            do {
                let snapshot = try await session.sync()
                guard sessions[id] === session else { continue }
                // ADR 0015: the Profile retires only once no live Workspace
                // remains in its zone; its founding one may have left.
                let live = snapshot.workspaces.filter { !$0.isDeleted }
                if live.isEmpty, !snapshot.workspaces.isEmpty {
                    await retire(id, reason: .tombstoned)
                    continue
                }
                if let founder = live.first(where: { $0.id.rawValue == id }) {
                    records[id]?.name = founder.name
                    records[id]?.icon = founder.icon
                }
                if !live.isEmpty {
                    records[id]?.members = live.map {
                        SeparatedWorkspaceMember(
                            workspaceID: $0.id.rawValue, name: $0.name, icon: $0.icon,
                            membershipClock: $0.version.fieldVersions["tombstone"]
                                ?? $0.version.modifiedAt
                        )
                    }
                }
                states[id] = .ready
            } catch {
                states[id] = .failed
            }
        }
        // Each Workspace's pages use the store of the Profile the membership
        // rule picks over every zone, independent of the order synced.
        for (workspaceID, profileID) in memberOwners() {
            dataStores?.registerLinkedWorkspace(workspaceID, profileID: profileID)
        }
        persist()
        publish()
    }

    /// Main sync was switched off: stop every session, keep the opt-ins.
    public func suspendAll() async {
        let active = sessions
        sessions.removeAll()
        for session in active.values { await session.cancel() }
        for id in active.keys { states[id] = .off }
        publish()
    }

    private func activateIfNeeded(_ id: UUID) async {
        guard sessions[id] == nil, let sessionFactory,
              let namespace = SyncNamespace.separatedWorkspace(id),
              let identifiers = identifiers(for: id),
              let base, identifiers.zoneName != base.zoneName,
              identifiers.keychainAccount != base.keychainAccount else {
            if sessions[id] == nil { states[id] = sessionFactory == nil ? .off : .failed }
            return
        }
        states[id] = .activating
        publish()
        let activation: SeparatedWorkspaceSessionActivation
        do {
            activation = try await sessionFactory(.init(
                namespace: namespace, identifiers: identifiers
            ))
        } catch {
            states[id] = .failed
            return
        }
        // The user may have switched it off or it may have been retired meanwhile.
        guard let record = records[id], record.syncEnabled,
              record.pendingRetirement == nil else {
            if case let .ready(session) = activation { await session.cancel() }
            return
        }
        switch activation {
        case let .ready(session):
            sessions[id] = session
            records[id]?.keyObserved = true
            states[id] = .ready
            persist()
        case .waitingForKey:
            states[id] = .waitingForKey
        case .keyMissing:
            states[id] = record.keyObserved ? .keyMissing : .waitingForKey
        }
    }

    /// Stops only the session. The Workspace, its opt-in, its pages, its
    /// website data store and its local data all stay; the next pass tries to
    /// activate it again and resumes once the key is back.
    private func pauseForMissingKey(_ id: UUID) async {
        await sessions.removeValue(forKey: id)?.cancel()
        states[id] = .keyMissing
        publish()
    }

    /// Stops only the session while another iCloud account is signed in.
    /// Nothing is deleted: the Workspace, its opt-in, pages, website data store
    /// and logins stay until its own account returns.
    private func pauseForOtherAccount(_ id: UUID) async {
        await sessions.removeValue(forKey: id)?.cancel()
        states[id] = .otherAccount
        publish()
    }

    private func retire(_ id: UUID, reason: SeparatedWorkspaceRetirementReason) async {
        guard !isStateUnreadable, var record = records[id] else { return }
        record.pendingRetirement = record.pendingRetirement ?? reason
        record.syncEnabled = false
        records[id] = record
        persist()
        await sessions.removeValue(forKey: id)?.cancel()
        states[id] = .off
        do {
            try await dataStores?.removeDataStore(for: id)
        } catch {
            // Stays pending: the store is retried on the next refresh.
            publish()
            return
        }
        await removeLocalData?(id)
        records.removeValue(forKey: id)
        states.removeValue(forKey: id)
        retirements[id] = reason
        persist()
        publish()
    }

    private func retryPendingRetirements() async {
        for record in records.values {
            if let reason = record.pendingRetirement {
                await retire(record.workspaceID, reason: reason)
            }
        }
    }

    private func persist() {
        // Never replace state this build could not read with a blank one.
        guard isConfigured, !isStateUnreadable else { return }
        stateStore.save(records.values.sorted { $0.workspaceID.uuidString < $1.workspaceID.uuidString })
    }

    private func publish() {
        let current = records.values.filter { $0.pendingRetirement == nil }
        // A Workspace live in two zones (a link in flight on another device)
        // lists once, under the Profile the membership rule picks.
        let owners = memberOwners()
        entries = current
            .flatMap { record -> [SeparatedWorkspaceEntry] in
                guard let identifiers = identifiers(for: record.workspaceID) else { return [] }
                let members = record.members.flatMap { $0.isEmpty ? nil : $0 }
                    ?? [SeparatedWorkspaceMember(workspaceID: record.workspaceID,
                                                 name: record.name, icon: record.icon)]
                return members
                    .filter { (owners[$0.workspaceID] ?? record.workspaceID) == record.workspaceID }
                    .map { member in
                        SeparatedWorkspaceEntry(
                            workspaceID: member.workspaceID,
                            identifiers: identifiers,
                            name: member.name,
                            icon: member.icon,
                            syncEnabled: record.syncEnabled,
                            state: states[record.workspaceID] ?? .off,
                            profileID: record.workspaceID,
                            profileName: record.name
                        )
                    }
            }
            .sorted {
                let lhs = $0.displayName.localizedLowercase
                let rhs = $1.displayName.localizedLowercase
                return lhs == rhs ? $0.workspaceID.uuidString < $1.workspaceID.uuidString : lhs < rhs
            }
    }
}
