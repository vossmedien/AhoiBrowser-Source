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
    }

    public func search(_ query: String, limit: Int = 50) -> [CompanionSearchResult] {
        let normalizedQuery = query.trimmingCharacters(in: .whitespacesAndNewlines)
            .folding(options: [.caseInsensitive, .diacriticInsensitive], locale: .current)
        guard !normalizedQuery.isEmpty else {
            return Array(records.prefix(limit))
        }

        return records.filter { record in
            [record.title, record.detail, record.url, record.deviceName, record.workspaceName]
                .compactMap { $0 }
                .contains {
                    $0.folding(
                        options: [.caseInsensitive, .diacriticInsensitive],
                        locale: .current
                    ).contains(normalizedQuery)
                }
        }.prefix(limit).map { $0 }
    }

    /// A page without a usable title is listed by its address, as in the
    /// history list, so a result row is never blank.
    static func displayTitle(_ title: String, address: String?) -> String {
        guard title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty,
              let address, !address.isEmpty else { return title }
        return address
    }
}
