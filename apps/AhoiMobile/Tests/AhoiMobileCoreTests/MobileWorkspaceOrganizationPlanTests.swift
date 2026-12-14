import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class MobileWorkspaceOrganizationPlanTests: XCTestCase {
    private typealias Plan = MobileWorkspaceOrganizationPlan
    private let device = DeviceID()
    private var version: SyncVersion {
        SyncVersion(modifiedAt: HybridLogicalClock(physicalMilliseconds: 1_790_000_000_000,
                                                   nodeID: device), modifiedBy: device)
    }

    private func input() -> Plan.Input {
        Plan.Input(namespace: .main,
                   workspace: Workspace(workspaceID: WorkspaceID(), name: "Work", version: version),
                   mode: .normal, generation: 7, nodes: [], splits: [], splitsAreComplete: true)
    }

    private func node(_ input: Plan.Input, key: String, parent: TreeNodeID? = nil,
                      folder: Bool = false) throws -> TreeNode {
        try TreeNode(treeNodeID: TreeNodeID(), workspaceID: input.workspace.id, parentID: parent,
                     kind: folder ? .folder : .savedPage, title: "Same title",
                     url: folder ? nil : "https://example.test/same",
                     orderKey: OrderKey(components: [100], tieBreaker: device), wireSortKey: key,
                     targetKind: folder ? nil : .web, version: version)
    }

    private func split(_ input: Plan.Input, _ ids: [TreeNodeID]) throws -> SplitGroupRecord {
        try SplitGroupRecord(id: UUID(), workspaceID: input.workspace.id,
                             topology: SharedSplitTopology(memberIDs: ids, axis: .vertical,
                                                           arrangement: .linear),
                             ratios: SharedSplitRatios(primary: 400_000, secondary: 600_000),
                             version: version.normalized(for: SplitGroupRecord.syncFields))
    }

    private func rejects(_ expected: Plan.Failure, _ action: () throws -> Void,
                         file: StaticString = #filePath, line: UInt = #line) {
        XCTAssertThrowsError(try action(), file: file, line: line) {
            XCTAssertEqual($0 as? Plan.Failure, expected, file: file, line: line)
        }
    }

    func testTreeOrderAndOpaqueUTF8KeysDetermineStableSelectionAndPlacement() throws {
        var f = input()
        let folder = try node(f, key: "A", folder: true)
        let nested = try node(f, key: "z", parent: folder.id)
        let composed = try node(f, key: "é")
        let decomposed = try node(f, key: "e\u{301}")
        f.nodes = [composed, nested, decomposed, folder]
        let ids = [composed.id, decomposed.id, nested.id]
        let plan = try Plan.make(f, selectedIDs: ids, folderName: "  Research\n")
        XCTAssertEqual(plan.folderName, "Research")
        XCTAssertEqual(plan.selectedIDs, [nested.id, decomposed.id, composed.id])
        XCTAssertEqual(plan.destinationParentID, folder.id)
        XCTAssertEqual(plan.destinationSortKey, "z")
        f.nodes.reverse()
        let permuted = try Plan.make(f, selectedIDs: Array(ids.reversed()), folderName: "Research")
        XCTAssertEqual(permuted.selectedIDs, plan.selectedIDs)
        XCTAssertEqual(permuted.units.flatMap(\.pages).map(\.id), plan.selectedIDs)
        try plan.revalidate(f)

        let tieA = try node(f, key: "same"), tieB = try node(f, key: "same")
        f.nodes = [tieB, tieA]
        let tied = try Plan.make(f, selectedIDs: [tieB.id, tieA.id], folderName: "Ties")
        XCTAssertEqual(tied.selectedIDs, [tieA.id, tieB.id].sorted())
    }

    func testEqualURLsRemainDistinctAndPreviewDoesNotPromoteOrRewritePages() throws {
        var f = input()
        var a = try node(f, key: "B")
        a.isTemporary = true
        a.homeTarget = try SharedTabTarget(kind: .web, url: "https://home.test/")
        let b = try node(f, key: "C")
        f.nodes = [a, b]
        let before = f.nodes
        let plan = try Plan.make(f, selectedIDs: [b.id, a.id], folderName: "Manual")
        let pages = plan.units.flatMap(\.pages)
        XCTAssertEqual(pages.map(\.id), [a.id, b.id])
        XCTAssertEqual(pages.map(\.url), [a.url, a.url])
        XCTAssertTrue(pages[0].isTemporary)
        XCTAssertEqual(pages[0].homeTarget, a.homeTarget)
        XCTAssertEqual(pages, before)
        XCTAssertEqual(f.nodes, before)
        XCTAssertEqual(f.nodes[0].homeTarget, a.homeTarget)
    }

    func testWholeSplitIsOneUnitInTopologyOrderAndPartialSelectionIsRejected() throws {
        var f = input()
        let a = try node(f, key: "A"), b = try node(f, key: "B"), c = try node(f, key: "C")
        f.nodes = [c, b, a]
        let group = try split(f, [b.id, a.id])
        f.splits = [group]
        rejects(.partialSplit) { _ = try Plan.make(f, selectedIDs: [a.id, c.id], folderName: "Group") }
        let plan = try Plan.make(f, selectedIDs: [c.id, a.id, b.id], folderName: "Group")
        XCTAssertEqual(plan.selectedIDs, [a.id, b.id, c.id])
        XCTAssertEqual(plan.units.count, 2)
        XCTAssertEqual(plan.units[0].pages.map(\.id), [b.id, a.id])
        XCTAssertEqual(plan.units[0].split, group)
        XCTAssertNil(plan.units[1].split)
        XCTAssertEqual(plan.units[1].pages.map(\.id), [c.id])
    }

    func testIncompleteMissingDuplicateOrOverlappingSplitsFailClosed() throws {
        var f = input()
        let a = try node(f, key: "A"), b = try node(f, key: "B"), c = try node(f, key: "C")
        f.nodes = [a, b, c]
        f.splitsAreComplete = false
        rejects(.incompleteSplits) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        f.splitsAreComplete = true
        f.splits = [try split(f, [a.id, TreeNodeID()])]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        let group = try split(f, [a.id, b.id])
        f.splits = [group, group]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id, b.id], folderName: "X") }
        f.splits = [group, try split(f, [b.id, c.id])]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id, b.id, c.id], folderName: "X") }
    }

    func testSelectionMustBeExplicitUniqueLivePagesInThisWorkspace() throws {
        var f = input()
        let a = try node(f, key: "A"), folder = try node(f, key: "B", folder: true)
        let foreign = try node(input(), key: "C")
        var deleted = try node(f, key: "D")
        deleted.tombstone = Tombstone(entityID: deleted.id.rawValue, deletedAt: version.modifiedAt,
                                      deletedBy: device, originalParentID: nil,
                                      originalOrderKey: deleted.orderKey, purgeAfterMilliseconds: UInt64.max)
        f.nodes = [a, folder, foreign, deleted]
        for ids in [[], [a.id, a.id], [TreeNodeID()], [folder.id], [foreign.id], [deleted.id]] {
            rejects(.invalidSelection) { _ = try Plan.make(f, selectedIDs: ids, folderName: "X") }
        }
        rejects(.invalidFolderName) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: " \n ") }
    }

    func testUnavailablePrivateAndMismatchedIsolatedContextsNeverFallBackToMain() throws {
        var f = input()
        let a = try node(f, key: "A")
        f.nodes = [a]
        let plan = try Plan.make(f, selectedIDs: [a.id], folderName: "X")
        rejects(.unavailableContext) { _ = try Plan.make(nil, selectedIDs: [a.id], folderName: "X") }
        rejects(.unavailableContext) { try plan.revalidate(nil) }
        f.mode = .privateBrowsing
        rejects(.unavailableContext) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        rejects(.unavailableContext) { try plan.revalidate(f) }
        f.mode = .normal
        f.namespace = try XCTUnwrap(.separatedWorkspace(UUID()))
        rejects(.unavailableContext) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        f.namespace = try XCTUnwrap(.separatedWorkspace(f.workspace.id.rawValue))
        _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X")
        rejects(.stale) { try plan.revalidate(f) }
        f.namespace = .main
        f.generation += 1
        rejects(.stale) { try plan.revalidate(f) }
        f.workspace.tombstone = Tombstone(entityID: f.workspace.id.rawValue, deletedAt: version.modifiedAt,
                                        deletedBy: device, originalParentID: nil,
                                        originalOrderKey: nil, purgeAfterMilliseconds: UInt64.max)
        rejects(.unavailableContext) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
    }

    func testMalformedForestsCannotYieldAPreview() throws {
        var f = input()
        let a = try node(f, key: "A")
        f.nodes = [a, a]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        var orphan = a; orphan.parentID = TreeNodeID()
        f.nodes = [orphan]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        var parent = try node(f, key: "B", folder: true)
        var child = try node(f, key: "C", parent: parent.id, folder: true)
        parent.parentID = child.id
        f.nodes = [a, parent, child]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        child.parentID = a.id
        f.nodes = [a, child]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
        var emptyKey = a; emptyKey.wireSortKey = ""
        f.nodes = [emptyKey]
        rejects(.invalidInput) { _ = try Plan.make(f, selectedIDs: [a.id], folderName: "X") }
    }

    func testRevalidationChecksParentOrderRevisionHomeAndNeighborChanges() throws {
        var f = input()
        let a = try node(f, key: "e\u{301}"), neighbor = try node(f, key: "z")
        let folder = try node(f, key: "A", folder: true)
        f.nodes = [a, neighbor, folder]
        let plan = try Plan.make(f, selectedIDs: [a.id], folderName: "X")
        let changes: [(inout Plan.Input) throws -> Void] = [
            { $0.nodes[0].parentID = folder.id },
            { $0.nodes[0].wireSortKey = "é" }, // Same Swift String equality, different opaque bytes.
            { $0.nodes[0].version = SyncVersion(
                modifiedAt: HybridLogicalClock(physicalMilliseconds: 1_790_000_000_001,
                                               nodeID: self.device), modifiedBy: self.device) },
            { $0.nodes[0].homeTarget = try SharedTabTarget(kind: .web, url: "https://home.test/") },
            { $0.nodes[1].wireSortKey = "0" },
            { current in
                let inserted = try self.node(current, key: "new")
                current.nodes.append(inserted)
            },
            { $0.workspace.name = "Renamed" },
        ]
        for change in changes {
            var current = f
            try change(&current)
            rejects(.stale) { try plan.revalidate(current) }
        }
        f.nodes.append(try node(input(), key: "foreign"))
        try plan.revalidate(f) // An unrelated workspace row is outside this plan's scope.
    }

    func testRevalidationChecksCompleteSplitRecordAndMembership() throws {
        var f = input()
        let a = try node(f, key: "A"), b = try node(f, key: "B")
        f.nodes = [a, b]
        f.splits = [try split(f, [b.id, a.id])]
        let plan = try Plan.make(f, selectedIDs: [a.id, b.id], folderName: "X")
        var current = f
        current.splits[0].ratios = SharedSplitRatios(primary: 500_000, secondary: 500_000)
        rejects(.stale) { try plan.revalidate(current) }
        current = f
        current.splits[0].topology = SharedSplitTopology(memberIDs: [a.id, b.id], axis: .vertical,
                                                        arrangement: .linear)
        rejects(.stale) { try plan.revalidate(current) }
        current = f
        current.splits = []
        rejects(.stale) { try plan.revalidate(current) }
        current = f
        current.splitsAreComplete = false
        rejects(.stale) { try plan.revalidate(current) }
        try plan.revalidate(f)
    }
}
