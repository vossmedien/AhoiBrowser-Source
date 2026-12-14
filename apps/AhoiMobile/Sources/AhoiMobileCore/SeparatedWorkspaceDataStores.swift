import Foundation
import WebKit

/// What the separated-Workspace coordinator needs from the website-data-store
/// owner. It never sees WebKit, so its lifecycle is testable with a fake.
@MainActor
public protocol SeparatedWorkspaceDataStoreLifecycle: AnyObject {
    /// Workspaces whose pages must open in their own data store. Persisted, so
    /// pages restored at launch never touch the default store before
    /// discovery has run.
    var separatedWorkspaceIDs: Set<UUID> { get }
    func registerSeparatedWorkspace(_ workspaceID: UUID)
    /// ADR 0015: `workspaceID` is a linked Workspace of the separated Profile
    /// `profileID` (its zone id) and opens in that Profile's data store.
    func registerLinkedWorkspace(_ workspaceID: UUID, profileID: UUID)
    /// Closes the Workspace's pages, then removes its data store. Idempotent;
    /// the Workspace stays registered (fail closed) until removal succeeded.
    func removeDataStore(for workspaceID: UUID) async throws
}

extension SeparatedWorkspaceDataStoreLifecycle {
    public func registerLinkedWorkspace(_ workspaceID: UUID, profileID: UUID) {}
}

/// Persistence for the registered separated Workspace ids.
public protocol SeparatedWorkspaceIDStoring: AnyObject, Sendable {
    func load() -> Set<UUID>
    func save(_ ids: Set<UUID>)
    /// ADR 0015: linked Workspace -> separated Profile (zone) id. Nil when the
    /// stored map exists but cannot be read; it is then never overwritten.
    func loadLinks() -> [UUID: UUID]?
    func saveLinks(_ links: [UUID: UUID])
}

extension SeparatedWorkspaceIDStoring {
    public func loadLinks() -> [UUID: UUID]? { [:] }
    public func saveLinks(_ links: [UUID: UUID]) {}
}

public final class InMemorySeparatedWorkspaceIDStore: SeparatedWorkspaceIDStoring,
    @unchecked Sendable {
    private let lock = NSLock()
    private var ids: Set<UUID>

    private var links: [UUID: UUID] = [:]

    public init(_ ids: Set<UUID> = []) { self.ids = ids }
    public func load() -> Set<UUID> { lock.withLock { ids } }
    public func save(_ ids: Set<UUID>) { lock.withLock { self.ids = ids } }
    public func loadLinks() -> [UUID: UUID]? { lock.withLock { links } }
    public func saveLinks(_ links: [UUID: UUID]) { lock.withLock { self.links = links } }
}

public final class UserDefaultsSeparatedWorkspaceIDStore: SeparatedWorkspaceIDStoring,
    @unchecked Sendable {
    public static let key = "AhoiMobile.SeparatedWorkspaces.DataStoreIDs.v1"
    private let defaults: UserDefaults

    public init(defaults: UserDefaults) { self.defaults = defaults }

    public func load() -> Set<UUID> {
        Set((defaults.stringArray(forKey: Self.key) ?? []).compactMap {
            SyncNamespace.separatedWorkspace(lowercaseUUID: $0)?.workspaceID
        })
    }

    public func save(_ ids: Set<UUID>) {
        defaults.set(ids.map { $0.uuidString.lowercased() }.sorted(), forKey: Self.key)
    }

    /// ADR 0015, additive: the v1 id list above and the store identifiers stay
    /// as they are, so logins survive the update.
    public static let linksKey = "AhoiMobile.SeparatedWorkspaces.LinkedWorkspaces.v1"

    public func loadLinks() -> [UUID: UUID]? {
        guard let stored = defaults.object(forKey: Self.linksKey) else { return [:] }
        guard let pairs = stored as? [String: String] else { return nil }
        var links: [UUID: UUID] = [:]
        for (workspace, profile) in pairs {
            guard let workspaceID = SyncNamespace.separatedWorkspace(
                      lowercaseUUID: workspace)?.workspaceID,
                  let profileID = SyncNamespace.separatedWorkspace(
                      lowercaseUUID: profile)?.workspaceID else { return nil }
            links[workspaceID] = profileID
        }
        return links
    }

    public func saveLinks(_ links: [UUID: UUID]) {
        defaults.set(
            Dictionary(uniqueKeysWithValues: links.map {
                ($0.key.uuidString.lowercased(), $0.value.uuidString.lowercased())
            }),
            forKey: Self.linksKey
        )
    }
}

