import Foundation
import AhoiCloudKitSpike

/// The desktop portable_workspace_bundle v1 file, independent of Sync records.
/// Detached values support preview/export only; decoding grants no write,
/// navigation, namespace or private-data authority.
public enum MobilePortableWorkspaceCodec {
    public static let maximumBytes = 16 * 1_024 * 1_024
    public enum Failure: Error, Equatable { case invalidBundle, sizeLimit, rootPathRequiresPreparation }

    /// A previewable, explicit root-path change; not a GURL canonicalization
    /// result. The owner must deliberately adopt preparedTarget before Encode.
    public struct RootTargetPreparation: Equatable, Sendable {
        public let original: SharedTabTarget
        public let preparedTarget: SharedTabTarget
        public var addsRootSlash: Bool { original != preparedTarget }
    }

    /// Only adds a missing HTTP(S) root slash, retaining every other URL byte.
    /// No runtime target or bundle is modified. This does not certify the rest
    /// of Chromium's canonical URL rules; paired native validation stays required.
    public static func prepareRootTargetForExport(_ target: SharedTabTarget) throws -> RootTargetPreparation {
        try target.validate()
        guard target.kind == .web, let components = URLComponents(string: target.url) else {
            throw Failure.invalidBundle
        }
        guard components.percentEncodedPath.isEmpty else {
            return RootTargetPreparation(original: target, preparedTarget: target)
        }
        // A validated HTTP(S) URL with no path has only authority before ?/#.
        // Insert one character instead of reserializing unrelated components.
        var url = target.url
        let boundary = url.firstIndex(where: { $0 == "?" || $0 == "#" }) ?? url.endIndex
        url.insert("/", at: boundary)
        let prepared = try SharedTabTarget(kind: .web, url: url)
        guard URLComponents(string: prepared.url)?.percentEncodedPath == "/" else {
            throw Failure.invalidBundle
        }
        return RootTargetPreparation(original: target, preparedTarget: prepared)
    }

    public struct Workspace: Equatable, Sendable {
        public var id: WorkspaceID
        public var name: String
        public var icon: String
        public var sortKey: String
        public var accentARGB: UInt32?
        public var archivePolicy: SharedArchivePolicy

        public init(id: WorkspaceID, name: String, icon: String, sortKey: String,
                    accentARGB: UInt32? = nil, archivePolicy: SharedArchivePolicy = .never) {
            self.id = id; self.name = name; self.icon = icon; self.sortKey = sortKey
            self.accentARGB = accentARGB; self.archivePolicy = archivePolicy
        }
    }

    public struct Node: Equatable, Sendable {
        public var id: TreeNodeID
        public var workspaceID: WorkspaceID
        public var parentID: TreeNodeID?
        public var kind: TreeNodeKind
        public var title: String
        public var icon: String
        public var sortKey: String
        public var accentARGB: UInt32?
        public var isTemporary: Bool
        public var target: SharedTabTarget?
        public var homeTarget: SharedTabTarget?

        public init(id: TreeNodeID, workspaceID: WorkspaceID, parentID: TreeNodeID? = nil,
                    kind: TreeNodeKind, title: String, icon: String, sortKey: String,
                    accentARGB: UInt32? = nil, isTemporary: Bool = false,
                    target: SharedTabTarget? = nil, homeTarget: SharedTabTarget? = nil) {
            self.id = id; self.workspaceID = workspaceID; self.parentID = parentID
            self.kind = kind; self.title = title; self.icon = icon; self.sortKey = sortKey
            self.accentARGB = accentARGB; self.isTemporary = isTemporary
            self.target = target; self.homeTarget = homeTarget
        }
    }

    public struct Archive: Equatable, Sendable {
        public var id: UUID
        public var snapshot: SharedArchiveSnapshot
        public var reason: SharedArchiveReason
        public var archivedAtWindowsMicroseconds: Int64

        public init(id: UUID, snapshot: SharedArchiveSnapshot, reason: SharedArchiveReason,
                    archivedAtWindowsMicroseconds: Int64) {
            self.id = id; self.snapshot = snapshot; self.reason = reason
            self.archivedAtWindowsMicroseconds = archivedAtWindowsMicroseconds
        }
    }

    /// Explicit portable values, never a CompanionSnapshot or versioned record.
    /// Callers supply consciously selected normal data; no runtime is inspected.
    public struct Bundle: Equatable, Sendable {
        public var workspaces: [Workspace]
        public var nodes: [Node]
        public var splits: [SharedSplitMetadata]
        public var archives: [Archive]

