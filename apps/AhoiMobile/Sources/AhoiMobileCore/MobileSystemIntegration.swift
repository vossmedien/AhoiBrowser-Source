import CoreSpotlight
import Foundation
import UniformTypeIdentifiers
import WidgetKit
import AhoiCloudKitSpike

/// Requests from outside the browser view (#69): the "Search in Ahoi" App
/// Intent, a widget tap and a Spotlight result. They may arrive before the
/// session has loaded, so they wait here until the root view handles them.
@MainActor
public final class MobileSystemRequestCenter: ObservableObject {
    public enum Request: Equatable, Sendable {
        case search(String)
        case favorite(nodeID: UUID, workspaceID: UUID)
        case spotlight(identifier: String)
    }

    public static let shared = MobileSystemRequestCenter()
    static let maximumPending = 8
    static let maximumQueryLength = 1_000

    @Published public private(set) var pending: [Request] = []

    public init() {}

    public func submit(_ request: Request) {
        switch request {
        case let .search(query):
            let trimmed = query.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !trimmed.isEmpty, trimmed.count <= Self.maximumQueryLength else { return }
            enqueue(.search(trimmed))
        case let .spotlight(identifier):
            guard MobileSpotlightEntry.parse(identifier) != nil else { return }
            enqueue(request)
        case .favorite:
            enqueue(request)
        }
    }

    /// The widget's deep link; false when `url` is not a system link at all.
    @discardableResult
    public func submit(systemLink url: URL) -> Bool {
        guard AhoiSystemLink.usesSystemScheme(url) else { return false }
        if case let .favorite(nodeID, workspaceID)? = AhoiSystemLink(url: url) {
            submit(.favorite(nodeID: nodeID, workspaceID: workspaceID))
        }
        return true
    }

    func takeAll() -> [Request] {
        let requests = pending
        if !requests.isEmpty { pending = [] }
        return requests
    }

    private func enqueue(_ request: Request) {
        // The app root and the browser view both receive one widget URL.
        guard pending.count < Self.maximumPending, !pending.contains(request) else { return }
        pending.append(request)
    }
}

/// One Spotlight item: a bookmark or an open tab of a normal Workspace.
public struct MobileSpotlightEntry: Equatable, Hashable, Sendable {
    public enum Kind: String, Sendable { case bookmark, tab }

    public let kind: Kind
    public let id: UUID
    public let title: String
    public let url: URL

    public var uniqueIdentifier: String { kind.rawValue + ":" + id.uuidString.lowercased() }
    public var domainIdentifier: String { Self.domain(kind) }

    static func domain(_ kind: Kind) -> String { "example.ahoibrowser.spotlight." + kind.rawValue }

    public static func parse(_ identifier: String) -> (Kind, UUID)? {
        let parts = identifier.split(separator: ":", omittingEmptySubsequences: false)
        guard parts.count == 2, let kind = Kind(rawValue: String(parts[0])),
              let id = UUID(uuidString: String(parts[1])),
              id.uuidString.lowercased() == parts[1] else { return nil }
        return (kind, id)
    }
}

/// What the system may see, derived from the app's own state. Every function
/// leaves out private tabs and fully separated Workspaces.
enum MobileSystemProjection {
    static let maximumBookmarks = 500
    static let maximumTabs = 200

    static func spotlightEntries(
        bookmarks: [BookmarkRecord],
        tabs: [MobileTabRecord],
        isSeparated: (WorkspaceID?) -> Bool
    ) -> [MobileSpotlightEntry] {
        var entries: [MobileSpotlightEntry] = []
        for bookmark in bookmarks where bookmark.kind == .url && !bookmark.isDeleted {
            guard entries.count < maximumBookmarks,
                  let url = URL(string: bookmark.url), let safe = AhoiSystemAppGroup.acceptableWebURL(url) else {
                continue
            }
            let title = AhoiSystemAppGroup.clipped(bookmark.title, limit: 200)
            entries.append(.init(kind: .bookmark, id: bookmark.id.rawValue,
                                 title: title.isEmpty ? safe.host() ?? safe.absoluteString : title, url: safe))
        }
        var tabCount = 0
        for tab in tabs where tab.mode == .normal && !isSeparated(tab.workspaceID) {
            guard tabCount < maximumTabs else { break }
            guard let value = tab.url, let url = URL(string: value),
                  let safe = AhoiSystemAppGroup.acceptableWebURL(url) else { continue }
            let title = AhoiSystemAppGroup.clipped(tab.displayTitle, limit: 200)
            entries.append(.init(kind: .tab, id: tab.id, title: title, url: safe))
            tabCount += 1
        }
        return entries
    }

