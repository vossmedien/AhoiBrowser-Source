import Foundation
import AhoiCloudKitSpike

/// The user-facing half of the desktop portable Workspace file: a detached
/// export selection, a conflict preview and one additive repository commit.
/// Analysis never writes; the repository re-validates it under the single
/// mutation lock and saves the complete candidate once.
public enum MobilePortableWorkspaceTransfer {
    public typealias Bundle = MobilePortableWorkspaceCodec.Bundle
    public typealias PortableWorkspace = MobilePortableWorkspaceCodec.Workspace
    public typealias PortableNode = MobilePortableWorkspaceCodec.Node
    public typealias PortableArchive = MobilePortableWorkspaceCodec.Archive

    public enum Failure: Error, Equatable {
        case emptySelection, unknownSelection, conflict, invalidFile
    }

    public enum Destination: Equatable, Sendable { case new, identical, conflict }

    public struct WorkspaceDestination: Equatable, Sendable {
        public let id: WorkspaceID
        public let name: String
        public let destination: Destination
    }

    public struct Analysis: Equatable, Sendable {
        public let workspaces: [WorkspaceDestination]
        public let newNodes: Int
        public let identicalNodes: Int
        public let conflictingNodes: Int
        public let newSplits: Int
        public let identicalSplits: Int
        public let conflictingSplits: Int
        public let newArchives: Int
        public let identicalArchives: Int
        public let conflictingArchives: Int

        public var hasConflicts: Bool {
            conflictingNodes + conflictingSplits + conflictingArchives > 0 ||
                workspaces.contains { $0.destination == .conflict }
        }
        public var hasChanges: Bool {
            workspaces.contains { $0.destination == .new } ||
                newNodes + newSplits + newArchives > 0
        }
    }

    public struct Export: Sendable {
        public let data: Data
        public let workspaceCount: Int
        public let pageCount: Int
        public let folderCount: Int
        public let archiveCount: Int
        /// Deliberately left out local-only targets, empty titles, invalid
        /// opaque sort keys and archives without a portable root path; the UI
        /// shows the count instead of failing the whole export.
        public let excludedEntries: Int
    }