        public init(workspaces: [Workspace], nodes: [Node],
                    splits: [SharedSplitMetadata] = [], archives: [Archive] = []) {
            self.workspaces = workspaces; self.nodes = nodes
            self.splits = splits; self.archives = archives
        }

        public var pageCount: Int { nodes.filter { $0.kind == .savedPage }.count }
        public var folderCount: Int { nodes.filter { $0.kind == .folder }.count }
    }

    public static func decode(_ data: Data) throws -> Bundle {
        guard !data.isEmpty, data.count <= maximumBytes else { throw Failure.sizeLimit }
        let root = try dictionary(JSONSerialization.jsonObject(with: data))
        try keys(root, required: ["format", "version", "workspaces", "nodes", "splits", "archives"])
        guard try string(root, "format") == "ahoi-workspaces",
              try integer(root, "version") == 1 else { throw Failure.invalidBundle }
        let workspaces = try array(root, "workspaces", maximum: 128)
        guard !workspaces.isEmpty else { throw Failure.invalidBundle }
        let nodes = try array(root, "nodes", maximum: 10_000)
        let splits = try array(root, "splits", maximum: 2_500)
        let archives = try array(root, "archives", maximum: 10_000)
        let value = try Bundle(
            workspaces: workspaces.map { raw in
                let d = try dictionary(raw)
                try keys(d, required: ["id", "name", "icon", "sort_key", "archive_policy"],
                         optional: ["accent_argb"])
                guard let policy = try SharedArchivePolicy(rawValue: integer(d, "archive_policy")) else {
                    throw Failure.invalidBundle
                }
                return try Workspace(id: WorkspaceID(rawValue: uuid(d, "id")),
                                     name: string(d, "name"), icon: string(d, "icon"),
                                     sortKey: string(d, "sort_key"), accentARGB: accent(d),
                                     archivePolicy: policy)
            },
            nodes: nodes.map { try readNode(dictionary($0)) },
            splits: splits.map { try readSplit(dictionary($0)) },
            archives: archives.map { try readArchive(dictionary($0)) })
        // The desktop also uses its encoder as the final graph/allowlist gate.
        _ = try encode(value)
        return value
    }

    public static func encode(_ value: Bundle) throws -> Data {
        let root = try object(value)
        let data = try JSONSerialization.data(withJSONObject: root, options: [.sortedKeys, .withoutEscapingSlashes])
        guard data.count <= maximumBytes else { throw Failure.sizeLimit }
        return data
    }

    /// A complete-workspace selection for preview. It has no import/commit effect.
    public static func select(_ ids: [WorkspaceID], from value: Bundle) throws -> Bundle {
        _ = try encode(value)
        let selected = Set(ids)
        guard !ids.isEmpty, selected.count == ids.count,
              selected.isSubset(of: Set(value.workspaces.map(\.id))) else {
            throw Failure.invalidBundle
        }
        return Bundle(workspaces: value.workspaces.filter { selected.contains($0.id) },
                      nodes: value.nodes.filter { selected.contains($0.workspaceID) },
                      splits: value.splits.filter { selected.contains($0.workspaceID) },
                      archives: value.archives.filter { selected.contains($0.snapshot.workspaceID) })
    }

    private struct StringBudget {
        var consumed = 0
        mutating func charge(_ text: String, limit: Int, utf16: Bool = false) throws {
            // Match desktop's conservative UTF-16 accounting for live labels;
            // archive labels, sort keys and URLs are charged as UTF-8 bytes.
            let count = utf16 ? text.utf16.count : text.utf8.count
            let cost = utf16 ? count * 3 : count
            guard count <= limit, cost <= 8 * 1_024 * 1_024 - consumed else {
                throw Failure.sizeLimit
            }
            consumed += cost
        }
        mutating func sortKey(_ text: String) throws {
            try charge(text, limit: 1_024)
            guard !text.isEmpty, text.utf8.allSatisfy({ (0x21...0x7e).contains($0) }) else {
                throw Failure.invalidBundle
            }
        }
    }

