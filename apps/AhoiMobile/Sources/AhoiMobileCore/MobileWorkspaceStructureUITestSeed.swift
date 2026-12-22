#if DEBUG
import Foundation
import AhoiCloudKitSpike

/// DEBUG-only seed for the archive (#35) and split (#34) journeys: one
/// Workspace with the 12 h archive rule, as the Mac would sync it, holding
/// one temporary page and a side-by-side split of two temporary pages. Fixed
/// IDs; every launch restores this exact state (pages live, split live, no
/// archive entry), so a relaunch inside one run starts the same way. No real
/// profile or sync zone is involved.
enum MobileWorkspaceStructureUITestSeed {
    static let argument = "-AhoiUITestStructureSeed"
    static let workspaceID = WorkspaceID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000001")!)
    static let archivePageID = TreeNodeID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000011")!)
    static let splitPageIDs = [
        TreeNodeID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000021")!),
        TreeNodeID(rawValue: UUID(uuidString: "5EED0000-0000-4000-8000-000000000022")!),
    ]
    static let splitID = UUID(uuidString: "5EED0000-0000-4000-8000-000000000031")!

    static func isRequested(arguments: [String] = ProcessInfo.processInfo.arguments) -> Bool {
        arguments.contains(argument)
    }
}

extension LocalFirstRepository {
    func seedWorkspaceStructureForUITest() async throws {
        typealias Seed = MobileWorkspaceStructureUITestSeed
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        let pageIDs = Set([Seed.archivePageID] + Seed.splitPageIDs)
        var working = snapshot
        working.workspaces.removeAll { $0.id == Seed.workspaceID }
        working.treeNodes.removeAll { pageIDs.contains($0.id) }
        working.splitGroups.removeAll { $0.id == Seed.splitID }
        working.archiveEntries.removeAll { entry in entry.snapshot.pages.contains { pageIDs.contains($0.treeNodeID) } }
        working.workspaces.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: Workspace(
            workspaceID: Seed.workspaceID, name: "Archiv 12 h", icon: "",
            sortKey: "zz", archivePolicy: .twelveHours, version: try nextVersion()
        )))
        let pages: [(TreeNodeID, String, String, String)] = [
            (Seed.archivePageID, "Archivtest", "https://example.com/?ahoi-archive", "a0"),
            (Seed.splitPageIDs[0], "Split links", "https://example.com/?ahoi-split-left", "a1"),
            (Seed.splitPageIDs[1], "Split rechts", "https://example.org/?ahoi-split-right", "a2"),
        ]
        for (id, title, url, sortKey) in pages {
            let version = try nextVersion()
            let order = try DesktopWirePayloadCodec().orderKey(sortKey, version: version)
            working.treeNodes.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: try TreeNode(
                treeNodeID: id, workspaceID: Seed.workspaceID, parentID: nil,
                kind: .savedPage, title: title, url: url, icon: "", accent: nil,
                orderKey: order.value, wireSortKey: order.wireValue, isTemporary: true,
                targetKind: .web, localScheme: nil, homeTarget: nil,
                createdAt: version.modifiedAt, version: version
            )))
        }
        working.splitGroups.append(try SplitGroupRecord(
            id: Seed.splitID, workspaceID: Seed.workspaceID,
            topology: SharedSplitTopology(memberIDs: Seed.splitPageIDs, axis: .horizontal, arrangement: .linear),
            ratios: SharedSplitRatios(primary: 500_000, secondary: 500_000),
            version: try nextVersion().normalized(for: SplitGroupRecord.syncFields)
        ))
        try await commitImportedSnapshot(working)
    }
}

extension CompanionAppModel {
    /// Seeds the Workspace and opens its pages on this device without
    /// selecting them, like tabs the user opened and then left. Runs after the
    /// UI-test fixture, which closes the restored tab population.
    func seedWorkspaceStructureForUITestIfRequested(browser: MobileBrowserController) async {
        // Simulate restored tabs without creating hundreds of live WebKit views.
        let args = ProcessInfo.processInfo.arguments
        if args.contains("-AhoiUITestFixture") && args.contains("-AhoiUITestColdTabs") {
            browser.tabs.append(contentsOf: (0..<420).map { offset in
                MobileTabRecord(title: "Ahoi Scale \(offset)", url: "https://scale.example.test/\(offset)",
                                participatesInSharedTabs: false)
            })
        }
        await seedFolderCollapseForUITestIfRequested(browser: browser)
        guard MobileWorkspaceStructureUITestSeed.isRequested() else { return }
        do {
            try await repository.seedWorkspaceStructureForUITest()
            try await refreshLocalState()
        } catch {
            presentOperationFailure(error)
            return
        }
        if args.contains("-AhoiUITestUnopened") { return }
        let pageIDs = [MobileWorkspaceStructureUITestSeed.archivePageID]
            + MobileWorkspaceStructureUITestSeed.splitPageIDs
        for node in snapshot.visibleTreeNodes where pageIDs.contains(node.id) {
            _ = browser.openSharedPage(node, selecting: false)
        }
    }

    /// #117 K7: seeds the folder Workspace and opens its loose page selected,
    /// so the sidebar lists that Workspace's saved hierarchy.
    func seedFolderCollapseForUITestIfRequested(browser: MobileBrowserController) async {
        typealias Seed = MobileFolderCollapseUITestSeed
        guard Seed.isRequested() else { return }
        do {
            try await repository.seedFolderCollapseForUITest()
            try await refreshLocalState()
        } catch {
            presentOperationFailure(error)
            return
        }
        if let node = snapshot.visibleTreeNodes.first(where: { $0.id == Seed.loosePageID }) {
            _ = browser.openSharedPage(node, selecting: true)
        }
    }
}