    /// Builds the portable file for explicitly selected live Workspaces. Only
    /// data the desktop format can carry is included; `localOnly` pages,
    /// empty titles and non-printable opaque keys are counted, not rewritten.
    public static func export(
        from snapshot: CompanionSnapshot,
        workspaceIDs: [WorkspaceID],
        includeTemporary: Bool,
        includeArchives: Bool
    ) throws -> Export {
        let selected = Set(workspaceIDs)
        guard !workspaceIDs.isEmpty, selected.count == workspaceIDs.count else {
            throw Failure.emptySelection
        }
        let workspaces = snapshot.visibleWorkspaces.filter { selected.contains($0.id) }
        guard workspaces.count == selected.count else { throw Failure.unknownSelection }
        var excluded = 0

        let portableWorkspaces = try workspaces.map { workspace -> PortableWorkspace in
            guard portableSortKey(workspace.sortKey) else { throw Failure.invalidFile }
            return PortableWorkspace(
                id: workspace.id, name: workspace.name, icon: workspace.icon,
                sortKey: workspace.sortKey, accentARGB: argb(workspace.accent),
                archivePolicy: workspace.archivePolicy
            )
        }

        var nodes: [PortableNode] = []
        var retained = Set<TreeNodeID>()
        for node in snapshot.visibleTreeNodes where selected.contains(node.workspaceID) {
            // Leaving temporary tabs out is a selection, not an exclusion.
            guard includeTemporary || !node.isTemporary else { continue }
            guard portableSortKey(node.syncSortKey), !node.title.isEmpty,
                  let portable = try? portableNode(node) else {
                excluded += 1
                continue
            }
            nodes.append(portable)
            retained.insert(node.id)
        }
        // A child whose parent folder was excluded cannot be imported alone.
        prune: while true {
            let parents = Set(nodes.filter { $0.kind == .folder }.map(\.id))
            let orphans = nodes.filter { $0.parentID.map { !parents.contains($0) } == true }
            guard !orphans.isEmpty else { break prune }
            for orphan in orphans {
                retained.remove(orphan.id)
                nodes.removeAll { $0.id == orphan.id }
                excluded += 1
            }
        }

        let portableNodeIDs = Set(nodes.map(\.id))
        let splits = snapshot.splitGroups.filter { split in
            !split.isDeleted && selected.contains(split.workspaceID) &&
                split.topology.memberIDs.allSatisfy { portableNodeIDs.contains($0) }
        }.map { $0.portableMetadata }

        var archives: [PortableArchive] = []
        if includeArchives {
            for record in snapshot.archiveEntries where
                !record.isDeleted && !record.restored &&
                selected.contains(record.snapshot.workspaceID) {
                guard record.snapshot.pages.allSatisfy({
                    portableTarget($0.target) && exportableRootPath($0.target) &&
                        ($0.homeTarget.map { $0.kind == .web && exportableRootPath($0) } ?? true) &&
                        portableSortKey($0.sortKey) && !$0.title.isEmpty
                }), record.snapshot.pages.allSatisfy({ !portableNodeIDs.contains($0.treeNodeID) }) else {
                    excluded += 1
                    continue
                }
                archives.append(PortableArchive(
                    id: record.id, snapshot: record.snapshot, reason: record.reason,
                    archivedAtWindowsMicroseconds: record.archivedAtWindowsMicroseconds
                ))
            }
        }

        let bundle = Bundle(
            workspaces: portableWorkspaces, nodes: nodes, splits: splits, archives: archives
        )
        do {
            return Export(
                data: try MobilePortableWorkspaceCodec.encode(bundle),
                workspaceCount: bundle.workspaces.count,
                pageCount: bundle.pageCount, folderCount: bundle.folderCount,
                archiveCount: bundle.archives.count, excludedEntries: excluded
            )
        } catch {
            throw Failure.invalidFile
        }
    }

    /// Mirrors `AnalyzePortableWorkspaceDestination`: only conflict-free
    /// additions are importable, an identical replay stays a no-op and a
    /// changed existing identity is never overwritten or reidentified.
    public static func analyze(
        _ bundle: Bundle, in snapshot: CompanionSnapshot
    ) -> Analysis {
        let liveWorkspaces = snapshot.workspaces.filter { !$0.isDeleted }
        let workspacesByID = Dictionary(
            snapshot.workspaces.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first }
        )
        var kinds = Dictionary(uniqueKeysWithValues: bundle.workspaces.map {
            ($0.id, Destination.new)
        })
        for workspace in bundle.workspaces {
            if let existing = workspacesByID[workspace.id] {
                // A deleted or changed existing identity is never recreated.
                kinds[workspace.id] =
                    !existing.isDeleted && same(workspace, existing) ? .identical : .conflict
            } else if liveWorkspaces.contains(where: { $0.name == workspace.name }) {
                kinds[workspace.id] = .conflict
            }
        }