    private static func object(_ value: Bundle) throws -> [String: Any] {
        guard !value.workspaces.isEmpty, value.workspaces.count <= 128,
              value.nodes.count <= 10_000, value.splits.count <= 2_500,
              value.archives.count <= 10_000 else { throw Failure.sizeLimit }
        var budget = StringBudget()
        var workspaceIDs = Set<WorkspaceID>(), nodeIDs = Set<TreeNodeID>()
        var folders: [TreeNodeID: WorkspaceID] = [:], pages: [TreeNodeID: WorkspaceID] = [:]
        let workspaces: [[String: Any]] = try value.workspaces.map { w in
            guard SharedWorkspaceValidation.id(w.id.rawValue), workspaceIDs.insert(w.id).inserted else {
                throw Failure.invalidBundle
            }
            try budget.charge(w.name, limit: 65_536, utf16: true)
            try budget.charge(w.icon, limit: 256, utf16: true)
            try budget.sortKey(w.sortKey)
            var d: [String: Any] = ["id": text(w.id.rawValue), "name": w.name, "icon": w.icon,
                                    "sort_key": w.sortKey, "archive_policy": w.archivePolicy.rawValue]
            if let accent = w.accentARGB { d["accent_argb"] = hex(accent) }
            return d
        }
        for n in value.nodes {
            guard SharedWorkspaceValidation.id(n.id.rawValue), nodeIDs.insert(n.id).inserted,
                  workspaceIDs.contains(n.workspaceID), !n.title.isEmpty else { throw Failure.invalidBundle }
            try budget.charge(n.title, limit: 65_536, utf16: true)
            try budget.charge(n.icon, limit: 256, utf16: true)
            try budget.sortKey(n.sortKey)
            if n.kind == .folder { folders[n.id] = n.workspaceID } else { pages[n.id] = n.workspaceID }
        }
        let parents = Dictionary(uniqueKeysWithValues: value.nodes.filter { $0.kind == .folder }
            .map { ($0.id, $0.parentID) })
        for n in value.nodes {
            try validParent(n.parentID, workspace: n.workspaceID, folders: folders)
            var parent = n.parentID
            var depth = 0
            // At most 64 parent hops per node, as in the desktop file contract.
            while let id = parent {
                depth += 1
                guard depth <= 64, id != n.id, let next = parents[id] else { throw Failure.invalidBundle }
                parent = next
            }
        }
        let nodes: [[String: Any]] = try value.nodes.map { n in
            var d: [String: Any] = ["id": text(n.id.rawValue), "workspace_id": text(n.workspaceID.rawValue),
                                    "kind": n.kind == .folder ? "folder" : "page", "title": n.title,
                                    "icon": n.icon, "sort_key": n.sortKey]
            if let parent = n.parentID { d["parent_id"] = text(parent.rawValue) }
            if let accent = n.accentARGB { d["accent_argb"] = hex(accent) }
            if n.kind == .folder {
                guard !n.isTemporary, n.target == nil, n.homeTarget == nil else { throw Failure.invalidBundle }
            } else {
                guard let target = n.target else { throw Failure.invalidBundle }
                d["is_temporary"] = n.isTemporary
                d["target"] = try targetObject(target, temporary: n.isTemporary, budget: &budget)
                if let home = n.homeTarget {
                    guard home.kind == .web else { throw Failure.invalidBundle }
                    d["home_target"] = try targetObject(home, temporary: false, budget: &budget)
                }
            }
            return d
        }
        var splitIDs = Set<UUID>()
        let splits: [[String: Any]] = try value.splits.map { split in
            guard splitIDs.insert(split.id).inserted, workspaceIDs.contains(split.workspaceID) else {
                throw Failure.invalidBundle
            }
            return try splitObject(split, pages: pages)
        }
        var archiveIDs = Set<UUID>(), archivedPageIDs = Set<TreeNodeID>()
        let archives: [[String: Any]] = try value.archives.map { archive in
            let snapshot = archive.snapshot
            try snapshot.validate()
            guard archiveIDs.insert(archive.id).inserted, workspaceIDs.contains(snapshot.workspaceID),
                  archive.id == (try snapshot.archiveID()),
                  archive.archivedAtWindowsMicroseconds > DesktopWirePayloadCodec.windowsToUnixMicroseconds else {
                throw Failure.invalidBundle
            }
            let items: [[String: Any]] = try snapshot.pages.map { p in
                guard !nodeIDs.contains(p.treeNodeID), archivedPageIDs.insert(p.treeNodeID).inserted,
                      !p.title.isEmpty else { throw Failure.invalidBundle }
                try validParent(p.parentID, workspace: snapshot.workspaceID, folders: folders)
                try budget.charge(p.title, limit: 65_536)
                try budget.sortKey(p.sortKey)
                var d: [String: Any] = ["id": text(p.treeNodeID.rawValue), "sort_key": p.sortKey,
                                        "title": p.title,
                                        "target": try targetObject(p.target, temporary: true, budget: &budget)]
                if let parent = p.parentID { d["parent_id"] = text(parent.rawValue) }
                if let home = p.homeTarget {
                    guard home.kind == .web else { throw Failure.invalidBundle }
                    d["home_target"] = try targetObject(home, temporary: false, budget: &budget)
                }
                return d
            }
            var d: [String: Any] = ["id": text(archive.id), "workspace_id": text(snapshot.workspaceID.rawValue),
                                    "reason": archive.reason.rawValue,
                                    "archived_at_us": String(archive.archivedAtWindowsMicroseconds), "pages": items]
            if let split = snapshot.split {
                guard splitIDs.insert(split.id).inserted else { throw Failure.invalidBundle }
                let archived = Dictionary(uniqueKeysWithValues: snapshot.pages.map { ($0.treeNodeID, snapshot.workspaceID) })
                d["split"] = try splitObject(split, pages: archived)
            }
            return d
        }
        return ["format": "ahoi-workspaces", "version": 1, "workspaces": workspaces,
                "nodes": nodes, "splits": splits, "archives": archives]
    }

