import Foundation
import AhoiCloudKitSpike

/// Local presentation preferences only. The owner supplies a fresh, correctly
/// scoped projection; nil means unavailable, never permission to use main data.
@MainActor
public final class MobileWorkspaceFavorites {
    public struct Context: Equatable, Sendable {
        public let namespace: SyncNamespace
        public let workspaceID: WorkspaceID
        public let mode: MobileBrowsingMode

        public init(namespace: SyncNamespace, workspaceID: WorkspaceID, mode: MobileBrowsingMode) {
            self.namespace = namespace
            self.workspaceID = workspaceID
            self.mode = mode
        }
    }

    public enum Section: Sendable { case bookmarks, favorites }
    public enum Failure: Error, Equatable {
        case unavailableContext, invalidPreferences, invalidTarget, invalidMove
    }

    private struct Preferences {
        var ids: [TreeNodeID] = []
        var bookmarksVisible = true
        var favoritesVisible = true
    }

    private let defaults: UserDefaults
    private let currentContent: @MainActor () -> (context: Context, nodes: [TreeNode])?

    /// Return nil for an unavailable/deleted workspace or repository. Supply
    /// nodes from this exact namespace, not the shared library as a fallback.
    /// After a successful mutation the UI owner reprojects; this API publishes
    /// no model changes and performs no navigation, network or Sync writes.
    public init(
        defaults: UserDefaults,
        currentContent: @escaping @MainActor () -> (context: Context, nodes: [TreeNode])?
    ) {
        self.defaults = defaults
        self.currentContent = currentContent
    }

    public func referenceIDs(in context: Context) throws -> [TreeNodeID] {
        guard checkedNodes(in: context) != nil else { return [] }
        return try read(context).ids
    }

    public func eligibleNodes(in context: Context) -> [TreeNode] {
        guard let nodes = checkedNodes(in: context) else { return [] }
        return eligible(nodes, in: context)
    }

    public func resolvedNodes(in context: Context) throws -> [TreeNode] {
        guard let nodes = checkedNodes(in: context) else { return [] }
        let byID = Dictionary(uniqueKeysWithValues: eligible(nodes, in: context).map { ($0.id, $0) })
        return try read(context).ids.compactMap { byID[$0] }
    }

    public func isVisible(_ section: Section, in context: Context) throws -> Bool {
        guard checkedNodes(in: context) != nil else { return false }
        let value = try read(context)
        switch section {
        case .bookmarks: return value.bookmarksVisible
        case .favorites: return value.favoritesVisible
        }
    }

    public func setVisible(_ visible: Bool, section: Section, in context: Context) throws {
        _ = try requireNodes(in: context)
        var value = try read(context)
        switch section {
        case .bookmarks: value.bookmarksVisible = visible
        case .favorites: value.favoritesVisible = visible
        }
        write(value, in: context)
    }

    public func add(_ id: TreeNodeID, in context: Context) throws {
        let nodes = try requireNodes(in: context)
        guard eligible(nodes, in: context).contains(where: { $0.id == id }) else {
            throw Failure.invalidTarget
        }
        var value = try read(context)
        guard !value.ids.contains(id) else { return }
        value.ids.append(id)
        write(value, in: context)
    }

    public func remove(_ id: TreeNodeID, in context: Context) throws {
        _ = try requireNodes(in: context)
        var value = try read(context)
        guard value.ids.contains(id) else { return }
        value.ids.removeAll { $0 == id }
        write(value, in: context)
    }

    /// Swap visible neighbors in their stored slots. Dormant references stay
    /// exactly where they were, including when their nodes later reappear.
    public func move(_ id: TreeNodeID, by offset: Int, in context: Context) throws {
        let nodes = try requireNodes(in: context)
        guard offset == -1 || offset == 1 else { throw Failure.invalidMove }
        var value = try read(context)
        let eligibleIDs = Set(eligible(nodes, in: context).map(\.id))
        let visibleIndices = value.ids.indices.filter { eligibleIDs.contains(value.ids[$0]) }
        guard let position = visibleIndices.firstIndex(where: { value.ids[$0] == id }) else {
            throw Failure.invalidTarget
        }
        let neighbor = position + offset
        guard visibleIndices.indices.contains(neighbor) else { return }
        value.ids.swapAt(visibleIndices[position], visibleIndices[neighbor])
        write(value, in: context)
    }

    private func checkedNodes(in expected: Context) -> [TreeNode]? {
        // Reject private access before calling the provider or reading defaults.
        guard expected.mode == .normal, SharedWorkspaceValidation.id(expected.workspaceID.rawValue),
              expected.namespace.isMain || expected.namespace.workspaceID == expected.workspaceID.rawValue,
              let content = currentContent(), content.context == expected else { return nil }
        return content.nodes
    }

    private func requireNodes(in context: Context) throws -> [TreeNode] {
        guard let nodes = checkedNodes(in: context) else { throw Failure.unavailableContext }
        return nodes
    }

    private func eligible(_ nodes: [TreeNode], in context: Context) -> [TreeNode] {
        let counts = Dictionary(grouping: nodes, by: \.id).mapValues(\.count)
        return nodes.filter {
            counts[$0.id] == 1 && SharedWorkspaceValidation.id($0.id.rawValue) &&
                $0.workspaceID == context.workspaceID && !$0.isDeleted &&
                $0.kind == .savedPage && !$0.isTemporary
        }.sorted(by: CompanionTreePosition.precedes)
    }

    private func key(_ context: Context) -> String {
        let namespace = context.namespace.workspaceIDLowercase.map { "workspace-" + $0 } ?? "main"
        return "AhoiMobile.WorkspaceFavorites." + namespace + "." +
            context.workspaceID.rawValue.uuidString.lowercased()
    }

    private func read(_ context: Context) throws -> Preferences {
        guard let stored = defaults.object(forKey: key(context)) else { return Preferences() }
        guard let fields = stored as? [String: Any],
              Set(fields.keys) == ["ids", "bookmarksVisible", "favoritesVisible"],
              let rawIDs = fields["ids"] as? [String],
              let bookmarks = fields["bookmarksVisible"] as? Bool,
              let favorites = fields["favoritesVisible"] as? Bool else {
            throw Failure.invalidPreferences
        }
        var ids: [TreeNodeID] = []
        for raw in rawIDs {
            guard let uuid = UUID(uuidString: raw), uuid.uuidString.lowercased() == raw,
                  SharedWorkspaceValidation.id(uuid) else { throw Failure.invalidPreferences }
            ids.append(TreeNodeID(rawValue: uuid))
        }
        guard Set(ids).count == ids.count else { throw Failure.invalidPreferences }
        return Preferences(ids: ids, bookmarksVisible: bookmarks, favoritesVisible: favorites)
    }

    private func write(_ value: Preferences, in context: Context) {
        // One defaults value per scope; native defaults persists asynchronously.
        // Corrupt/unknown values are rejected by read(), never reset on mutation.
        let fields: [String: Any] = [
            "ids": value.ids.map { $0.rawValue.uuidString.lowercased() },
            "bookmarksVisible": value.bookmarksVisible,
            "favoritesVisible": value.favoritesVisible,
        ]
        defaults.set(fields, forKey: key(context))
    }
}