        let existingNodes = Dictionary(
            snapshot.treeNodes.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first }
        )
        var newNodes = 0, identicalNodes = 0, conflictingNodes = 0
        for node in bundle.nodes {
            if let existing = existingNodes[node.id] {
                if !existing.isDeleted, same(node, existing) {
                    identicalNodes += 1
                } else {
                    conflictingNodes += 1
                    kinds[node.workspaceID] = .conflict
                }
            } else {
                newNodes += 1
            }
        }

        let existingSplits = Dictionary(
            snapshot.splitGroups.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first }
        )
        var newSplits = 0, identicalSplits = 0, conflictingSplits = 0
        for split in bundle.splits {
            if let existing = existingSplits[split.id] {
                if !existing.isDeleted, existing.workspaceID == split.workspaceID,
                   existing.topology == split.topology, existing.ratios == split.ratios {
                    identicalSplits += 1
                } else {
                    conflictingSplits += 1
                    kinds[split.workspaceID] = .conflict
                }
            } else {
                newSplits += 1
            }
        }

        let existingArchives = Dictionary(
            snapshot.archiveEntries.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first }
        )
        var newArchives = 0, identicalArchives = 0, conflictingArchives = 0
        for archive in bundle.archives {
            if let existing = existingArchives[archive.id] {
                if !existing.isDeleted, !existing.restored, existing.snapshot == archive.snapshot,
                   existing.reason == archive.reason,
                   existing.archivedAtWindowsMicroseconds == archive.archivedAtWindowsMicroseconds {
                    identicalArchives += 1
                } else {
                    conflictingArchives += 1
                    kinds[archive.snapshot.workspaceID] = .conflict
                }
            } else if archive.snapshot.pages.contains(where: { existingNodes[$0.treeNodeID] != nil }) {
                conflictingArchives += 1
                kinds[archive.snapshot.workspaceID] = .conflict
            } else {
                newArchives += 1
            }
        }

        return Analysis(
            workspaces: bundle.workspaces.map {
                WorkspaceDestination(id: $0.id, name: $0.name, destination: kinds[$0.id] ?? .new)
            },
            newNodes: newNodes, identicalNodes: identicalNodes, conflictingNodes: conflictingNodes,
            newSplits: newSplits, identicalSplits: identicalSplits,
            conflictingSplits: conflictingSplits,
            newArchives: newArchives, identicalArchives: identicalArchives,
            conflictingArchives: conflictingArchives
        )
    }

    // MARK: - Portable projections

    static func portableNode(_ node: TreeNode) throws -> PortableNode {
        guard !node.isDeleted else { throw Failure.invalidFile }
        switch node.kind {
        case .folder:
            return PortableNode(
                id: node.id, workspaceID: node.workspaceID, parentID: node.parentID,
                kind: .folder, title: node.title, icon: node.icon,
                sortKey: node.syncSortKey, accentARGB: argb(node.accent)
            )
        case .savedPage:
            guard let kind = node.targetKind,
                  let target = try? SharedTabTarget(
                      kind: kind, url: node.url ?? "", localScheme: node.localScheme
                  ), portableTarget(target),
                  node.homeTarget.map({ $0.kind == .web }) ?? true else {
                throw Failure.invalidFile
            }
            return PortableNode(
                id: node.id, workspaceID: node.workspaceID, parentID: node.parentID,
                kind: .savedPage, title: node.title, icon: node.icon,
                sortKey: node.syncSortKey, accentARGB: argb(node.accent),
                isTemporary: node.isTemporary, target: prepared(target),
                homeTarget: node.homeTarget.map(prepared)
            )
        }
    }

    private static func portableTarget(_ target: SharedTabTarget) -> Bool {
        target.kind == .web || target.kind == .newTab
    }

    /// An archive identity is derived from its snapshot, so its page targets
    /// cannot be prepared without re-identifying the archive; only already
    /// exportable targets are carried.
    private static func exportableRootPath(_ target: SharedTabTarget) -> Bool {
        guard target.kind == .web else { return true }
        return URLComponents(string: target.url)?.percentEncodedPath.isEmpty == false
    }

    /// The codec requires the desktop's explicit root path. Adopting its
    /// one-character preparation keeps typical `https://host` addresses
    /// exportable without any other URL normalization.
    private static func prepared(_ target: SharedTabTarget) -> SharedTabTarget {
        (try? MobilePortableWorkspaceCodec.prepareRootTargetForExport(target))?
            .preparedTarget ?? target
    }

    /// Printable ASCII only, matching `MobilePortableWorkspaceCodec`.
    private static func portableSortKey(_ key: String) -> Bool {
        !key.isEmpty && key.utf8.count <= 1_024 &&
            key.utf8.allSatisfy { (0x21...0x7e).contains($0) }
    }

    private static func argb(_ accent: String?) -> UInt32? {
        guard let accent else { return nil }
        let raw = accent.hasPrefix("#") ? String(accent.dropFirst()) : accent
        guard raw.count == 8 else { return nil }
        return UInt32(raw, radix: 16)
    }

    // MARK: - Identity comparison

    private static func same(_ imported: PortableWorkspace, _ current: Workspace) -> Bool {
        !current.isDeleted && imported.name == current.name && imported.icon == current.icon &&
            imported.sortKey == current.sortKey && imported.accentARGB == argb(current.accent) &&
            imported.archivePolicy == current.archivePolicy
    }

    private static func same(_ imported: PortableNode, _ current: TreeNode) -> Bool {
        guard !current.isDeleted,
              imported.workspaceID == current.workspaceID,
              imported.parentID == current.parentID, imported.kind == current.kind,
              imported.title == current.title, imported.icon == current.icon,
              imported.accentARGB == argb(current.accent),
              imported.isTemporary == current.isTemporary else { return false }
        guard imported.kind == .savedPage else { return true }
        guard let kind = current.targetKind,
              let target = try? SharedTabTarget(
                  kind: kind, url: current.url ?? "", localScheme: current.localScheme
              ) else { return false }
        // The export prepared the root path, so an own file only matches the
        // record it came from when the record is prepared the same way.
        return imported.target == prepared(target) &&
            imported.homeTarget == current.homeTarget.map(prepared)
    }
}