    private static func targetObject(_ target: SharedTabTarget, temporary: Bool,
                                     budget: inout StringBudget) throws -> [String: Any] {
        try target.validatePage(isTemporary: temporary)
        guard target.kind != .localOnly else { throw Failure.invalidBundle }
        if target.kind == .web {
            guard let components = URLComponents(string: target.url) else { throw Failure.invalidBundle }
            guard !components.percentEncodedPath.isEmpty else { throw Failure.rootPathRequiresPreparation }
        }
        try budget.charge(target.url, limit: 131_072)
        return target.kind == .newTab ? ["kind": "new-tab"] : ["kind": "web", "url": target.url]
    }

    private static func splitObject(_ split: SharedSplitMetadata,
                                    pages: [TreeNodeID: WorkspaceID]) throws -> [String: Any] {
        try split.validate()
        guard split.topology.memberIDs.allSatisfy({ pages[$0] == split.workspaceID }) else {
            throw Failure.invalidBundle
        }
        return ["id": text(split.id), "workspace_id": text(split.workspaceID.rawValue),
                "member_ids": split.topology.memberIDs.map { text($0.rawValue) },
                "axis": split.topology.axis.rawValue, "arrangement": split.topology.arrangement.rawValue,
                "primary_ratio": Int(split.ratios.primary), "secondary_ratio": Int(split.ratios.secondary)]
    }

    private static func validParent(_ parent: TreeNodeID?, workspace: WorkspaceID,
                                    folders: [TreeNodeID: WorkspaceID]) throws {
        if let parent, folders[parent] != workspace { throw Failure.invalidBundle }
    }

    private static func readNode(_ d: [String: Any]) throws -> Node {
        let kind = try string(d, "kind")
        let base: Set<String> = ["id", "workspace_id", "kind", "title", "icon", "sort_key"]
        guard kind == "page" || kind == "folder" else { throw Failure.invalidBundle }
        try keys(d, required: kind == "page" ? base.union(["is_temporary", "target"]) : base,
                 optional: kind == "page" ? ["parent_id", "accent_argb", "home_target"] : ["parent_id", "accent_argb"])
        return try Node(id: TreeNodeID(rawValue: uuid(d, "id")),
                        workspaceID: WorkspaceID(rawValue: uuid(d, "workspace_id")),
                        parentID: parent(d), kind: kind == "page" ? .savedPage : .folder,
                        title: string(d, "title"), icon: string(d, "icon"), sortKey: string(d, "sort_key"),
                        accentARGB: accent(d),
                        isTemporary: kind == "page" ? SharedTabWireReadPolicy.strictBoolean(d, key: "is_temporary") : false,
                        target: kind == "page" ? readTarget(dictionary(d["target"])) : nil,
                        homeTarget: optionalTarget(d, "home_target"))
    }

    private static func readSplit(_ d: [String: Any]) throws -> SharedSplitMetadata {
        try keys(d, required: ["id", "workspace_id", "member_ids", "axis", "arrangement", "primary_ratio", "secondary_ratio"])
        guard let axis = try SharedSplitAxis(rawValue: integer(d, "axis")),
              let arrangement = try SharedSplitArrangement(rawValue: integer(d, "arrangement")) else {
            throw Failure.invalidBundle
        }
        let members = try array(d, "member_ids", maximum: 4)
        let primary = try integer(d, "primary_ratio"), secondary = try integer(d, "secondary_ratio")
        guard (2...4).contains(members.count), (0...1_000_000).contains(primary),
              (0...1_000_000).contains(secondary) else { throw Failure.invalidBundle }
        return try SharedSplitMetadata(id: uuid(d, "id"), workspaceID: WorkspaceID(rawValue: uuid(d, "workspace_id")),
            topology: SharedSplitTopology(memberIDs: members.map { TreeNodeID(rawValue: try uuid(["id": $0], "id")) },
                                          axis: axis, arrangement: arrangement),
            ratios: SharedSplitRatios(primary: UInt32(primary), secondary: UInt32(secondary)))
    }

