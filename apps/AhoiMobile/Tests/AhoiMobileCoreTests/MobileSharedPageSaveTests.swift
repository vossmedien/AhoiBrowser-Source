import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class MobileSharedPageSaveTests: XCTestCase {
    @MainActor
    func testHundredsOfUnopenedSavedPagesStayInTheTreeAcrossSessionRestore() async throws {
        let repository = LocalFirstRepository(store: InMemoryCompanionStore())
        let workspace = try await repository.createWorkspace(name: "Voss")
        let seed = try await repository.createTreeNode(
            workspaceID: workspace.id, kind: .savedPage, title: "Seite", url: "https://example.test/"
        )
        func page(_ index: Int, temporary: Bool = false) throws -> TreeNode {
            try TreeNode(treeNodeID: TreeNodeID(), workspaceID: workspace.id, kind: .savedPage,
                         title: "Page \(index)", url: "https://example.test/\(index)", orderKey: seed.orderKey,
                         wireSortKey: seed.wireSortKey, isTemporary: temporary,
                         targetKind: .web, version: seed.version)
        }
        let saved = try (1...431).map { try page($0) }
        let temporary = try (432...472).map { try page($0, temporary: true) }
        let snapshot = CompanionSnapshot(workspaces: [workspace], treeNodes: saved + temporary)
        let browser = MobileBrowserController()
        let local = (0..<4).map { MobileTabRecord(title: "Active", url: "https://example.test/active/\($0)") }
        browser.selectedTabID = local[0].id
        browser.tabs = local
        browser.reconcileSharedTabs(snapshot: snapshot)
        XCTAssertEqual(browser.normalTabs, local)
        XCTAssertEqual(browser.selectedTabID, local[0].id)
        XCTAssertTrue(browser.pages.isEmpty)
        func synced() -> [MobileSharedTabProjection] {
            MobileSharedTabProjection.unopened(in: snapshot, browser: browser, workspace: workspace.id)
        }
        XCTAssertEqual(Set(synced().map(\.id)), Set(temporary.map(\.id)))

        // Old builds persisted dormant references without Presence or local URL.
        let shells = try (saved + temporary).map { node in
            MobileTabRecord(workspaceID: workspace.id, treeNodeID: node.id, title: node.title, isSaved: !node.isTemporary,
                            presenceID: nil, sharedTarget: try XCTUnwrap(browser.validatedSharedTarget(for: node)),
                            sharedBindingState: .current)
        }
        browser.tabs.append(contentsOf: shells)
        let encoded = try JSONEncoder().encode(browser.persistentSnapshot())
        browser.tabs = try JSONDecoder().decode(MobileBrowserSessionSnapshot.self, from: encoded).tabs
        browser.reconcileSharedTabs(snapshot: .empty)
        XCTAssertEqual(browser.tabs.count, 476, "Missing snapshot data never discards recovery state")
        browser.reconcileSharedTabs(snapshot: snapshot)
        XCTAssertEqual(browser.persistentSnapshot().tabs.count, 4)
        XCTAssertEqual(snapshot.presentedTreeNodes.filter { !$0.isTemporary }.count, 431)
        let opened = try XCTUnwrap(browser.openSharedPage(saved[1]))
        XCTAssertEqual(browser.openSharedPage(saved[1]), opened)
        browser.reconcileSharedTabs(snapshot: snapshot)
        XCTAssertEqual(browser.normalTabs.count, 5)
        XCTAssertNotNil(browser.selectedTab?.presenceID)
        XCTAssertEqual(browser.selectedTabID, opened)
        XCTAssertEqual(browser.persistentSnapshot().tabs.count, 5)
        XCTAssertEqual(synced().count, 41)
        _ = try XCTUnwrap(browser.openSharedPage(temporary[2]))
        XCTAssertEqual(browser.normalTabs.count, 6)
        XCTAssertEqual(synced().count, 40)
        XCTAssertFalse(synced().contains { $0.id == temporary[2].id })
        _ = browser.createTab(mode: .privateBrowsing)
        XCTAssertTrue(synced().isEmpty)
    }

    @MainActor
    func testSaveKeepsInitiatingIdentityAcrossSelectionChangeAndReentrantSave() async throws {
        let repository = LocalFirstRepository(store: InMemoryCompanionStore())
        let workspace = try await repository.createWorkspace(name: "Shared")
        let first = MobileTabRecord(title: "First", url: "https://example.test/first")
        let second = MobileTabRecord(title: "Second", url: "https://example.test/second")
        let browser = MobileBrowserController()
        browser.tabs = [first, second]
        browser.selectedTabID = first.id
        var duplicateCommits = 0

        let saved = await browser.saveSharedPage(for: first.id) { captured, didCommit in
            browser.selectedTabID = second.id
            let duplicate = await browser.saveSharedPage(for: first.id) { _, _ in
                duplicateCommits += 1
                return nil
            }
            XCTAssertNil(duplicate)
            guard let node = try? await repository.saveBrowserPage(
                captured, workspaceID: workspace.id
            ) else { return nil }
            didCommit(node)
            // Model refresh/slow outbound queuing may expose this node before
            // saveSharedPage returns. It must already resolve to the first tab.
            XCTAssertEqual(browser.ensureSharedTab(node), first.id)
            return node
        }

        let nodeID = try XCTUnwrap(saved?.treeNodeID)
        XCTAssertEqual(saved?.id, first.id)
        XCTAssertEqual(browser.selectedTabID, second.id)
        XCTAssertEqual(browser.localTabID(for: nodeID), first.id)
        XCTAssertTrue(try XCTUnwrap(browser.tabs.first { $0.id == first.id }).isSaved)
        XCTAssertFalse(try XCTUnwrap(browser.tabs.first { $0.id == second.id }).isSaved)
        XCTAssertNil(browser.tabs.first { $0.id == second.id }?.treeNodeID)
        XCTAssertEqual(duplicateCommits, 0)
        let snapshot = try await repository.currentSnapshot()
        XCTAssertEqual(snapshot.visibleTreeNodes.count, 1)
        XCTAssertEqual(snapshot.visibleTreeNodes.first?.url, first.url)
    }

    @MainActor
    func testClosedInitiatingTabDoesNotBindTheReplacementOrStealSelection() async throws {
        let repository = LocalFirstRepository(store: InMemoryCompanionStore())
        let workspace = try await repository.createWorkspace(name: "Saved")
        let first = MobileTabRecord(title: "First", url: "https://example.test/first")
        let remaining = MobileTabRecord(title: "Remain")
        let browser = MobileBrowserController()
        browser.tabs = [first, remaining]
        browser.selectedTabID = first.id

        let result = await browser.saveSharedPage(for: first.id) { captured, didCommit in
            browser.close(first.id)
            guard let node = try? await repository.saveBrowserPage(
                captured, workspaceID: workspace.id
            ) else { return nil }
            didCommit(node)
            return node
        }

        XCTAssertNil(result)
        XCTAssertEqual(browser.selectedTabID, remaining.id)
        XCTAssertNil(browser.selectedTab?.treeNodeID)
        XCTAssertEqual(browser.selectedTab?.isSaved, false)
        let snapshot = try await repository.currentSnapshot()
        XCTAssertEqual(snapshot.visibleTreeNodes.count, 1,
                       "The deliberate save survives closing its local runtime.")
        let node = try XCTUnwrap(snapshot.visibleTreeNodes.first)
        XCTAssertEqual(browser.recentlyClosedTab?.treeNodeID, node.id)
        browser.undoClose()
        XCTAssertEqual(browser.localTabID(for: node.id), first.id)
        XCTAssertEqual(browser.ensureSharedTab(node), first.id)
        XCTAssertEqual(browser.tabs.count, 2)
    }

    @MainActor
    func testFailedOrPrivateSaveCannotChangeSavedState() async {
        let normal = MobileTabRecord(url: "https://example.test")
        let privateTab = MobileTabRecord(url: "https://private.test", mode: .privateBrowsing)
        let browser = MobileBrowserController()
        browser.tabs = [normal, privateTab]
        var privateCommitWasCalled = false
        let privateResult = await browser.saveSharedPage(for: privateTab.id) { _, _ in
            privateCommitWasCalled = true
            return nil
        }
        let normalResult = await browser.saveSharedPage(for: normal.id) { _, _ in nil }
        XCTAssertNil(privateResult)
        XCTAssertNil(normalResult)
        XCTAssertFalse(privateCommitWasCalled)
        XCTAssertEqual(browser.tabs, [normal, privateTab])
        XCTAssertTrue(browser.sharedPageSavesInFlight.isEmpty)
    }

    func testRepeatedSaveUpdatesAndMovesOneNodeWithoutReplacingIdentity() async throws {
        let repository = LocalFirstRepository(store: InMemoryCompanionStore())
        let firstWorkspace = try await repository.createWorkspace(name: "First")
        let secondWorkspace = try await repository.createWorkspace(name: "Second")
        var tab = MobileTabRecord(title: "Original", url: "https://example.test/original")
        let original = try await repository.saveBrowserPage(tab, workspaceID: firstWorkspace.id)
        // Mirror the controller's bind: since 4e64c5f a repeated save needs a
        // current binding, not merely a copied tree-node identity.
        tab.treeNodeID = original.id
        tab.sharedBindingState = .current
        tab.customTitle = "User title"
        tab.url = "https://example.test/updated"
        let updated = try await repository.saveBrowserPage(tab, workspaceID: secondWorkspace.id)
        let snapshot = try await repository.currentSnapshot()
        XCTAssertEqual(updated.id, original.id)
        XCTAssertEqual(updated.createdAt, original.createdAt)
        XCTAssertEqual(updated.workspaceID, secondWorkspace.id)
        // A repeated Save changes persistence/location only; the page keeps
        // its own title and target, never the runtime WebKit/custom-title cache.
        XCTAssertEqual(updated.title, original.title)
        XCTAssertEqual(updated.url, original.url)
        XCTAssertNil(updated.parentID)
        XCTAssertEqual(snapshot.visibleTreeNodes.count, 1)

        _ = try await repository.deleteTreeNode(original.id)
        do {
            _ = try await repository.saveBrowserPage(tab, workspaceID: secondWorkspace.id)
            XCTFail("Saving a stale binding must not resurrect or duplicate a deleted page.")
        } catch {
            XCTAssertEqual(error as? LocalCompanionStoreError, .notFound)
        }
        let deletedSnapshot = try await repository.currentSnapshot()
        XCTAssertTrue(deletedSnapshot.visibleTreeNodes.isEmpty)
        XCTAssertEqual(deletedSnapshot.treeNodes.count, 1)
    }
}
