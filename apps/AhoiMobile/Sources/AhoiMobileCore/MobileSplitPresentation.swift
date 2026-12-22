import Foundation
import AhoiCloudKitSpike

/// A split synced from the Mac (#34, V5.1). The iPad shows its member pages
/// side by side while one of them is selected; the iPhone shows one page at
/// a time with a strip to switch members. The record itself is the shared
/// contract: membership, order, axis and ratios come from the Mac.
struct MobileSplitLayout: Equatable {
    let splitID: UUID
    let axis: SharedSplitAxis
    /// Fraction of the first pane, from the Mac's divider position.
    let primaryFraction: Double
    let memberNodeIDs: [TreeNodeID]

    static func live(containing nodeID: TreeNodeID, in snapshot: CompanionSnapshot) -> SplitGroupRecord? {
        snapshot.splitGroups.first { !$0.isDeleted && $0.topology.memberIDs.contains(nodeID) }
    }

    /// The split of the selected tab, when every member is a visible page.
    /// Two pages side by side or stacked; the Mac's 2×2 grid and main-pane
    /// arrangements stay a group of tabs here.
    @MainActor
    static func resolve(snapshot: CompanionSnapshot, browser: MobileBrowserController) -> MobileSplitLayout? {
        guard let selected = browser.selectedTab, selected.mode == .normal,
              let nodeID = selected.treeNodeID,
              let split = live(containing: nodeID, in: snapshot),
              split.topology.memberIDs.count == 2,
              split.topology.arrangement == .linear else { return nil }
        let visible = Set(snapshot.presentedTreeNodes.map(\.id))
        guard split.topology.memberIDs.allSatisfy(visible.contains) else { return nil }
        let fraction = Double(split.ratios.primary) / Double(SharedSplitRatios.scale)
        return MobileSplitLayout(
            splitID: split.id,
            axis: split.topology.axis,
            primaryFraction: (0.2...0.8).contains(fraction) ? fraction : 0.5,
            memberNodeIDs: split.topology.memberIDs
        )
    }
}

extension LocalFirstRepository {
    /// "Dissolve split": tombstones the split record. The member pages stay
    /// ordinary tabs on every device.
    func dissolveSplit(_ id: UUID) async throws -> Bool {
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        guard let index = snapshot.splitGroups.firstIndex(where: { $0.id == id }),
              !snapshot.splitGroups[index].isDeleted else { return false }
        var working = snapshot
        var record = working.splitGroups[index]
        let version = try nextVersion().normalized(for: SplitGroupRecord.syncFields)
        record.version = version
        record.tombstone = Tombstone(
            entityID: id, deletedAt: version.modifiedAt, deletedBy: localDeviceID,
            originalParentID: record.workspaceID.rawValue, originalOrderKey: nil,
            purgeAfterMilliseconds: version.modifiedAt.physicalMilliseconds + 2_592_000_000
        )
        try record.validate()
        working.splitGroups[index] = record
        try await commitImportedSnapshot(working)
        return true
    }
}

extension CompanionAppModel {
    @discardableResult
    public func dissolveSplit(_ id: UUID) async -> Bool {
        do {
            guard try await repository.dissolveSplit(id) else { return false }
        } catch {
            presentOperationFailure(error)
            return false
        }
        try? await refreshLocalState()
        // Split records have no per-record enqueue path (see the portable
        // import); the reseed carries the tombstone to the other devices.
        localSnapshotReseedRequired = true
        await sync()
        return true
    }

    /// Loads every member page of the split without changing the selection.
    @MainActor
    func activateSplitMembers(_ layout: MobileSplitLayout, browser: MobileBrowserController) -> [UUID] {
        layout.memberNodeIDs.compactMap { nodeID in
            if let id = browser.localTabID(for: nodeID),
               browser.tabs.first(where: { $0.id == id })?.url != nil {
                return id
            }
            guard let node = snapshot.visibleTreeNodes.first(where: { $0.id == nodeID }) else { return nil }
            return browser.openSharedPage(node, selecting: false)
        }
    }
}
