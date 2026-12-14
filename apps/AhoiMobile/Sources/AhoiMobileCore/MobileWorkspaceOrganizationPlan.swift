import Foundation
import AhoiCloudKitSpike

/// Detached manual folder preview, following ARC14-TIDY's named-folder rule.
/// No IDs, clocks, store mutations, tab actions or persistent Undo are created.
public struct MobileWorkspaceOrganizationPlan: Sendable {
    public enum Failure: Error, Equatable {
        case unavailableContext, invalidInput, invalidSelection, invalidFolderName
        case incompleteSplits, partialSplit, stale
    }

    /// The owner captures normal authoritative rows and complete logical/native
    /// split membership in this namespace. nil Input means unavailable: never
    /// substitute main content for a missing separated repository. Renew
    /// generation on context/account changes, even if workspace IDs match.
    public struct Input: Sendable {
        public var namespace: SyncNamespace
        public var workspace: Workspace
        public var mode: MobileBrowsingMode
        public var generation: UInt64
        public var nodes: [TreeNode]
        public var splits: [SplitGroupRecord]
        public var splitsAreComplete: Bool

        public init(namespace: SyncNamespace, workspace: Workspace, mode: MobileBrowsingMode,
                    generation: UInt64, nodes: [TreeNode], splits: [SplitGroupRecord],
                    splitsAreComplete: Bool) {
            self.namespace = namespace; self.workspace = workspace; self.mode = mode
            self.generation = generation; self.nodes = nodes; self.splits = splits
            self.splitsAreComplete = splitsAreComplete
        }
    }

    public struct Unit: Sendable {
        public let split: SplitGroupRecord?
        /// Complete split topology order, or one original page. Temporary
        /// status, Home, target and original parent/order remain untouched.
        public let pages: [TreeNode]
    }

    public let namespace: SyncNamespace
    public let workspace: Workspace
    public let generation: UInt64
    public let folderName: String
    public let anchor: TreeNode
    public let selectedIDs: [TreeNodeID]
    public let units: [Unit]
    public let preconditionNodes: [TreeNode]
    public let preconditionSplits: [SplitGroupRecord]
    public var destinationParentID: TreeNodeID? { anchor.parentID }
    public var destinationSortKey: String { anchor.syncSortKey }

    // Construction is restricted to validated input; dropping the value cancels.
    private init(namespace: SyncNamespace, workspace: Workspace, generation: UInt64,
                 folderName: String, anchor: TreeNode, selectedIDs: [TreeNodeID], units: [Unit],
                 preconditionNodes: [TreeNode], preconditionSplits: [SplitGroupRecord]) {
        self.namespace = namespace; self.workspace = workspace; self.generation = generation
        self.folderName = folderName; self.anchor = anchor; self.selectedIDs = selectedIDs
        self.units = units; self.preconditionNodes = preconditionNodes
        self.preconditionSplits = preconditionSplits
    }