/// DEBUG-only seed for #117 K7: one Workspace whose saved hierarchy holds two
/// folders, one with a nested folder, and a loose page outside them. Fixed
/// IDs; every launch restores this state. No real profile or sync zone.
enum MobileFolderCollapseUITestSeed {
    static let argument = "-AhoiUITestFolderSeed"
    static let workspaceID = WorkspaceID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000001")!)
    static let northID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000011")!)
    static let northInnerID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000012")!)
    static let southID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000013")!)
    static let northPageID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000021")!)
    static let northInnerPageID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000022")!)
    static let southPageID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000023")!)
    static let loosePageID = TreeNodeID(rawValue: UUID(uuidString: "5EED0117-0000-4000-8000-000000000024")!)

    static var folderIDs: [TreeNodeID] { [northID, northInnerID, southID] }
    static var folderPageIDs: [TreeNodeID] { [northPageID, northInnerPageID, southPageID] }

    static func isRequested(arguments: [String] = ProcessInfo.processInfo.arguments) -> Bool {
        arguments.contains(argument)
    }
}

extension LocalFirstRepository {
    func seedFolderCollapseForUITest() async throws {
        typealias Seed = MobileFolderCollapseUITestSeed
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        let nodeIDs = Set(Seed.folderIDs + Seed.folderPageIDs + [Seed.loosePageID])
        var working = snapshot
        working.workspaces.removeAll { $0.id == Seed.workspaceID }
        working.treeNodes.removeAll { nodeIDs.contains($0.id) }
        working.workspaces.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: Workspace(
            workspaceID: Seed.workspaceID, name: "Ordner 117", icon: "",
            sortKey: "zy", version: try nextVersion()
        )))
        // (id, parent, folder?, title, url, sort key)
        let nodes: [(TreeNodeID, TreeNodeID?, Bool, String, String?, String)] = [
            (Seed.loosePageID, nil, false, "Hafen", "https://example.com/?ahoi-117-loose", "a0"),
            (Seed.northID, nil, true, "Ordner Nord", nil, "a1"),
            (Seed.northPageID, Seed.northID, false, "Nord eins", "https://example.com/?ahoi-117-north", "a0"),
            (Seed.northInnerID, Seed.northID, true, "Ordner Nord innen", nil, "a1"),
            (Seed.northInnerPageID, Seed.northInnerID, false, "Nord innen", "https://example.com/?ahoi-117-inner", "a0"),
            (Seed.southID, nil, true, "Ordner Sued", nil, "a2"),
            (Seed.southPageID, Seed.southID, false, "Sued eins", "https://example.org/?ahoi-117-south", "a0"),
        ]
        for (id, parent, isFolder, title, url, sortKey) in nodes {
            let version = try nextVersion()
            let order = try DesktopWirePayloadCodec().orderKey(sortKey, version: version)
            working.treeNodes.append(CompanionFieldMerge.stampLocal(previous: nil, candidate: try TreeNode(
                treeNodeID: id, workspaceID: Seed.workspaceID, parentID: parent,
                kind: isFolder ? .folder : .savedPage, title: title, url: url, icon: "", accent: nil,
                orderKey: order.value, wireSortKey: order.wireValue, isTemporary: false,
                targetKind: isFolder ? nil : .web, localScheme: nil, homeTarget: nil,
                createdAt: version.modifiedAt, version: version
            )))
        }
        try await commitImportedSnapshot(working)
    }
}

extension MobileBrowserController {
    static let mediaFixtureArgument = "-AhoiUITestMediaFixture"

    /// A local page with media elements whose text reports their `muted`
    /// state; `own` is muted by the page itself and must stay muted (#78).
    func loadUITestMediaFixtureIfRequested(arguments: [String] = ProcessInfo.processInfo.arguments) {
        guard arguments.contains(Self.mediaFixtureArgument),
              let id = selectedTabID, let page = page(for: id, createIfBlank: true) else { return }
        page.load(
            simulatedRequest: URLRequest(url: URL(string: "https://fixture.ahoibrowser.test/media")!),
            responseHTML: """
            <!doctype html><html lang="en"><head>
            <meta name="viewport" content="width=device-width, initial-scale=1">
            <title>Ahoi Media</title></head><body style="font:20px -apple-system,sans-serif;margin:28px">
            <audio id="a" loop></audio><video id="v" playsinline></video><video id="own" muted playsinline></video>
            <p id="state">media-state: pending</p>
            <p id="pip">pip-state: pending</p>
            <script>
            // #64 K5: whether this WebPage offers Picture in Picture to the page.
            pip.textContent = 'pip-state: enabled=' + (document.pictureInPictureEnabled === true)
              + ' webkit=' + (typeof v.webkitSupportsPresentationMode === 'function'
                && v.webkitSupportsPresentationMode('picture-in-picture'));
            const els = [a, v];
            function update() {
              state.textContent = 'media-state: ' + (els.every(e => e.muted) ? 'muted' : 'sound')
                + (own.muted ? ' / own muted' : ' / own sound');
            }
            for (const e of [a, v, own]) e.addEventListener('volumechange', update);
            update();
            </script></body></html>
            """
        )
    }
}
#endif