    /// Main actor: the favorites resolve through `MobileWorkspaceFavorites`.
    @MainActor
    static func excerpt(
        snapshot: CompanionSnapshot,
        defaults: UserDefaults,
        lastWorkspaceID: WorkspaceID?,
        isSeparated: (WorkspaceID?) -> Bool
    ) -> AhoiSystemExcerpt {
        let workspaces = snapshot.visibleWorkspaces.filter { !isSeparated($0.id) }
        let ordered = workspaces.filter { $0.id == lastWorkspaceID } +
            workspaces.filter { $0.id != lastWorkspaceID }
        let nodes = snapshot.presentedTreeNodes
        var favorites: [AhoiSystemExcerpt.Favorite] = []
        for workspace in ordered where favorites.count < AhoiSystemExcerpt.maximumFavorites {
            let context = MobileWorkspaceFavorites.Context(
                namespace: .main, workspaceID: workspace.id, mode: .normal
            )
            let api = MobileWorkspaceFavorites(defaults: defaults) { (context, nodes) }
            for node in (try? api.resolvedNodes(in: context)) ?? [] {
                guard let value = node.url, let url = URL(string: value),
                      let host = AhoiSystemAppGroup.acceptableWebURL(url)?.host() else { continue }
                favorites.append(.init(
                    id: node.id.rawValue, workspaceID: workspace.id.rawValue,
                    title: node.title.isEmpty ? host : node.title, host: host,
                    workspaceName: workspace.name
                ))
            }
        }
        let lastName = workspaces.first { $0.id == lastWorkspaceID }?.name
        return AhoiSystemExcerpt(favorites: favorites, lastWorkspaceName: lastName)
    }

    /// The tab offered to Handoff: the selected normal tab with a web URL,
    /// outside fully separated Workspaces. Private tabs are never offered.
    static func handoffTab(
        selected: MobileTabRecord?,
        isSeparated: (WorkspaceID?) -> Bool
    ) -> (tab: MobileTabRecord, url: URL)? {
        guard let tab = selected, tab.mode == .normal, !isSeparated(tab.workspaceID),
              let value = tab.url, let url = URL(string: value),
              let safe = AhoiSystemAppGroup.acceptableWebURL(url) else { return nil }
        return (tab, safe)
    }
}

/// Writes the Spotlight index and the widget excerpt. Each write replaces the
/// previous state completely, so a closed tab or a deleted bookmark leaves
/// the index with the next pass.
@MainActor
final class MobileSystemPublisher {
    private let index: CSSearchableIndex
    private let containerURL: URL?
    private var lastSpotlight: [MobileSpotlightEntry]?
    private var lastExcerpt: AhoiSystemExcerpt?
    /// The pass in flight. Passes run one after another, so an older pass can
    /// never re-index its entries after a newer one replaced the domains.
    private var running: Task<Void, Never>?

    init(index: CSSearchableIndex = .default(), containerURL: URL? = AhoiSystemAppGroup.containerURL()) {
        self.index = index
        self.containerURL = containerURL
    }

    func publish(spotlight entries: [MobileSpotlightEntry], excerpt: AhoiSystemExcerpt) async {
        let previous = running
        let pass = Task { @MainActor in
            await previous?.value
            await self.write(spotlight: entries, excerpt: excerpt)
        }
        running = pass
        await pass.value
    }

    private func write(spotlight entries: [MobileSpotlightEntry], excerpt: AhoiSystemExcerpt) async {
        if excerpt != lastExcerpt, let containerURL {
            do {
                try excerpt.write(containerURL: containerURL)
                lastExcerpt = excerpt
                WidgetCenter.shared.reloadTimelines(ofKind: AhoiSystemExcerpt.favoritesWidgetKind)
            } catch {
                lastExcerpt = nil
            }
        }
        guard entries != lastSpotlight, CSSearchableIndex.isIndexingAvailable() else { return }
        lastSpotlight = entries
        let items = entries.map(Self.item)
        do {
            try await index.deleteSearchableItems(withDomainIdentifiers: [
                MobileSpotlightEntry.domain(.bookmark), MobileSpotlightEntry.domain(.tab),
            ])
            if !items.isEmpty { try await index.indexSearchableItems(items) }
        } catch {
            lastSpotlight = nil
        }
    }

    private static func item(_ entry: MobileSpotlightEntry) -> CSSearchableItem {
        let attributes = CSSearchableItemAttributeSet(contentType: .url)
        attributes.title = entry.title
        attributes.displayName = entry.title
        attributes.contentDescription = entry.url.host() ?? entry.url.absoluteString
        attributes.url = entry.url
        let item = CSSearchableItem(
            uniqueIdentifier: entry.uniqueIdentifier,
            domainIdentifier: entry.domainIdentifier,
            attributeSet: attributes
        )
        item.expirationDate = .distantFuture
        return item
    }
}