/// Owns one website data store per fully separated Workspace, keyed by the
/// Workspace UUID (ADR 0011 step 4). ADR 0015: a separated Profile's linked
/// Workspaces share the store of its Profile id (the founding Workspace's
/// UUID), so existing stores and logins stay. Generic over the store type so
/// tests run without WebKit; production uses
/// `WKWebsiteDataStore(forIdentifier:)`.
@MainActor
public final class SeparatedWorkspaceDataStoreRegistry<Store: AnyObject>:
    SeparatedWorkspaceDataStoreLifecycle {
    private let makeStore: @MainActor (UUID) -> Store
    private let removeStore: @MainActor (UUID) async throws -> Void
    private let idStore: any SeparatedWorkspaceIDStoring
    private var stores: [UUID: Store] = [:]
    public private(set) var separatedWorkspaceIDs: Set<UUID>
    /// ADR 0015: linked Workspace -> separated Profile id.
    public private(set) var linkedWorkspaces: [UUID: UUID]
    /// The stored map could not be read: it is rebuilt in memory by discovery
    /// and never written over.
    private let linksUnreadable: Bool
    /// Called before a store is removed, so every page using it is closed
    /// first (WebKit refuses to remove a store that is still in use).
    public var willRemoveDataStore: (@MainActor (UUID) async -> Void)?

    public init(
        idStore: any SeparatedWorkspaceIDStoring,
        makeStore: @escaping @MainActor (UUID) -> Store,
        removeStore: @escaping @MainActor (UUID) async throws -> Void
    ) {
        self.idStore = idStore
        self.makeStore = makeStore
        self.removeStore = removeStore
        self.separatedWorkspaceIDs = idStore.load()
        let links = idStore.loadLinks()
        self.linkedWorkspaces = links ?? [:]
        self.linksUnreadable = links == nil
    }

    public func isSeparated(_ workspaceID: UUID?) -> Bool {
        workspaceID.map { profileID(for: $0) != nil } ?? false
    }

    /// The separated Profile (store) a Workspace opens in, or nil for a
    /// Workspace of the main Profile.
    /// A known link wins over the Workspace's own zone id: a founding
    /// Workspace that joined another Profile keeps its id, which still names
    /// the zone (and store) of the Profile it left.
    public func profileID(for workspaceID: UUID) -> UUID? {
        if let profileID = linkedWorkspaces[workspaceID],
           separatedWorkspaceIDs.contains(profileID) {
            return profileID
        }
        return separatedWorkspaceIDs.contains(workspaceID) ? workspaceID : nil
    }

    /// `profileID == workspaceID` is a founding Workspace back in its own
    /// zone: its link to another Profile is dropped.
    public func registerLinkedWorkspace(_ workspaceID: UUID, profileID: UUID) {
        guard SyncNamespace.separatedWorkspace(workspaceID) != nil,
              SyncNamespace.separatedProfile(profileID) != nil else { return }
        registerSeparatedWorkspace(profileID)
        if profileID == workspaceID {
            guard linkedWorkspaces.removeValue(forKey: workspaceID) != nil else { return }
        } else {
            guard linkedWorkspaces[workspaceID] != profileID else { return }
            linkedWorkspaces[workspaceID] = profileID
        }
        if !linksUnreadable { idStore.saveLinks(linkedWorkspaces) }
    }

    public func registerSeparatedWorkspace(_ workspaceID: UUID) {
        guard SyncNamespace.separatedWorkspace(workspaceID) != nil,
              separatedWorkspaceIDs.insert(workspaceID).inserted else { return }
        idStore.save(separatedWorkspaceIDs)
    }

    /// The dedicated store of a registered separated Workspace, shared by the
    /// linked Workspaces of its Profile; nil for any other Workspace, which
    /// then keeps the normal store.
    public func dataStore(for workspaceID: UUID) -> Store? {
        guard let profileID = profileID(for: workspaceID) else { return nil }
        if let store = stores[profileID] { return store }
        let store = makeStore(profileID)
        stores[profileID] = store
        return store
    }

    /// `workspaceID` is the separated Profile (zone) id. Its linked
    /// Workspaces' pages close first, then the store goes.
    public func removeDataStore(for workspaceID: UUID) async throws {
        let linked = linkedWorkspaces.filter { $0.value == workspaceID }.keys
        for member in linked.sorted(by: { $0.uuidString < $1.uuidString })
            where member != workspaceID {
            await willRemoveDataStore?(member)
        }
        // A founding Workspace that joined another Profile keeps its pages.
        if profileID(for: workspaceID) == workspaceID {
            await willRemoveDataStore?(workspaceID)
        }
        stores.removeValue(forKey: workspaceID)
        try await removeStore(workspaceID)
        if separatedWorkspaceIDs.remove(workspaceID) != nil {
            idStore.save(separatedWorkspaceIDs)
        }
        if !linked.isEmpty {
            for member in linked { linkedWorkspaces.removeValue(forKey: member) }
            if !linksUnreadable { idStore.saveLinks(linkedWorkspaces) }
        }
    }
}

public typealias MobileSeparatedWorkspaceDataStores =
    SeparatedWorkspaceDataStoreRegistry<WKWebsiteDataStore>

extension SeparatedWorkspaceDataStoreRegistry where Store == WKWebsiteDataStore {
    /// Production registry: `WKWebsiteDataStore(forIdentifier:)` keyed by the
    /// Workspace UUID, never `.default()`. A missing store counts as removed.
    public static func webKit(
        idStore: any SeparatedWorkspaceIDStoring
    ) -> SeparatedWorkspaceDataStoreRegistry<WKWebsiteDataStore> {
        .init(
            idStore: idStore,
            makeStore: { WKWebsiteDataStore(forIdentifier: $0) },
            removeStore: { workspaceID in
                let existing = await WKWebsiteDataStore.allDataStoreIdentifiers
                guard existing.contains(workspaceID) else { return }
                try await WKWebsiteDataStore.remove(forIdentifier: workspaceID)
            }
        )
    }
}
