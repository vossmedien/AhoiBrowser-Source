#if DEBUG
import Foundation
import AhoiCloudKitSpike

/// DEBUG-only seed for the system-integration journeys (#69, #76): Workspace
/// "Hafen" with one saved page marked as favorite, one bookmark, and an open
/// normal tab in "Hafen" that is the most recently used one. With
/// `privateArgument` a private tab "Ahoi Geheimtipp" is selected on top. Fixed
/// IDs and local data only; no real profile or sync zone is involved.
enum MobileSystemIntegrationUITestSeed {
    static let argument = "-AhoiUITestSystemSeed"
    static let privateArgument = "-AhoiUITestSystemSeedPrivate"
    static let workspaceID = WorkspaceID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000101")!)
    static let favoriteID = TreeNodeID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000111")!)
    static let favoriteURL = "https://example.org/?ahoi-favorite"
    static let bookmarkTitle = "Ahoi Kompass Lesezeichen"
    static let bookmarkURL = "https://example.com/?ahoi-bookmark"
    static let harbourTabURL = URL(string: "https://fixture.ahoibrowser.test/hafen")!
    static let privateTabURL = URL(string: "https://fixture.ahoibrowser.test/geheim")!
}

extension CompanionAppModel {
    func seedSystemIntegrationForUITestIfRequested(browser: MobileBrowserController) async {
        typealias Seed = MobileSystemIntegrationUITestSeed
        let arguments = ProcessInfo.processInfo.arguments
        guard arguments.contains(Seed.argument) else { return }
        do {
            try await repository.seedSystemIntegrationForUITest()
            try await refreshLocalState()
        } catch {
            presentOperationFailure(error)
            return
        }
        if !snapshot.visibleBookmarks.contains(where: { $0.url == Seed.bookmarkURL }) {
            _ = await createBookmark(
                kind: .url, rootKind: .mobile, parentID: nil,
                title: Seed.bookmarkTitle, url: Seed.bookmarkURL
            )
        }
        let context = MobileWorkspaceFavorites.Context(namespace: .main, workspaceID: Seed.workspaceID, mode: .normal)
        let nodes = snapshot.presentedTreeNodes
        try? MobileWorkspaceFavorites(defaults: defaults) { (context, nodes) }.add(Seed.favoriteID, in: context)
        browser.loadSystemIntegrationUITestTabs(selectPrivate: arguments.contains(Seed.privateArgument))
    }
}

extension LocalFirstRepository {
    func seedSystemIntegrationForUITest() async throws {
        typealias Seed = MobileSystemIntegrationUITestSeed
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        var working = snapshot
        working.workspaces.removeAll { $0.id == Seed.workspaceID }
        working.treeNodes.removeAll { $0.id == Seed.favoriteID }
        working.workspaces.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: Workspace(
            workspaceID: Seed.workspaceID, name: "Hafen", icon: "", sortKey: "zy", version: try nextVersion()
        )))
        let version = try nextVersion()
        let order = try DesktopWirePayloadCodec().orderKey("a0", version: version)
        working.treeNodes.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: try TreeNode(
            treeNodeID: Seed.favoriteID, workspaceID: Seed.workspaceID, parentID: nil,
            kind: .savedPage, title: "Ahoi Leuchtturm", url: Seed.favoriteURL, icon: "", accent: nil,
            orderKey: order.value, wireSortKey: order.wireValue, isTemporary: false,
            targetKind: .web, localScheme: nil, homeTarget: nil,
            createdAt: version.modifiedAt, version: version
        )))
        try await commitImportedSnapshot(working)
    }
}

extension MobileBrowserController {
    /// A normal tab in "Hafen" (the last active Workspace) and, on request, a
    /// selected private tab. Pages are simulated; nothing reaches the network.
    func loadSystemIntegrationUITestTabs(selectPrivate: Bool) {
        typealias Seed = MobileSystemIntegrationUITestSeed
        let harbour = createTab(workspaceID: Seed.workspaceID, select: !selectPrivate, participatesInSharedTabs: false)
        loadSimulatedSeedPage(harbour, url: Seed.harbourTabURL, title: "Ahoi Hafenkante")
        guard selectPrivate else { return }
        let secret = createTab(mode: .privateBrowsing, select: true)
        loadSimulatedSeedPage(secret, url: Seed.privateTabURL, title: "Ahoi Geheimtipp")
    }

    private func loadSimulatedSeedPage(_ id: UUID, url: URL, title: String) {
        guard let page = page(for: id, createIfBlank: true) else { return }
        page.load(
            simulatedRequest: URLRequest(url: url),
            responseHTML: "<html><title>\(title)</title><body><h1>\(title)</h1></body></html>"
        )
        guard let index = tabs.firstIndex(where: { $0.id == id }) else { return }
        tabs[index].url = url.absoluteString
        tabs[index].title = title
        tabs[index].lastActiveAt = Date()
        persistSoon()
    }
}
#endif
