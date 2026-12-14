import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

@MainActor
final class MobileWorkspaceFavoritesTests: XCTestCase {
    private typealias Favorites = MobileWorkspaceFavorites
    private typealias Context = Favorites.Context

    @MainActor
    private final class Fixture {
        let suite = "MobileWorkspaceFavoritesTests.\(UUID())"
        let defaults: UserDefaults
        var context: Context?
        var nodes: [TreeNode] = []
        var providerReads = 0

        init(workspace: WorkspaceID = WorkspaceID()) {
            defaults = UserDefaults(suiteName: suite)!
            context = Context(namespace: .main, workspaceID: workspace, mode: .normal)
        }

        func makeFavorites() -> Favorites {
            Favorites(defaults: UserDefaults(suiteName: suite)!) { [unowned self] in
                providerReads += 1
                guard let context else { return nil }
                return (context, nodes)
            }
        }

        func bytes() throws -> Data {
            try JSONSerialization.data(
                withJSONObject: defaults.persistentDomain(forName: suite) ?? [:],
                options: [.sortedKeys])
        }

        func cleanup() { defaults.removePersistentDomain(forName: suite) }
    }

    private func node(
        in workspace: WorkspaceID, kind: TreeNodeKind = .savedPage,
        temporary: Bool = false, id: TreeNodeID = TreeNodeID()
    ) throws -> TreeNode {
        let device = DeviceID()
        let clock = HybridLogicalClock(physicalMilliseconds: 1_790_000_000_000, nodeID: device)
        return try TreeNode(
            treeNodeID: id, workspaceID: workspace, kind: kind,
            title: "NeverPersistThisTitle", url: kind == .folder ? nil : "https://example.test/same",
            orderKey: OrderKey(components: [100], tieBreaker: device),
            isTemporary: temporary, targetKind: kind == .folder ? nil : .web,
            version: SyncVersion(modifiedAt: clock, modifiedBy: device))
    }

    func testSavedIsNotFavoriteAndEqualURLsKeepDistinctOrderedReferences() throws {
        let f = Fixture(); defer { f.cleanup() }
        let context = try XCTUnwrap(f.context)
        let a = try node(in: context.workspaceID), b = try node(in: context.workspaceID)
        f.nodes = [a, b]
        let favorites = f.makeFavorites()
        XCTAssertEqual(try favorites.referenceIDs(in: context), [])
        XCTAssertEqual(try favorites.resolvedNodes(in: context), [])
        try favorites.add(b.id, in: context)
        try favorites.add(a.id, in: context)
        try favorites.add(b.id, in: context)
        let reopened = f.makeFavorites()
        XCTAssertEqual(try reopened.referenceIDs(in: context), [b.id, a.id])
        XCTAssertEqual(try reopened.resolvedNodes(in: context).map(\.id), [b.id, a.id])
        let persisted = String(decoding: try f.bytes(), as: UTF8.self)
        XCTAssertFalse(persisted.contains("NeverPersistThisTitle"))
        XCTAssertFalse(persisted.contains("example.test"))
        try reopened.remove(b.id, in: context)
        XCTAssertEqual(try favorites.referenceIDs(in: context), [a.id])
    }

    func testWorkspaceAndNamespacePreferencesAndVisibilityStayIndependent() throws {
        let f = Fixture(); defer { f.cleanup() }
        let main = try XCTUnwrap(f.context)
        let page = try node(in: main.workspaceID)
        f.nodes = [page]
        let favorites = f.makeFavorites()
        try favorites.add(page.id, in: main)
        try favorites.setVisible(false, section: .bookmarks, in: main)
        XCTAssertFalse(try favorites.isVisible(.bookmarks, in: main))
        XCTAssertTrue(try favorites.isVisible(.favorites, in: main))

        let isolated = Context(namespace: try XCTUnwrap(.separatedWorkspace(main.workspaceID.rawValue)),
                               workspaceID: main.workspaceID, mode: .normal)
        f.context = isolated
        XCTAssertEqual(try favorites.referenceIDs(in: isolated), [])
        XCTAssertTrue(try favorites.isVisible(.bookmarks, in: isolated))
        try favorites.setVisible(false, section: .favorites, in: isolated)
        f.context = Context(namespace: .main, workspaceID: WorkspaceID(), mode: .normal)
        let other = try XCTUnwrap(f.context)
        XCTAssertEqual(try favorites.referenceIDs(in: other), [])
        XCTAssertTrue(try favorites.isVisible(.favorites, in: other))

        f.context = main
        let reopened = f.makeFavorites()
        XCTAssertEqual(try reopened.referenceIDs(in: main), [page.id])
        XCTAssertFalse(try reopened.isVisible(.bookmarks, in: main))
        XCTAssertTrue(try reopened.isVisible(.favorites, in: main))
        f.context = isolated
        XCTAssertFalse(try reopened.isVisible(.favorites, in: isolated))
    }

