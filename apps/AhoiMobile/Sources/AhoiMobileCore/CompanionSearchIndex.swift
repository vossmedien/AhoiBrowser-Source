import Foundation
import AhoiCloudKitSpike

public enum CompanionSearchResultKind: String, Codable, Sendable {
    case workspace
    case folder
    case savedPage
    case bookmark
    case remoteTab
    case history
}

public struct CompanionSearchResult: Codable, Equatable, Hashable, Sendable, Identifiable {
    public let id: UUID
    public let kind: CompanionSearchResultKind
    public let title: String
    public let detail: String
    public let url: String?
    public let deviceName: String?
    public let workspaceName: String?

    public init(
        id: UUID,
        kind: CompanionSearchResultKind,
        title: String,
        detail: String,
        url: String? = nil,
        deviceName: String? = nil,
        workspaceName: String? = nil
    ) {
        self.id = id
        self.kind = kind
        self.title = title
        self.detail = detail
        self.url = url
        self.deviceName = deviceName
        self.workspaceName = workspaceName
    }

    /// False when the detail line would only repeat the title, as for a page
    /// listed by its address; the address stays searchable.
    public var showsDetail: Bool {
        !detail.isEmpty && detail != title
    }
}

/// Search stays local because the URL/title payloads are stored in
/// `CKRecord.encryptedValues` and therefore cannot be server-side queried.
public actor LocalSearchIndex {
    private var records: [CompanionSearchResult] = []
    /// Search normally receives several successive prefixes. Keep normalized
    /// fields only after a record participates in a search, so loading and
    /// rebuilding a snapshot do not duplicate the whole library in memory.
    /// The position is stable for one snapshot and avoids assuming IDs are
    /// unique across result domains.
    private var normalizedFieldsByPosition: [Int: [String]] = [:]
    private var normalizedFieldsLocaleIdentifier: String?
    // Bound payload and collection overhead separately. A sparse query
    // can scan the entire library, including long titles from other devices.
    private var normalizedBytes = 0
    private static let maximumBytes = 2 * 1024 * 1024
    private static let maximumRecords = 4096

    public init() {}

    public func rebuild(snapshot: CompanionSnapshot) {
        var result: [CompanionSearchResult] = []
        result.reserveCapacity(
            snapshot.workspaces.count
                + snapshot.treeNodes.count
                + snapshot.remoteTabs.count
                + snapshot.history.count
        )
        var workspaceNames: [WorkspaceID: String] = [:]
        for workspace in snapshot.workspaces where !workspace.isDeleted {
            workspaceNames[workspace.id] = workspace.name
        }

        for workspace in snapshot.visibleWorkspaces {
            result.append(.init(
                id: workspace.id.rawValue,
                kind: .workspace,
                title: workspace.name,
                detail: CompanionL10n.string(
                    "search.kind.workspace",
                    fallback: "Workspace"
                )
            ))
        }
        for node in snapshot.presentedTreeNodes {
            result.append(.init(
                id: node.id.rawValue,
                kind: node.kind == .folder ? .folder : .savedPage,
                title: Self.displayTitle(node.title, address: node.url),
                detail: node.kind == .folder
                    ? CompanionL10n.string("search.kind.folder", fallback: "Folder")
                    : CompanionL10n.string(
                        "search.kind.saved_page",
                        fallback: "Saved page"
                    ),
                url: node.url,
                workspaceName: workspaceNames[node.workspaceID]
            ))
        }
        for visit in snapshot.visibleHistory {
            result.append(.init(
                id: visit.id.rawValue,
                kind: .history,
                title: Self.displayTitle(visit.title, address: visit.url),
                detail: visit.url,
                url: visit.url
            ))
        }
        for bookmark in snapshot.visibleBookmarks where bookmark.kind == .url {
            result.append(.init(
                id: bookmark.id.rawValue, kind: .bookmark,
                title: Self.displayTitle(bookmark.title, address: bookmark.url),
                detail: CompanionL10n.string("bookmark.library.title", fallback: "Bookmarks"),
                url: bookmark.url
            ))
        }
        for tab in snapshot.visibleRemoteTabs {
            result.append(.init(
                id: tab.id.rawValue,
                kind: .remoteTab,
                title: Self.displayTitle(tab.title, address: tab.url),
                detail: tab.url,
                url: tab.url,
                deviceName: tab.deviceName,
                workspaceName: tab.workspaceName
            ))
        }
        records = result
        normalizedFieldsByPosition.removeAll(keepingCapacity: true)
        normalizedBytes = 0
        normalizedFieldsLocaleIdentifier = nil
    }

    public func search(_ query: String, limit: Int = 50) -> [CompanionSearchResult] {
        guard limit > 0 else { return [] }
        let locale = Locale.current
        let normalizedQuery = Self.normalize(
            query.trimmingCharacters(in: .whitespacesAndNewlines),
            locale: locale
        )
        guard !normalizedQuery.isEmpty else {
            return Array(records.prefix(limit))
        }

        refreshNormalizedFieldCache(for: locale)
        var matches: [CompanionSearchResult] = []
        matches.reserveCapacity(min(limit, records.count))
        for (position, record) in records.enumerated() {
            if Task.isCancelled { return [] }
            if normalizedFields(for: record, at: position, locale: locale)
                .contains(where: { $0.contains(normalizedQuery) }) {
                matches.append(record)
                // `filter(...).prefix(limit)` used to return the first
                // matches in index order. Later matches cannot affect that
                // result, so stopping here keeps ordering while avoiding
                // needless work on large histories.
                if matches.count == limit { break }
            }
        }
        return matches
    }

    private func refreshNormalizedFieldCache(for locale: Locale) {
        guard normalizedFieldsLocaleIdentifier != locale.identifier else { return }
        normalizedFieldsByPosition.removeAll(keepingCapacity: true)
        normalizedBytes = 0
        normalizedFieldsLocaleIdentifier = locale.identifier
    }

    private func normalizedFields(
        for record: CompanionSearchResult,
        at position: Int,
        locale: Locale
    ) -> [String] {
        if let fields = normalizedFieldsByPosition[position] { return fields }
        let fields = [record.title, record.detail]
            + [record.url, record.deviceName, record.workspaceName].compactMap { $0 }
        let normalized = fields.map { Self.normalize($0, locale: locale) }
        if normalizedFieldsByPosition.count < Self.maximumRecords {
            let bytes = normalized.reduce(0) { $0 + $1.utf8.count }
            if bytes <= Self.maximumBytes - normalizedBytes {
                normalizedFieldsByPosition[position] = normalized
                normalizedBytes += bytes
            }
        }
        return normalized
    }

    private static func normalize(_ value: String, locale: Locale) -> String {
        value.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: locale)
    }

    /// A page without a usable title is listed by its address, as in the
    /// history list, so a result row is never blank.
    static func displayTitle(_ title: String, address: String?) -> String {
        guard title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty,
              let address, !address.isEmpty else { return title }
        return address
    }
}