extension SplitGroupRecord {
    var portableMetadata: SharedSplitMetadata {
        SharedSplitMetadata(
            id: id, workspaceID: workspaceID, topology: topology, ratios: ratios
        )
    }
}

extension LocalFirstRepository {
    public struct PortableImport: Sendable, Equatable {
        public let workspaces: Int
        public let nodes: Int
        public let splits: Int
        public let archives: Int
        public var changed: Bool { workspaces + nodes + splits + archives > 0 }
    }

    /// One additive user import under the existing mutation lock. Conflicts,
    /// invalid files and unchanged replays leave the durable snapshot exactly
    /// as it was; a successful candidate is saved in one write.
    public func importPortableWorkspaceFile(
        _ data: Data, workspaceIDs: [WorkspaceID]
    ) async throws -> PortableImport {
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        let bundle: MobilePortableWorkspaceTransfer.Bundle
        do {
            bundle = try MobilePortableWorkspaceCodec.decode(data)
        } catch {
            throw MobilePortableWorkspaceTransfer.Failure.invalidFile
        }
        let known = Set(bundle.workspaces.map(\.id))
        let selected = Set(workspaceIDs)
        guard !workspaceIDs.isEmpty, selected.count == workspaceIDs.count else {
            throw MobilePortableWorkspaceTransfer.Failure.emptySelection
        }
        guard selected.isSubset(of: known) else {
            throw MobilePortableWorkspaceTransfer.Failure.unknownSelection
        }
        let value: MobilePortableWorkspaceTransfer.Bundle
        do {
            value = try MobilePortableWorkspaceCodec.select(workspaceIDs, from: bundle)
        } catch {
            throw MobilePortableWorkspaceTransfer.Failure.unknownSelection
        }
        let analysis = MobilePortableWorkspaceTransfer.analyze(value, in: snapshot)
        guard !analysis.hasConflicts else {
            throw MobilePortableWorkspaceTransfer.Failure.conflict
        }
        guard !analysis.workspaces.isEmpty else {
            throw MobilePortableWorkspaceTransfer.Failure.emptySelection
        }
        guard analysis.hasChanges else {
            return PortableImport(workspaces: 0, nodes: 0, splits: 0, archives: 0)
        }

        var working = snapshot
        let existingWorkspaces = Set(working.workspaces.map(\.id))
        let existingNodes = Set(working.treeNodes.map(\.id))
        var addedWorkspaces = 0, addedNodes = 0, addedSplits = 0, addedArchives = 0

        for workspace in value.workspaces where !existingWorkspaces.contains(workspace.id) {
            let version = try nextVersion()
            working.workspaces.append(CompanionFieldMerge.stampLocal(
                previous: nil,
                candidate: Workspace(
                    workspaceID: workspace.id, name: workspace.name, icon: workspace.icon,
                    accent: workspace.accentARGB.map { String(format: "#%08x", $0) },
                    sortKey: workspace.sortKey, archivePolicy: workspace.archivePolicy,
                    version: version
                )
            ))
            addedWorkspaces += 1
        }

        // Folders first so a parent exists before any child references it.
        for node in value.nodes.sorted(by: { ($0.kind == .folder ? 0 : 1) < ($1.kind == .folder ? 0 : 1) })
        where !existingNodes.contains(node.id) {
            let version = try nextVersion()
            let sortKey = try DesktopWirePayloadCodec().orderKey(node.sortKey, version: version)
            let candidate = try TreeNode(
                treeNodeID: node.id, workspaceID: node.workspaceID, parentID: node.parentID,
                kind: node.kind, title: node.title,
                url: node.target?.kind == .web ? node.target?.url : nil,
                icon: node.icon,
                accent: node.accentARGB.map { String(format: "#%08x", $0) },
                orderKey: sortKey.value, wireSortKey: sortKey.wireValue,
                isTemporary: node.isTemporary,
                targetKind: node.target?.kind, localScheme: node.target?.localScheme,
                homeTarget: node.homeTarget,
                createdAt: version.modifiedAt, version: version
            )
            working.treeNodes.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: candidate))
            addedNodes += 1
        }

        let existingSplits = Set(working.splitGroups.map(\.id))
        for split in value.splits where !existingSplits.contains(split.id) {
            working.splitGroups.append(try SplitGroupRecord(
                id: split.id, workspaceID: split.workspaceID,
                topology: split.topology, ratios: split.ratios,
                version: try nextVersion().normalized(for: SplitGroupRecord.syncFields)
            ))
            addedSplits += 1
        }

        let existingArchives = Set(working.archiveEntries.map(\.id))
        for archive in value.archives where !existingArchives.contains(archive.id) {
            working.archiveEntries.append(try TabArchiveEntryRecord(
                id: archive.id, snapshot: archive.snapshot, reason: archive.reason,
                archivedAtWindowsMicroseconds: archive.archivedAtWindowsMicroseconds,
                restored: false,
                version: try nextVersion().normalized(for: TabArchiveEntryRecord.syncFields)
            ))
            addedArchives += 1
        }

        guard addedWorkspaces + addedNodes + addedSplits + addedArchives > 0 else {
            return PortableImport(workspaces: 0, nodes: 0, splits: 0, archives: 0)
        }
        try await commitImportedSnapshot(working)
        return PortableImport(
            workspaces: addedWorkspaces, nodes: addedNodes,
            splits: addedSplits, archives: addedArchives
        )
    }
}

extension CompanionAppModel {
    /// Commits one portable file through the repository's single writer,
    /// republishes the visible projection and asks the outbound transport for
    /// a snapshot reseed, because split/archive records have no per-record
    /// enqueue path. Local data stays valid while sync is off.
    @discardableResult
    func importPortableWorkspaceFile(
        _ data: Data, workspaceIDs: [WorkspaceID]
    ) async throws -> LocalFirstRepository.PortableImport {
        let outcome = try await repository.importPortableWorkspaceFile(
            data, workspaceIDs: workspaceIDs
        )
        try await refreshLocalState()
        if outcome.changed { localSnapshotReseedRequired = true }
        return outcome
    }
}