    func testPrivateReadsNeverCallProviderAndEveryMutationIsRefused() throws {
        let f = Fixture(); defer { f.cleanup() }
        let normal = try XCTUnwrap(f.context)
        let page = try node(in: normal.workspaceID)
        f.nodes = [page]
        let favorites = f.makeFavorites()
        try favorites.add(page.id, in: normal)
        let before = try f.bytes()
        let privateContext = Context(namespace: .main, workspaceID: normal.workspaceID,
                                     mode: .privateBrowsing)
        f.providerReads = 0
        XCTAssertEqual(try favorites.referenceIDs(in: privateContext), [])
        XCTAssertEqual(try favorites.resolvedNodes(in: privateContext), [])
        XCTAssertEqual(favorites.eligibleNodes(in: privateContext), [])
        XCTAssertFalse(try favorites.isVisible(.bookmarks, in: privateContext))
        XCTAssertFalse(try favorites.isVisible(.favorites, in: privateContext))
        let actions: [@MainActor () throws -> Void] = [
            { try favorites.add(page.id, in: privateContext) },
            { try favorites.remove(page.id, in: privateContext) },
            { try favorites.move(page.id, by: 1, in: privateContext) },
            { try favorites.setVisible(false, section: .favorites, in: privateContext) },
        ]
        for action in actions {
            XCTAssertThrowsError(try action()) { error in
                XCTAssertEqual(error as? Favorites.Failure, .unavailableContext)
            }
        }
        XCTAssertEqual(f.providerReads, 0)
        XCTAssertEqual(try f.bytes(), before)
    }

    func testUnavailableAndStaleContextsCannotReadOrMutateAnotherScope() throws {
        let f = Fixture(); defer { f.cleanup() }
        let main = try XCTUnwrap(f.context)
        let page = try node(in: main.workspaceID)
        f.nodes = [page]
        let favorites = f.makeFavorites()
        try favorites.add(page.id, in: main)
        let before = try f.bytes()
        let isolated = Context(namespace: try XCTUnwrap(.separatedWorkspace(main.workspaceID.rawValue)),
                               workspaceID: main.workspaceID, mode: .normal)
        // A provider that still exposes main cannot satisfy an isolated request.
        XCTAssertEqual(try favorites.referenceIDs(in: isolated), [])
        XCTAssertThrowsError(try favorites.add(page.id, in: isolated))
        f.context = nil
        XCTAssertEqual(try favorites.resolvedNodes(in: main), [])
        XCTAssertThrowsError(try favorites.remove(page.id, in: main))
        XCTAssertThrowsError(try favorites.setVisible(false, section: .bookmarks, in: main))
        let mismatch = Context(namespace: isolated.namespace, workspaceID: WorkspaceID(), mode: .normal)
        f.context = mismatch
        XCTAssertEqual(favorites.eligibleNodes(in: mismatch), [])
        XCTAssertThrowsError(try favorites.add(page.id, in: mismatch))
        XCTAssertEqual(try f.bytes(), before)
        f.context = main
        XCTAssertEqual(try favorites.referenceIDs(in: main), [page.id])
    }

    func testStaleNodesStayReferencedAndResolveAgainWhenTheyReturn() throws {
        let f = Fixture(); defer { f.cleanup() }
        let context = try XCTUnwrap(f.context)
        let pages = try (0..<4).map { _ in try node(in: context.workspaceID) }
        f.nodes = pages
        let favorites = f.makeFavorites()
        for page in pages { try favorites.add(page.id, in: context) }
        var temporary = pages[1]; temporary.isTemporary = true
        var moved = pages[2]; moved.workspaceID = WorkspaceID()
        var deleted = pages[3]
        deleted.tombstone = Tombstone(
            entityID: deleted.id.rawValue, deletedAt: deleted.version.modifiedAt,
            deletedBy: deleted.version.modifiedBy, originalParentID: nil,
            originalOrderKey: deleted.orderKey, purgeAfterMilliseconds: UInt64.max)
        f.nodes = [temporary, moved, deleted] // pages[0] is temporarily absent.
        XCTAssertEqual(try favorites.resolvedNodes(in: context), [])
        XCTAssertEqual(try favorites.referenceIDs(in: context), pages.map(\.id))
        f.nodes = pages
        XCTAssertEqual(try favorites.resolvedNodes(in: context), pages)
    }