    public static func make(_ input: Input?, selectedIDs: [TreeNodeID],
                            folderName: String) throws -> Self {
        let input = try available(input)
        guard input.splitsAreComplete else { throw Failure.incompleteSplits }
        let name = folderName.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !name.isEmpty else { throw Failure.invalidFolderName }
        let selection = Set(selectedIDs)
        guard !selection.isEmpty, selection.count == selectedIDs.count else { throw Failure.invalidSelection }

        var byID: [TreeNodeID: TreeNode] = [:]
        for node in input.nodes {
            guard SharedWorkspaceValidation.id(node.id.rawValue), byID[node.id] == nil else {
                throw Failure.invalidInput
            }
            byID[node.id] = node
        }
        let live = input.nodes.filter { $0.workspaceID == input.workspace.id && !$0.isDeleted }
        var children: [TreeNodeID?: [TreeNode]] = [:]
        for node in live {
            guard node.version.schemaVersion == SharedSyncFormat.currentVersion, !node.syncSortKey.isEmpty else {
                throw Failure.invalidInput
            }
            if let parent = node.parentID {
                guard let folder = byID[parent], folder.kind == .folder, !folder.isDeleted,
                      folder.workspaceID == input.workspace.id else { throw Failure.invalidInput }
            }
            children[node.parentID, default: []].append(node)
        }
        for parent in Array(children.keys) { children[parent]?.sort(by: CompanionTreePosition.precedes) }
        var pending = Array((children[nil] ?? []).reversed())
        var ordered: [TreeNode] = []
        var visited = 0
        while let node = pending.popLast() {
            visited += 1
            if node.kind == .folder {
                pending.append(contentsOf: (children[node.id] ?? []).reversed())
            } else {
                ordered.append(node)
            }
        }
        // Unique single-parent rows outside the rooted traversal form a cycle.
        guard visited == live.count else { throw Failure.invalidInput }
        for id in selection {
            guard let page = byID[id], page.workspaceID == input.workspace.id,
                  page.kind == .savedPage, !page.isDeleted else { throw Failure.invalidSelection }
        }

        let splits = input.splits.filter { $0.workspaceID == input.workspace.id && !$0.isDeleted }
        var splitIDs = Set<UUID>()
        var splitByPage: [TreeNodeID: SplitGroupRecord] = [:]
        for split in splits {
            do { try split.validate() } catch { throw Failure.invalidInput }
            guard splitIDs.insert(split.id).inserted else { throw Failure.invalidInput }
            var selectedMembers = 0
            for id in split.topology.memberIDs {
                guard let page = byID[id], page.workspaceID == input.workspace.id,
                      page.kind == .savedPage, !page.isDeleted, splitByPage[id] == nil else {
                    throw Failure.invalidInput
                }
                splitByPage[id] = split
                if selection.contains(id) { selectedMembers += 1 }
            }
            guard selectedMembers == 0 || selectedMembers == split.topology.memberIDs.count else {
                throw Failure.partialSplit
            }
        }

        let selected = ordered.filter { selection.contains($0.id) }
        guard let anchor = selected.first else { throw Failure.invalidSelection }
        var emitted = Set<TreeNodeID>()
        var units: [Unit] = []
        for page in selected where !emitted.contains(page.id) {
            let split = splitByPage[page.id]
            let members = split?.topology.memberIDs ?? [page.id]
            let pages = try members.map { id -> TreeNode in
                guard selection.contains(id), let original = byID[id] else { throw Failure.invalidInput }
                emitted.insert(id)
                return original
            }
            units.append(Unit(split: split, pages: pages))
        }
        guard emitted == selection else { throw Failure.invalidInput }
        return Self(namespace: input.namespace, workspace: input.workspace, generation: input.generation,
                    folderName: name, anchor: anchor, selectedIDs: selected.map(\.id), units: units,
                    preconditionNodes: live.sorted { $0.id < $1.id },
                    preconditionSplits: splits.sorted { $0.id.uuidString < $1.id.uuidString })
    }

    /// The future owner must call this inside its single-writer transaction,
    /// immediately before commit, with no intervening await. This is no commit
    /// or Undo capability; a stale plan needs a new preview and confirmation.
    public func revalidate(_ current: Input?) throws {
        let current = try Self.available(current)
        guard current.namespace == namespace, current.workspace.id == workspace.id,
              current.generation == generation else { throw Failure.stale }
        let rebuilt: Self
        do { rebuilt = try Self.make(current, selectedIDs: selectedIDs, folderName: folderName) }
        catch { throw Failure.stale }
        // Deliberately conservative: any live workspace row/split change
        // invalidates the preview. Narrow to affected siblings/ancestors only
        // when the owner's eventual atomic store API supplies that contract.
        guard rebuilt.workspace == workspace,
              rebuilt.workspace.sortKey.utf8.elementsEqual(workspace.sortKey.utf8),
              rebuilt.preconditionSplits == preconditionSplits,
              rebuilt.preconditionNodes.count == preconditionNodes.count,
              zip(rebuilt.preconditionNodes, preconditionNodes).allSatisfy({ pair in
                  // Existing TreeNode equality omits Home; compare it too.
                  pair.0 == pair.1 && pair.0.homeTarget == pair.1.homeTarget &&
                  pair.0.syncSortKey.utf8.elementsEqual(pair.1.syncSortKey.utf8)
              }) else { throw Failure.stale }
    }

    private static func available(_ input: Input?) throws -> Input {
        guard let input, input.mode == .normal, !input.workspace.isDeleted,
              SharedWorkspaceValidation.id(input.workspace.id.rawValue),
              input.workspace.version.schemaVersion == SharedSyncFormat.currentVersion,
              input.namespace.isMain || input.namespace.workspaceID == input.workspace.id.rawValue else {
            throw Failure.unavailableContext
        }
        return input
    }
}
