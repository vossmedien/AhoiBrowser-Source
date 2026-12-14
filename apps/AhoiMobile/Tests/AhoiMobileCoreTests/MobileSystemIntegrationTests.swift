import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

/// #69 (widget, search intent, Spotlight, Handoff) and #76 (share inbox).
@MainActor
final class MobileSystemIntegrationTests: XCTestCase {
    private var container: URL!

    override func setUpWithError() throws {
        container = FileManager.default.temporaryDirectory
            .appendingPathComponent("MobileSystemIntegrationTests-\(UUID())", isDirectory: true)
        try FileManager.default.createDirectory(at: container, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? FileManager.default.removeItem(at: container)
    }

    // MARK: Share inbox (#76)

    func testShareInboxRoundTripsWebLinksOldestFirstAndEmptiesItself() throws {
        let inbox = AhoiShareInbox(containerURL: container)
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        try inbox.enqueue(URL(string: "https://example.org/b")!, now: now.addingTimeInterval(1))
        try inbox.enqueue(URL(string: "http://example.com/a")!, now: now)
        let drained = inbox.drain(now: now.addingTimeInterval(2))
        XCTAssertEqual(drained.map(\.url.absoluteString), ["http://example.com/a", "https://example.org/b"])
        XCTAssertEqual(inbox.drain(now: now.addingTimeInterval(3)), [])
    }

    func testShareInboxRejectsEverythingButCredentialFreeWebLinks() {
        let inbox = AhoiShareInbox(containerURL: container)
        for raw in ["javascript:alert(1)", "file:///etc/passwd", "ahoibrowser-system://favorite",
                    "https://user:secret@example.com/", "data:text/html,hi", "https:///nohost"] {
            XCTAssertThrowsError(try inbox.enqueue(URL(string: raw)!), raw) { error in
                XCTAssertEqual(error as? AhoiShareInbox.Failure, .unsupportedURL)
            }
        }
        let long = URL(string: "https://example.com/?" + String(repeating: "a", count: 9_000))!
        XCTAssertThrowsError(try inbox.enqueue(long))
    }

    func testShareInboxIsBoundedAndDropsForeignDamagedExpiredAndFutureFiles() throws {
        let inbox = AhoiShareInbox(containerURL: container)
        let now = Date(timeIntervalSince1970: 1_800_000_000)
        for index in 0..<AhoiShareInbox.maximumPendingEntries {
            try inbox.enqueue(URL(string: "https://example.com/\(index)")!, now: now)
        }
        XCTAssertThrowsError(try inbox.enqueue(URL(string: "https://example.com/full")!, now: now)) {
            XCTAssertEqual($0 as? AhoiShareInbox.Failure, .full)
        }
        XCTAssertEqual(inbox.drain(now: now).count, AhoiShareInbox.maximumPendingEntries)

        let directory = inbox.directoryURL
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .millisecondsSince1970
        func plant(_ entry: AhoiShareInboxEntry, as id: UUID) throws {
            try encoder.encode(entry).write(to: directory.appendingPathComponent(AhoiShareInbox.fileName(for: id)))
        }
        let expired = AhoiShareInboxEntry(url: URL(string: "https://example.com/old")!,
                                          createdAt: now.addingTimeInterval(-AhoiShareInbox.lifetime - 1))
        try plant(expired, as: expired.id)
        let future = AhoiShareInboxEntry(url: URL(string: "https://example.com/future")!,
                                         createdAt: now.addingTimeInterval(3_600))
        try plant(future, as: future.id)
        let renamed = AhoiShareInboxEntry(url: URL(string: "https://example.com/renamed")!, createdAt: now)
        try plant(renamed, as: UUID())
        let damagedID = UUID()
        try Data("{".utf8).write(to: directory.appendingPathComponent(AhoiShareInbox.fileName(for: damagedID)))
        try Data("x".utf8).write(to: directory.appendingPathComponent("notes.txt"))
        let valid = try inbox.enqueue(URL(string: "https://example.com/valid")!, now: now)

        XCTAssertEqual(inbox.drain(now: now), [valid])
        let left = try FileManager.default.contentsOfDirectory(atPath: directory.path)
        XCTAssertEqual(left, ["notes.txt"], "every entry file is consumed, foreign files are left alone")
    }

    func testExpiredLinksNoLongerBlockNewOnesAndLongLinksFit() throws {
        let inbox = AhoiShareInbox(containerURL: container)
        let old = Date(timeIntervalSince1970: 1_800_000_000)
        for index in 0..<AhoiShareInbox.maximumPendingEntries {
            try inbox.enqueue(URL(string: "https://example.com/\(index)")!, now: old)
        }
        let later = old.addingTimeInterval(AhoiShareInbox.lifetime + 1)
        let long = URL(string: "https://example.com/" + String(repeating: "a/", count: 4_000))!
        let fresh = try inbox.enqueue(long, now: later)
        XCTAssertEqual(inbox.drain(now: later), [fresh])
    }

    // MARK: Excerpt and widget link (#69 K1)

    func testExcerptRoundTripsWithinLimitsAndRejectsDamage() throws {
        let favorite = AhoiSystemExcerpt.Favorite(
            id: UUID(), workspaceID: UUID(), title: String(repeating: "T", count: 500),
            host: "example.org", workspaceName: " Hafen\n"
        )
        let excerpt = AhoiSystemExcerpt(
            favorites: Array(repeating: favorite, count: 12), lastWorkspaceName: "Hafen"
        )
        XCTAssertEqual(excerpt.favorites.count, AhoiSystemExcerpt.maximumFavorites)
        XCTAssertEqual(favorite.title.count, AhoiSystemExcerpt.maximumTitleLength)
        XCTAssertEqual(favorite.workspaceName, "Hafen")
        try excerpt.write(containerURL: container)
        XCTAssertEqual(AhoiSystemExcerpt.read(containerURL: container), excerpt)

        try Data("{\"version\":2}".utf8).write(to: AhoiSystemExcerpt.fileURL(in: container))
        XCTAssertNil(AhoiSystemExcerpt.read(containerURL: container))
    }

    func testSystemLinkParsesOnlyItsExactForm() throws {
        let node = UUID(), workspace = UUID()
        let link = AhoiSystemLink.favorite(nodeID: node, workspaceID: workspace)
        XCTAssertEqual(AhoiSystemLink(url: link.url), link)
        for raw in [
            "ahoibrowser-system://favorite?node=\(node)",
            "ahoibrowser-system://favorite?workspace=\(workspace)&node=\(node)",
            "ahoibrowser-system://other?node=\(node)&workspace=\(workspace)",
            "ahoibrowser-system://favorite/x?node=\(node)&workspace=\(workspace)",
            "https://favorite?node=\(node)&workspace=\(workspace)",
            "ahoibrowser-system://favorite?node=\(node)&workspace=\(workspace)&url=https://evil.example",
        ] {
            XCTAssertNil(AhoiSystemLink(url: URL(string: raw)!), raw)
        }
        XCTAssertTrue(AhoiSystemLink.usesSystemScheme(URL(string: "AHOIBROWSER-SYSTEM://x")!))
        XCTAssertFalse(AhoiSystemLink.usesSystemScheme(URL(string: "https://example.com")!))
    }

    func testRequestCenterDeduplicatesBoundsAndRejectsInvalidInput() {
        let center = MobileSystemRequestCenter()
        let link = AhoiSystemLink.favorite(nodeID: UUID(), workspaceID: UUID())
        XCTAssertTrue(center.submit(systemLink: link.url))
        XCTAssertTrue(center.submit(systemLink: link.url))
        XCTAssertTrue(center.submit(systemLink: URL(string: "ahoibrowser-system://broken")!))
        XCTAssertFalse(center.submit(systemLink: URL(string: "https://example.com")!))
        center.submit(.search("   "))
        center.submit(.search(String(repeating: "q", count: 1_001)))
        center.submit(.spotlight(identifier: "tab:not-a-uuid"))
        center.submit(.search(" ahoi "))
        XCTAssertEqual(center.takeAll(), [
            .favorite(nodeID: favoriteNode(link), workspaceID: favoriteWorkspace(link)), .search("ahoi"),
        ])
        for index in 0..<20 { center.submit(.search("q\(index)")) }
        XCTAssertEqual(center.takeAll().count, MobileSystemRequestCenter.maximumPending)
    }

    // MARK: Projections: never private (#69 iOS-10 K2)

    func testSpotlightIndexesBookmarksAndNormalTabsButNeverPrivateOrSeparated() throws {
        let separated = WorkspaceID(), regular = WorkspaceID()
        let version = makeVersion()
        let bookmark = try BookmarkRecord(kind: .url, rootKind: .mobile, sortKey: "A",
                                          title: "Kompass", url: "https://example.com/k", version: version)
        let script = try BookmarkRecord(kind: .url, rootKind: .mobile, sortKey: "B",
                                        title: "Script", url: "javascript:alert(1)", version: version)
        let folder = try BookmarkRecord(kind: .folder, rootKind: .mobile, sortKey: "C",
                                        title: "Folder", url: "", version: version)
        let tabs = [
            MobileTabRecord(workspaceID: regular, url: "https://example.org/open", mode: .normal),
            MobileTabRecord(workspaceID: separated, url: "https://example.org/isolated", mode: .normal),
            MobileTabRecord(url: "https://example.org/secret", mode: .privateBrowsing),
            MobileTabRecord(url: nil, mode: .normal),
        ]
        let entries = MobileSystemProjection.spotlightEntries(
            bookmarks: [bookmark, script, folder], tabs: tabs, isSeparated: { $0 == separated }
        )
        XCTAssertEqual(entries.map(\.url.absoluteString), ["https://example.com/k", "https://example.org/open"])
        XCTAssertEqual(entries.map(\.kind), [.bookmark, .tab])
        for entry in entries {
            let parsed = try XCTUnwrap(MobileSpotlightEntry.parse(entry.uniqueIdentifier))
            XCTAssertEqual(parsed.0, entry.kind)
            XCTAssertEqual(parsed.1, entry.id)
        }
        XCTAssertNil(MobileSystemProjection.handoffTab(selected: tabs[2], isSeparated: { _ in false }))
        XCTAssertNil(MobileSystemProjection.handoffTab(selected: tabs[1], isSeparated: { $0 == separated }))
        XCTAssertEqual(MobileSystemProjection.handoffTab(selected: tabs[0], isSeparated: { _ in false })?.url,
                       URL(string: "https://example.org/open"))
    }

    func testExcerptListsFavoritesOfNormalWorkspacesLastActiveFirst() throws {
        let suite = "MobileSystemIntegrationTests.\(UUID())"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let first = WorkspaceID(), last = WorkspaceID(), separated = WorkspaceID()
        let version = makeVersion()
        let workspaces = [
            Workspace(workspaceID: first, name: "Inbox", sortKey: "a", version: version),
            Workspace(workspaceID: last, name: "Hafen", sortKey: "b", version: version),
            Workspace(workspaceID: separated, name: "Isoliert", sortKey: "c", version: version),
        ]
        let pages = try [first, last, separated].map { try savedPage(in: $0, title: "Seite") }
        let snapshot = CompanionSnapshot(workspaces: workspaces, treeNodes: pages)
        for page in pages {
            let context = MobileWorkspaceFavorites.Context(namespace: .main, workspaceID: page.workspaceID, mode: .normal)
            try MobileWorkspaceFavorites(defaults: defaults) { (context, pages) }.add(page.id, in: context)
        }
        let excerpt = MobileSystemProjection.excerpt(
            snapshot: snapshot, defaults: defaults, lastWorkspaceID: last, isSeparated: { $0 == separated }
        )
        XCTAssertEqual(excerpt.favorites.map(\.workspaceName), ["Hafen", "Inbox"])
        XCTAssertEqual(excerpt.favorites.map(\.host), ["example.org", "example.org"])
        XCTAssertEqual(excerpt.lastWorkspaceName, "Hafen")
        let encoded = String(decoding: try JSONEncoder().encode(excerpt), as: UTF8.self)
        XCTAssertFalse(encoded.contains("/favorite"), "the excerpt carries hosts, never full URLs")
    }

    // MARK: Opening from the system (#76 K2/K3, #69 K2)

    func testSystemLinksOpenANormalTabInTheLastActiveWorkspaceEvenBehindALockedPrivateTab() async throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        XCTAssertNil(browser.openSystemURL(URL(string: "https://example.com")!), "nothing opens before load")
        await browser.load()
        let inbox = WorkspaceID(), harbour = WorkspaceID()
        let inboxTab = browser.createTab(workspaceID: inbox)
        let harbourTab = browser.createTab(workspaceID: harbour)
        browser.select(inboxTab)
        browser.select(harbourTab)
        let privateTab = browser.createTab(mode: .privateBrowsing)
        XCTAssertEqual(browser.selectedTabID, privateTab)
        XCTAssertEqual(browser.lastActiveNormalWorkspaceID, harbour)

        let opened = try XCTUnwrap(browser.openSystemURL(URL(string: "https://example.com/shared")!))
        let record = try XCTUnwrap(browser.tabs.first { $0.id == opened })
        XCTAssertEqual(record.mode, .normal)
        XCTAssertEqual(record.workspaceID, harbour)
        XCTAssertEqual(record.url, "https://example.com/shared")
        XCTAssertEqual(browser.selectedTabID, opened, "the new normal tab covers the private one")
        XCTAssertTrue(browser.tabs.contains { $0.id == privateTab }, "the private session stays as it is")

        XCTAssertNil(browser.openSystemURL(URL(string: "javascript:alert(1)")!))
        XCTAssertFalse(browser.selectNormalTabFromSystem(privateTab))
        XCTAssertTrue(browser.selectNormalTabFromSystem(inboxTab))
        XCTAssertEqual(browser.selectedTabID, inboxTab)
    }

    // MARK: Helpers

    private func makeVersion() -> SyncVersion {
        let device = DeviceID()
        return SyncVersion(
            modifiedAt: HybridLogicalClock(physicalMilliseconds: 1_790_000_000_000, nodeID: device),
            modifiedBy: device
        )
    }

    private func savedPage(in workspace: WorkspaceID, title: String) throws -> TreeNode {
        let device = DeviceID()
        return try TreeNode(
            treeNodeID: TreeNodeID(), workspaceID: workspace, kind: .savedPage,
            title: title, url: "https://example.org/favorite",
            orderKey: OrderKey(components: [100], tieBreaker: device),
            isTemporary: false, targetKind: .web,
            version: SyncVersion(
                modifiedAt: HybridLogicalClock(physicalMilliseconds: 1_790_000_000_000, nodeID: device),
                modifiedBy: device
            )
        )
    }

    private func favoriteNode(_ link: AhoiSystemLink) -> UUID {
        if case let .favorite(node, _) = link { return node }
        return UUID()
    }

    private func favoriteWorkspace(_ link: AhoiSystemLink) -> UUID {
        if case let .favorite(_, workspace) = link { return workspace }
        return UUID()
    }
}