    func testReorderSwapsVisibleNeighborsWithoutMovingDormantSlots() throws {
        let f = Fixture(); defer { f.cleanup() }
        let context = try XCTUnwrap(f.context)
        let a = try node(in: context.workspaceID), dormant = try node(in: context.workspaceID)
        let b = try node(in: context.workspaceID)
        f.nodes = [a, dormant, b]
        let favorites = f.makeFavorites()
        for page in f.nodes { try favorites.add(page.id, in: context) }
        f.nodes = [a, b]
        try favorites.move(b.id, by: -1, in: context)
        XCTAssertEqual(try favorites.referenceIDs(in: context), [b.id, dormant.id, a.id])
        XCTAssertEqual(try favorites.resolvedNodes(in: context).map(\.id), [b.id, a.id])
        let before = try f.bytes()
        try favorites.move(b.id, by: -1, in: context) // At the first visible position.
        XCTAssertThrowsError(try favorites.move(dormant.id, by: 1, in: context))
        XCTAssertThrowsError(try favorites.move(a.id, by: Int.max, in: context))
        XCTAssertEqual(try f.bytes(), before)
        f.nodes = [a, dormant, b]
        XCTAssertEqual(try f.makeFavorites().resolvedNodes(in: context).map(\.id), [b.id, dormant.id, a.id])
    }

    func testAddRevalidatesTargetAndRejectsAmbiguousOrIneligibleNodes() throws {
        let f = Fixture(); defer { f.cleanup() }
        let context = try XCTUnwrap(f.context)
        let saved = try node(in: context.workspaceID)
        let folder = try node(in: context.workspaceID, kind: .folder)
        let temporary = try node(in: context.workspaceID, temporary: true)
        let foreign = try node(in: WorkspaceID())
        let duplicate = try node(in: context.workspaceID)
        f.nodes = [saved, folder, temporary, foreign, duplicate, duplicate]
        let favorites = f.makeFavorites()
        XCTAssertEqual(favorites.eligibleNodes(in: context).map(\.id), [saved.id])
        for invalid in [folder, temporary, foreign, duplicate] {
            XCTAssertThrowsError(try favorites.add(invalid.id, in: context))
        }
        // The rendered node became temporary before the user action.
        f.nodes[0].isTemporary = true
        XCTAssertThrowsError(try favorites.add(saved.id, in: context))
        XCTAssertEqual(try favorites.referenceIDs(in: context), [])
    }

    func testDamagedOrUnknownPreferencesAreNeverSilentlyOverwritten() throws {
        let f = Fixture(); defer { f.cleanup() }
        let context = try XCTUnwrap(f.context)
        let page = try node(in: context.workspaceID)
        f.nodes = [page]
        let favorites = f.makeFavorites()
        try favorites.add(page.id, in: context)
        let key = try XCTUnwrap(f.defaults.persistentDomain(forName: f.suite)?.keys.first)
        let good: [String: Any] = ["ids": [page.id.rawValue.uuidString.lowercased()],
                                   "bookmarksVisible": true, "favoritesVisible": true]
        var unknown = good; unknown["futureField"] = true
        var invalidID = good; invalidID["ids"] = ["not-a-uuid"]
        var duplicate = good; duplicate["ids"] = Array(repeating: page.id.rawValue.uuidString.lowercased(), count: 2)
        let damagedValues: [Any] = ["broken", unknown, invalidID, duplicate]
        for damaged in damagedValues {
            f.defaults.set(damaged, forKey: key)
            let before = try f.bytes()
            XCTAssertThrowsError(try favorites.referenceIDs(in: context)) { error in
                XCTAssertEqual(error as? Favorites.Failure, .invalidPreferences)
            }
            XCTAssertThrowsError(try favorites.remove(page.id, in: context))
            XCTAssertThrowsError(try favorites.setVisible(false, section: .favorites, in: context))
            XCTAssertEqual(try f.bytes(), before)
        }
    }
}
