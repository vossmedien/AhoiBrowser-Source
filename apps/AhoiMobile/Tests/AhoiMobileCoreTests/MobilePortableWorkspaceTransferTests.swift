import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class MobilePortableWorkspaceTransferTests: XCTestCase {
    private typealias Transfer = MobilePortableWorkspaceTransfer
    private typealias Codec = MobilePortableWorkspaceCodec
    private let workspace = WorkspaceID(
        rawValue: UUID(uuidString: "83699047-edf8-580d-948d-9c37acc35cb6")!
    )
    private let epoch: Int64 = 11_644_473_600_000_000

    private func makeRepository() -> LocalFirstRepository {
        LocalFirstRepository(
            store: InMemoryCompanionStore(),
            localDeviceID: DeviceID(
                rawValue: UUID(uuidString: "70000000-0000-4000-8000-000000000086")!
            )
        )
    }

    private func makeVersion(milliseconds: UInt64 = 1_790_000_000_000) -> SyncVersion {
        SyncVersion(
            modifiedAt: HybridLogicalClock(
                physicalMilliseconds: milliseconds, nodeID: DeviceID()
            ),
            modifiedBy: DeviceID()
        )
    }

    private func page(
        _ id: TreeNodeID = TreeNodeID(),
        workspace: WorkspaceID? = nil,
        parent: TreeNodeID? = nil,
        title: String = "Page",
        url: String? = "https://example.com/"
    ) throws -> TreeNode {
        try TreeNode(
            treeNodeID: id, workspaceID: workspace ?? self.workspace, parentID: parent,
            kind: .savedPage, title: title, url: url,
            orderKey: OrderKey(components: [100], tieBreaker: DeviceID()),
            targetKind: url == nil ? .localOnly : .web,
            localScheme: url == nil ? .file : nil,
            version: makeVersion()
        )
    }

    private func bundle() throws -> Codec.Bundle {
        let folder = Codec.Node(
            id: TreeNodeID(rawValue: UUID(uuidString: "50000000-0000-4000-8000-000000000001")!),
            workspaceID: workspace, kind: .folder, title: "Folder", icon: "", sortKey: "A"
        )
        let first = Codec.Node(
            id: TreeNodeID(rawValue: UUID(uuidString: "40000000-0000-4000-8000-000000000001")!),
            workspaceID: workspace, parentID: folder.id, kind: .savedPage,
            title: "First", icon: "", sortKey: "B",
            target: try SharedTabTarget(kind: .web, url: "https://example.com/")
        )
        let second = Codec.Node(
            id: TreeNodeID(rawValue: UUID(uuidString: "40000000-0000-4000-8000-000000000002")!),
            workspaceID: workspace, parentID: folder.id, kind: .savedPage,
            title: "Second", icon: "", sortKey: "C",
            target: try SharedTabTarget(kind: .web, url: "https://example.org/a")
        )
        let split = SharedSplitMetadata(
            id: UUID(uuidString: "60000000-0000-4000-8000-000000000001")!,
            workspaceID: workspace,
            topology: SharedSplitTopology(
                memberIDs: [first.id, second.id], axis: .vertical, arrangement: .linear
            ),
            ratios: SharedSplitRatios(primary: 400_000, secondary: 600_000)
        )
        let archivedPage = try SharedArchivePageSnapshot(
            treeNodeID: TreeNodeID(
                rawValue: UUID(uuidString: "40000000-0000-4000-8000-000000000003")!
            ),
            parentID: nil, sortKey: "D", title: "Archived",
            target: SharedTabTarget(kind: .web, url: "https://example.net/"),
            homeTarget: nil
        )
        let snapshot = SharedArchiveSnapshot(workspaceID: workspace, pages: [archivedPage], split: nil)
        return Codec.Bundle(
            workspaces: [Codec.Workspace(
                id: workspace, name: "Imported", icon: "", sortKey: "1"
            )],
            nodes: [folder, first, second],
            splits: [split],
            archives: [Codec.Archive(
                id: try snapshot.archiveID(), snapshot: snapshot,
                reason: .manual, archivedAtWindowsMicroseconds: epoch + 500
            )]
        )
    }

    func testImportAddsCompleteSelectionOnceAndReplayChangesNothing() async throws {
        let data = try Codec.encode(bundle())
        let repository = makeRepository()

        let first = try await repository.importPortableWorkspaceFile(
            data, workspaceIDs: [workspace]
        )
        XCTAssertEqual(first, LocalFirstRepository.PortableImport(
            workspaces: 1, nodes: 3, splits: 1, archives: 1
        ))

        let snapshot = try await repository.currentSnapshot()
        let folder = try XCTUnwrap(snapshot.treeNodes.first { $0.kind == .folder })
        XCTAssertEqual(folder.syncSortKey, "A")
        XCTAssertTrue(snapshot.treeNodes
            .filter { $0.kind == .savedPage }
            .allSatisfy { $0.parentID == folder.id })
        XCTAssertEqual(snapshot.splitGroups.count, 1)
        XCTAssertEqual(snapshot.archiveEntries.count, 1)
        XCTAssertEqual(snapshot.workspaces.first?.sortKey, "1")

        let replay = try await repository.importPortableWorkspaceFile(
            data, workspaceIDs: [workspace]
        )
        XCTAssertFalse(replay.changed)
        let replayed = try await repository.currentSnapshot()
        XCTAssertEqual(replayed, snapshot)
    }

    func testChangedExistingIdentityIsRejectedWithoutWriting() async throws {
        let repository = makeRepository()
        _ = try await repository.importPortableWorkspaceFile(
            try Codec.encode(bundle()), workspaceIDs: [workspace]
        )
        let before = try await repository.currentSnapshot()

        var changed = try bundle()
        changed.workspaces[0].name = "Renamed"
        do {
            _ = try await repository.importPortableWorkspaceFile(
                try Codec.encode(changed), workspaceIDs: [workspace]
            )
            XCTFail("A changed existing Workspace must be rejected.")
        } catch {
            XCTAssertEqual(error as? Transfer.Failure, .conflict)
        }
        let unchanged = try await repository.currentSnapshot()
        XCTAssertEqual(unchanged, before)
    }

    func testNewWorkspaceWithExistingNameConflictsAndUnknownSelectionFails() async throws {
        let repository = makeRepository()
        _ = try await repository.createWorkspace(name: "Imported")
        let before = try await repository.currentSnapshot()

        do {
            _ = try await repository.importPortableWorkspaceFile(
                try Codec.encode(bundle()), workspaceIDs: [workspace]
            )
            XCTFail("A duplicate visible Workspace name must conflict.")
        } catch {
            XCTAssertEqual(error as? Transfer.Failure, .conflict)
        }
        let unchanged = try await repository.currentSnapshot()
        XCTAssertEqual(unchanged, before)

        do {
            _ = try await repository.importPortableWorkspaceFile(
                try Codec.encode(bundle()), workspaceIDs: [WorkspaceID()]
            )
            XCTFail("Unknown selections must not import anything.")
        } catch {
            XCTAssertEqual(error as? Transfer.Failure, .unknownSelection)
        }
        do {
            _ = try await repository.importPortableWorkspaceFile(
                try Codec.encode(bundle()), workspaceIDs: []
            )
            XCTFail("An empty selection must fail.")
        } catch {
            XCTAssertEqual(error as? Transfer.Failure, .emptySelection)
        }
    }

    func testExportOmitsLocalOnlyAndEmptyTitlesAndRoundTripsThroughImport() async throws {
        let repository = makeRepository()
        let created = try await repository.createWorkspace(name: "Export")
        _ = try await repository.createTreeNode(
            workspaceID: created.id, kind: .savedPage, title: "Web",
            url: "https://example.com/web"
        )
        _ = try await repository.upsert(try page(workspace: created.id, title: "Local", url: nil))
        _ = try await repository.upsert(try page(workspace: created.id, title: "", url: "https://example.com/empty"))

        let snapshot = try await repository.currentSnapshot()
        let export = try Transfer.export(
            from: snapshot, workspaceIDs: [created.id],
            includeTemporary: false, includeArchives: true
        )
        XCTAssertEqual(export.workspaceCount, 1)
        XCTAssertEqual(export.pageCount, 1)
        XCTAssertEqual(export.excludedEntries, 2)

        let bundle = try Codec.decode(export.data)
        XCTAssertEqual(bundle.nodes.compactMap(\.target?.url), ["https://example.com/web"])

        let target = makeRepository()
        let outcome = try await target.importPortableWorkspaceFile(
            export.data, workspaceIDs: [created.id]
        )
        XCTAssertEqual(outcome, LocalFirstRepository.PortableImport(
            workspaces: 1, nodes: 1, splits: 0, archives: 0
        ))
        let imported = try await target.currentSnapshot()
        XCTAssertEqual(imported.workspaces.first?.name, "Export")
        XCTAssertEqual(imported.treeNodes.first?.url, "https://example.com/web")
    }

    func testExportCarriesArchivesAndSplitsThroughASecondRepository() async throws {
        let source = makeRepository()
        _ = try await source.importPortableWorkspaceFile(
            try Codec.encode(bundle()), workspaceIDs: [workspace]
        )
        let export = try Transfer.export(
            from: try await source.currentSnapshot(), workspaceIDs: [workspace],
            includeTemporary: false, includeArchives: true
        )
        XCTAssertEqual(export.archiveCount, 1)

        let target = makeRepository()
        _ = try await target.importPortableWorkspaceFile(
            export.data, workspaceIDs: [workspace]
        )
        let filtered = try Transfer.export(
            from: try await target.currentSnapshot(), workspaceIDs: [workspace],
            includeTemporary: false, includeArchives: true
        )
        XCTAssertEqual(try Codec.decode(filtered.data), try Codec.decode(export.data))
    }

    func testExportPreparesOnlyTheRootSlashAndKeepsOtherURLBytes() async throws {
        let repository = makeRepository()
        let created = try await repository.createWorkspace(name: "Root")
        _ = try await repository.createTreeNode(
            workspaceID: created.id, kind: .savedPage, title: "Bare",
            url: "https://example.com?q=1"
        )
        let export = try Transfer.export(
            from: try await repository.currentSnapshot(), workspaceIDs: [created.id],
            includeTemporary: false, includeArchives: true
        )
        let bundle = try Codec.decode(export.data)
        XCTAssertEqual(bundle.nodes.first?.target?.url, "https://example.com/?q=1")
    }

    func testReimportOfAnExportedBareHostChangesNothing() async throws {
        let repository = makeRepository()
        let created = try await repository.createWorkspace(name: "Root")
        _ = try await repository.createTreeNode(
            workspaceID: created.id, kind: .savedPage, title: "Bare",
            url: "https://host.example"
        )
        let snapshot = try await repository.currentSnapshot()
        let export = try Transfer.export(
            from: snapshot, workspaceIDs: [created.id],
            includeTemporary: false, includeArchives: true
        )

        let replay = try await repository.importPortableWorkspaceFile(
            export.data, workspaceIDs: [created.id]
        )

        XCTAssertFalse(replay.changed)
        let replayed = try await repository.currentSnapshot()
        XCTAssertEqual(replayed, snapshot)
    }

    func testExportIncludesTemporaryPagesOnlyWhenRequested() async throws {
        let repository = makeRepository()
        let created = try await repository.createWorkspace(name: "Temporary")
        _ = try await repository.createTreeNode(
            workspaceID: created.id, kind: .savedPage, title: "Saved",
            url: "https://example.com/saved"
        )
        _ = try await repository.upsert(TreeNode(
            treeNodeID: TreeNodeID(), workspaceID: created.id, kind: .savedPage,
            title: "Open", url: "https://example.com/open",
            orderKey: OrderKey(components: [200], tieBreaker: DeviceID()),
            isTemporary: true, targetKind: .web, version: makeVersion()
        ))
        let snapshot = try await repository.currentSnapshot()
        let without = try Transfer.export(
            from: snapshot, workspaceIDs: [created.id],
            includeTemporary: false, includeArchives: true
        )
        XCTAssertEqual(without.pageCount, 1)
        let with = try Transfer.export(
            from: snapshot, workspaceIDs: [created.id],
            includeTemporary: true, includeArchives: true
        )
        XCTAssertEqual(with.pageCount, 2)
        XCTAssertTrue(try Codec.decode(with.data).nodes.contains { $0.isTemporary })
    }

    func testAnalysisReportsCountsWithoutWriting() async throws {
        let repository = makeRepository()
        let analysis = Transfer.analyze(
            try Codec.decode(try Codec.encode(bundle())),
            in: try await repository.currentSnapshot()
        )
        XCTAssertEqual(analysis.workspaces.map(\.destination), [.new])
        XCTAssertEqual(analysis.newNodes, 3)
        XCTAssertEqual(analysis.conflictingNodes, 0)
        XCTAssertEqual(analysis.newSplits, 1)
        XCTAssertEqual(analysis.newArchives, 1)
        XCTAssertTrue(analysis.hasChanges)
        XCTAssertFalse(analysis.hasConflicts)
        let untouched = try await repository.currentSnapshot()
        XCTAssertEqual(untouched, .empty)
    }

    func testStoreFailureLeavesTheDurableSnapshotUnchanged() async throws {
        let store = FailingCompanionStore()
        let repository = LocalFirstRepository(
            store: store,
            localDeviceID: DeviceID(
                rawValue: UUID(uuidString: "70000000-0000-4000-8000-000000000087")!
            )
        )
        try await repository.load()
        await store.setFailSaves(true)
        do {
            _ = try await repository.importPortableWorkspaceFile(
                try Codec.encode(bundle()), workspaceIDs: [workspace]
            )
            XCTFail("The store failure must surface.")
        } catch {}
        let durable = try await store.load()
        let current = try await repository.currentSnapshot()
        XCTAssertEqual(current, .empty)
        XCTAssertEqual(durable, .empty)
    }
}

private actor FailingCompanionStore: LocalCompanionStore {
    private var failSaves = false
    private var value = CompanionSnapshot.empty

    func setFailSaves(_ value: Bool) { failSaves = value }

    func load() async throws -> CompanionSnapshot { value }

    func save(_ snapshot: CompanionSnapshot) async throws {
        if failSaves { throw LocalCompanionStoreError.invalidSnapshot }
        value = snapshot
    }
}