    private static func readArchive(_ d: [String: Any]) throws -> Archive {
        try keys(d, required: ["id", "workspace_id", "reason", "archived_at_us", "pages"], optional: ["split"])
        guard let reason = try SharedArchiveReason(rawValue: integer(d, "reason")),
              let time = try Int64(string(d, "archived_at_us")) else { throw Failure.invalidBundle }
        let pages = try array(d, "pages", maximum: 4).map { raw -> SharedArchivePageSnapshot in
            let p = try dictionary(raw)
            try keys(p, required: ["id", "sort_key", "title", "target"], optional: ["parent_id", "home_target"])
            return try SharedArchivePageSnapshot(treeNodeID: TreeNodeID(rawValue: uuid(p, "id")),
                parentID: parent(p), sortKey: string(p, "sort_key"), title: string(p, "title"),
                target: readTarget(dictionary(p["target"])), homeTarget: optionalTarget(p, "home_target"))
        }
        let split = try d["split"].map { try readSplit(dictionary($0)) }
        return try Archive(id: uuid(d, "id"),
            snapshot: SharedArchiveSnapshot(workspaceID: WorkspaceID(rawValue: uuid(d, "workspace_id")), pages: pages, split: split),
            reason: reason, archivedAtWindowsMicroseconds: time)
    }

    private static func readTarget(_ d: [String: Any]) throws -> SharedTabTarget {
        switch try string(d, "kind") {
        case "web":
            try keys(d, required: ["kind", "url"])
            return try SharedTabTarget(kind: .web, url: string(d, "url"))
        case "new-tab":
            try keys(d, required: ["kind"])
            return try SharedTabTarget(kind: .newTab, url: "")
        default: throw Failure.invalidBundle
        }
    }

    private static func optionalTarget(_ d: [String: Any], _ key: String) throws -> SharedTabTarget? {
        // Wrong-type optionals are rejected, never silently dropped as metadata.
        try d[key].map { try readTarget(dictionary($0)) }
    }

    private static func parent(_ d: [String: Any]) throws -> TreeNodeID? {
        try d["parent_id"].map { _ in TreeNodeID(rawValue: try uuid(d, "parent_id")) }
    }

    private static func accent(_ d: [String: Any]) throws -> UInt32? {
        guard let raw = d["accent_argb"] else { return nil }
        guard let s = raw as? String, s.utf8.count == 8,
              s.utf8.allSatisfy({ (48...57).contains($0) || (65...70).contains($0) || (97...102).contains($0) }),
              let value = UInt32(s, radix: 16) else { throw Failure.invalidBundle }
        return value
    }

    private static func dictionary(_ value: Any?) throws -> [String: Any] {
        guard let d = value as? [String: Any] else { throw Failure.invalidBundle }
        return d
    }
    private static func keys(_ d: [String: Any], required: Set<String>, optional: Set<String> = []) throws {
        let actual = Set(d.keys)
        guard required.isSubset(of: actual), actual.isSubset(of: required.union(optional)) else { throw Failure.invalidBundle }
    }
    private static func array(_ d: [String: Any], _ key: String, maximum: Int) throws -> [Any] {
        guard let a = d[key] as? [Any], a.count <= maximum else { throw Failure.invalidBundle }
        return a
    }
    private static func string(_ d: [String: Any], _ key: String) throws -> String {
        guard let s = d[key] as? String else { throw Failure.invalidBundle }
        return s
    }
    private static func integer(_ d: [String: Any], _ key: String) throws -> Int {
        guard let n = d[key] as? NSNumber, !["f", "d"].contains(String(cString: n.objCType)) else { throw Failure.invalidBundle }
        let value = try SharedTabWireReadPolicy.strictInteger(d, key: key)
        guard value >= Int(Int32.min) && value <= Int(Int32.max) else { throw Failure.invalidBundle }
        return value
    }
    private static func uuid(_ d: [String: Any], _ key: String) throws -> UUID {
        try SharedTabWireReadPolicy.strictUUID(d, key: key)
    }
    private static func text(_ id: UUID) -> String { id.uuidString.lowercased() }
    private static func hex(_ value: UInt32) -> String { String(format: "%08x", value) }
}
