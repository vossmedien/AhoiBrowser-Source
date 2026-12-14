#if DEBUG
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

/// #35 archive and #34 split records on the repository, with the Mac's
/// semantics: only a temporary page outside a live split is archived, the node
/// stays but is hidden, restore shows it again and a second archive reuses the
/// page's entry; dissolving a split tombstones it.
final class MobileTabArchiveAndSplitTests: XCTestCase {
    private typealias Seed = MobileWorkspaceStructureUITestSeed

    private func seededRepository() async throws -> LocalFirstRepository {
        let repository = LocalFirstRepository(store: InMemoryCompanionStore(snapshot: .empty))
        try await repository.seedWorkspaceStructureForUITest()
        return repository
    }

    func testArchiveHidesThePageRestoreShowsItAndReArchiveReusesTheEntry() async throws {
        let repository = try await seededRepository()
        let now = Date()
        let archived = try await repository.archiveMobilePage(Seed.archivePageID, now: now)
        XCTAssertNotNil(archived)
        var snapshot = try await repository.currentSnapshot()
        XCTAssertEqual(snapshot.openArchiveEntries.count, 1)
        let entry = try XCTUnwrap(snapshot.openArchiveEntries.first)
        XCTAssertEqual(entry.snapshot.workspaceID, Seed.workspaceID)
        XCTAssertEqual(entry.snapshot.pages.map(\.treeNodeID), [Seed.archivePageID])
        XCTAssertFalse(snapshot.presentedTreeNodes.contains { $0.id == Seed.archivePageID })
        XCTAssertTrue(snapshot.visibleTreeNodes.contains { $0.id == Seed.archivePageID },
                      "Store paths (delete, merge, ordering) still see the archived page.")
        XCTAssertTrue(snapshot.treeNodes.contains { $0.id == Seed.archivePageID && !$0.isDeleted },
                      "The page node stays, as on the Mac.")
        let archivedAgain = try await repository.archiveMobilePage(Seed.archivePageID, now: now)
        XCTAssertNil(archivedAgain, "An archived page is not archived twice.")

        let restored = try await repository.restoreMobileArchive(entry.id)
        XCTAssertEqual(restored, [Seed.archivePageID])
        snapshot = try await repository.currentSnapshot()
        XCTAssertTrue(snapshot.openArchiveEntries.isEmpty)
        XCTAssertTrue(snapshot.presentedTreeNodes.contains { $0.id == Seed.archivePageID })

        let rearchived = try await repository.archiveMobilePage(Seed.archivePageID, now: now.addingTimeInterval(60))
        XCTAssertEqual(rearchived, entry.id)
        snapshot = try await repository.currentSnapshot()
        XCTAssertEqual(snapshot.archiveEntries.filter { !$0.isDeleted }.count, 1,
                       "The page's deterministic archive ID reuses the restored entry.")
        XCTAssertEqual(snapshot.openArchiveEntries.first?.id, entry.id)
    }

    func testLiveSplitMembersAreNeverArchivedAndDissolveTombstonesTheSplit() async throws {
        let repository = try await seededRepository()
        var snapshot = try await repository.currentSnapshot()
        let split = try XCTUnwrap(MobileSplitLayout.live(containing: Seed.splitPageIDs[1], in: snapshot))
        XCTAssertEqual(split.id, Seed.splitID)
        XCTAssertEqual(split.topology.memberIDs, Seed.splitPageIDs)
        XCTAssertEqual(split.topology.axis, .horizontal)
        XCTAssertEqual(split.ratios.primary, 500_000)
        let archivedMember = try await repository.archiveMobilePage(Seed.splitPageIDs[0], now: Date())
        XCTAssertNil(archivedMember)

        let dissolved = try await repository.dissolveSplit(Seed.splitID)
        XCTAssertTrue(dissolved)
        snapshot = try await repository.currentSnapshot()
        XCTAssertNil(MobileSplitLayout.live(containing: Seed.splitPageIDs[0], in: snapshot))
        XCTAssertTrue(snapshot.splitGroups.contains { $0.id == Seed.splitID && $0.isDeleted })
        XCTAssertEqual(snapshot.visibleTreeNodes.filter { Seed.splitPageIDs.contains($0.id) }.count, 2,
                       "Dissolving keeps both pages as tabs.")
        let archivedFormerMember = try await repository.archiveMobilePage(Seed.splitPageIDs[0], now: Date())
        XCTAssertNotNil(archivedFormerMember, "After dissolving, a former member follows the rule again.")
    }

    func testRestoreKeepsAnEntryOpenWhosePageIsGone() async throws {
        let repository = try await seededRepository()
        let archived = try await repository.archiveMobilePage(Seed.archivePageID, now: Date())
        let id = try XCTUnwrap(archived)
        var snapshot = try await repository.currentSnapshot()
        let index = try XCTUnwrap(snapshot.treeNodes.firstIndex { $0.id == Seed.archivePageID })
        snapshot.treeNodes.remove(at: index)
        try await repository.commitImportedSnapshot(snapshot)
        let restored = try await repository.restoreMobileArchive(id)
        XCTAssertTrue(restored.isEmpty)
        let after = try await repository.currentSnapshot()
        XCTAssertEqual(after.openArchiveEntries.map(\.id), [id], "Nothing to open: the entry stays in the list.")
    }

    func testRevertTakesBackAnEntryEvenWhenItsPageIsGone() async throws {
        let repository = try await seededRepository()
        let archived = try await repository.archiveMobilePage(Seed.archivePageID, now: Date())
        let id = try XCTUnwrap(archived)
        try await repository.revertMobileArchive(id)
        let snapshot = try await repository.currentSnapshot()
        XCTAssertTrue(snapshot.openArchiveEntries.isEmpty)
        XCTAssertTrue(snapshot.presentedTreeNodes.contains { $0.id == Seed.archivePageID })
    }

    func testSeedRestoresItsExactStateOnEveryLaunch() async throws {
        let repository = try await seededRepository()
        _ = try await repository.archiveMobilePage(Seed.archivePageID, now: Date())
        _ = try await repository.dissolveSplit(Seed.splitID)
        try await repository.seedWorkspaceStructureForUITest()
        let snapshot = try await repository.currentSnapshot()
        XCTAssertTrue(snapshot.openArchiveEntries.isEmpty)
        XCTAssertNotNil(MobileSplitLayout.live(containing: Seed.splitPageIDs[0], in: snapshot))
        XCTAssertEqual(snapshot.workspaces.filter { $0.id == Seed.workspaceID }.count, 1)
    }
}
#endif
