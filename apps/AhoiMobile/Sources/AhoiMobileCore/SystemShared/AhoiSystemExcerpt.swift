import Foundation

/// The local extract the app writes for its extensions (#69 iOS-10 K3): the
/// favorites of normal Workspaces for the widget and the name of the last
/// active Workspace for the share sheet. No URLs beyond a host, no private
/// tabs, no sync records; it is rebuilt from the app's own state and is never
/// synchronized.
public struct AhoiSystemExcerpt: Codable, Equatable, Sendable {
    public struct Favorite: Codable, Equatable, Hashable, Sendable, Identifiable {
        public let id: UUID
        public let workspaceID: UUID
        public let title: String
        public let host: String
        public let workspaceName: String

        public init(id: UUID, workspaceID: UUID, title: String, host: String, workspaceName: String) {
            self.id = id
            self.workspaceID = workspaceID
            self.title = AhoiSystemAppGroup.clipped(title, limit: AhoiSystemExcerpt.maximumTitleLength)
            self.host = AhoiSystemAppGroup.clipped(host, limit: 253)
            self.workspaceName = AhoiSystemAppGroup.clipped(
                workspaceName, limit: AhoiSystemExcerpt.maximumNameLength
            )
        }

        /// The widget's deep link for this favorite.
        public var link: AhoiSystemLink {
            .favorite(nodeID: id, workspaceID: workspaceID)
        }
    }

    public static let currentVersion = 1
    public static let maximumFavorites = 8
    public static let maximumTitleLength = 120
    public static let maximumNameLength = 80
    static let maximumFileBytes = 32 * 1024
    static let directoryName = "SystemExcerpt"
    static let fileName = "excerpt-v1.json"
    /// WidgetKit `kind` of the favorites widget; the app reloads it by name.
    public static let favoritesWidgetKind = "example.ahoibrowser.widget.favorites"

    public let version: Int
    public let favorites: [Favorite]
    public let lastWorkspaceName: String?

    public init(favorites: [Favorite], lastWorkspaceName: String?) {
        self.version = Self.currentVersion
        self.favorites = Array(favorites.prefix(Self.maximumFavorites))
        self.lastWorkspaceName = lastWorkspaceName
            .map { AhoiSystemAppGroup.clipped($0, limit: Self.maximumNameLength) }
            .flatMap { $0.isEmpty ? nil : $0 }
    }

    public static let empty = AhoiSystemExcerpt(favorites: [], lastWorkspaceName: nil)

    static func fileURL(in containerURL: URL) -> URL {
        containerURL
            .appendingPathComponent(directoryName, isDirectory: true)
            .appendingPathComponent(fileName)
    }

    /// The stored extract, or nil when there is none or it is damaged.
    public static func read(containerURL: URL) -> AhoiSystemExcerpt? {
        guard let data = AhoiSystemAppGroup.boundedRead(
            fileURL(in: containerURL), maximumBytes: maximumFileBytes
        ), let stored = try? JSONDecoder().decode(Self.self, from: data),
              stored.version == currentVersion else { return nil }
        // Re-run the initializers' limits on whatever was stored.
        return AhoiSystemExcerpt(
            favorites: stored.favorites.map {
                Favorite(id: $0.id, workspaceID: $0.workspaceID, title: $0.title,
                         host: $0.host, workspaceName: $0.workspaceName)
            },
            lastWorkspaceName: stored.lastWorkspaceName
        )
    }

    /// Writes atomically; only the app calls this.
    public func write(containerURL: URL) throws {
        _ = try AhoiSystemAppGroup.directory(Self.directoryName, in: containerURL)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys]
        try encoder.encode(self).write(
            to: Self.fileURL(in: containerURL),
            options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication]
        )
    }
}

/// Deep links from the widget into the app. Strictly parsed: anything that is
/// not exactly one of these forms is not a system link.
public enum AhoiSystemLink: Equatable, Hashable, Sendable {
    case favorite(nodeID: UUID, workspaceID: UUID)

    public static let scheme = "ahoibrowser-system"

    public var url: URL {
        switch self {
        case let .favorite(nodeID, workspaceID):
            var components = URLComponents()
            components.scheme = Self.scheme
            components.host = "favorite"
            components.queryItems = [
                URLQueryItem(name: "node", value: nodeID.uuidString.lowercased()),
                URLQueryItem(name: "workspace", value: workspaceID.uuidString.lowercased()),
            ]
            return components.url!
        }
    }

    public init?(url: URL) {
        guard url.absoluteString.utf8.count <= 256,
              let components = URLComponents(url: url, resolvingAgainstBaseURL: false),
              components.scheme == Self.scheme, components.host == "favorite",
              components.user == nil, components.password == nil, components.port == nil,
              components.path.isEmpty, components.fragment == nil,
              let items = components.queryItems, items.count == 2,
              items[0].name == "node", items[1].name == "workspace",
              let node = items[0].value.flatMap(UUID.init(uuidString:)),
              let workspace = items[1].value.flatMap(UUID.init(uuidString:)) else {
            return nil
        }
        self = .favorite(nodeID: node, workspaceID: workspace)
    }

    /// True for any URL using the system scheme, valid or not, so callers can
    /// keep malformed system links away from the web-link path.
    public static func usesSystemScheme(_ url: URL) -> Bool {
        url.scheme?.lowercased() == scheme
    }
}
