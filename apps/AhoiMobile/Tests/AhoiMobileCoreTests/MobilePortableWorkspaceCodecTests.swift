import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class MobilePortableWorkspaceCodecTests: XCTestCase {
    private typealias Codec = MobilePortableWorkspaceCodec
    private let workspace = WorkspaceID(rawValue: UUID(uuidString: "83699047-edf8-580d-948d-9c37acc35cb6")!)
    private let epoch: Int64 = 11_644_473_600_000_000

    // Literal source-contract fixture: not output from the Swift encoder.
    private var desktopFile: Data {
        Data("""
        {"format":"ahoi-workspaces","version":1,
         "workspaces":[{"id":"83699047-edf8-580d-948d-9c37acc35cb6","name":"Inbox",
                        "icon":"","sort_key":"0","archive_policy":0}],
         "nodes":[{"id":"40000000-0000-4000-8000-000000000001",
                   "workspace_id":"83699047-edf8-580d-948d-9c37acc35cb6","kind":"page",
                   "title":"Example Domain","icon":"","sort_key":"A","is_temporary":true,
                   "target":{"kind":"web","url":"https://example.com/"}}],
         "splits":[],"archives":[]}
        """.utf8)
    }

    private func page(_ id: TreeNodeID = TreeNodeID(), parent: TreeNodeID? = nil) throws -> Codec.Node {
        try Codec.Node(id: id, workspaceID: workspace, parentID: parent,
                       kind: .savedPage, title: "Page", icon: "", sortKey: "A",
                       target: SharedTabTarget(kind: .web, url: "https://example.com/"))
    }

    private func split(_ ids: [TreeNodeID]) -> SharedSplitMetadata {
        SharedSplitMetadata(id: UUID(), workspaceID: workspace,
                            topology: SharedSplitTopology(memberIDs: ids, axis: .vertical, arrangement: .linear),
                            ratios: SharedSplitRatios(primary: 400_000, secondary: 600_000))
    }

    private func archive(_ ids: [TreeNodeID]) throws -> Codec.Archive {
        let pages = try ids.map { id in
            try SharedArchivePageSnapshot(treeNodeID: id, parentID: nil, sortKey: "B",
                                          title: "Archived", target: SharedTabTarget(kind: .web, url: "https://example.org/"),
                                          homeTarget: nil)
        }
        let snapshot = SharedArchiveSnapshot(workspaceID: workspace, pages: pages,
                                              split: ids.count == 1 ? nil : split(ids))
        return try Codec.Archive(id: snapshot.archiveID(), snapshot: snapshot, reason: .manual,
                                 archivedAtWindowsMicroseconds: epoch + 123_456)
    }

    private func bundle() throws -> Codec.Bundle {
        var value = try Codec.decode(desktopFile)
        let folder = Codec.Node(id: TreeNodeID(), workspaceID: workspace, kind: .folder,
                                title: "Folder", icon: "folder", sortKey: "@", accentARGB: 0xff123456)
        var a = try page(parent: folder.id), b = try page(parent: folder.id)
        a.homeTarget = try SharedTabTarget(kind: .web, url: "https://example.net/")
        b.isTemporary = true
        b.target = try SharedTabTarget(kind: .newTab, url: "")
        value.nodes = [folder, a, b]
        value.splits = [split([a.id, b.id])]
        value.archives = [try archive([TreeNodeID()]), try archive([TreeNodeID(), TreeNodeID()])]
        return value
    }

    private func object(_ data: Data) throws -> [String: Any] {
        try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
    }

    private func encoded(_ object: [String: Any]) throws -> Data {
        try JSONSerialization.data(withJSONObject: object, options: [.sortedKeys])
    }

    func testReadsDesktopFileWithoutInventingOptionalFieldsOrSyncMetadata() throws {
        let value = try Codec.decode(desktopFile)
        XCTAssertEqual(value.workspaces.first?.id, workspace)
        XCTAssertEqual(value.workspaces.first?.archivePolicy, .never)
        XCTAssertNil(value.workspaces.first?.accentARGB)
        XCTAssertNil(value.nodes.first?.parentID)
        XCTAssertNil(value.nodes.first?.homeTarget)
        XCTAssertEqual(value.nodes.first?.isTemporary, true)
        XCTAssertEqual(value.nodes.first?.target?.url, "https://example.com/")
        XCTAssertEqual(value.pageCount, 1)
        XCTAssertEqual(value.folderCount, 0)
        let root = try object(Codec.encode(value))
        XCTAssertEqual(Set(root.keys), ["format", "version", "workspaces", "nodes", "splits", "archives"])
        let node = try XCTUnwrap((root["nodes"] as? [[String: Any]])?.first)
        XCTAssertNil(node["home_target"])
        XCTAssertNil(node["parent_id"])
        XCTAssertNil(node["version_model"])
    }

    func testRoundTripPreservesSplitArchiveHomeIdentityAndWindowsTimestamp() throws {
        let value = try bundle()
        let bytes = try Codec.encode(value)
        XCTAssertEqual(try Codec.decode(bytes), value)
        XCTAssertEqual(try Codec.encode(Codec.decode(bytes)), bytes)
        let root = try object(bytes)
        let nodes = try XCTUnwrap(root["nodes"] as? [[String: Any]])
        XCTAssertEqual(nodes[0]["accent_argb"] as? String, "ff123456")
        let archives = try XCTUnwrap(root["archives"] as? [[String: Any]])
        XCTAssertEqual(archives[0]["archived_at_us"] as? String, String(epoch + 123_456))
        let pages = try XCTUnwrap(archives[0]["pages"] as? [[String: Any]])
        XCTAssertNil(pages[0]["workspace_id"])
        XCTAssertNil(pages[0]["tree_node_id"])
        XCTAssertNotNil(pages[0]["id"])
        XCTAssertNil(archives[0]["restored"])
        XCTAssertNil(archives[0]["field_versions"])
    }

    func testSecretAndUnknownFieldsAreRejectedAtEveryLevel() throws {
        let root = try object(Codec.encode(bundle()))
        for key in ["cookies", "key", "sync_engine_state", "is_incognito", "model_version"] {
            var invalid = root; invalid[key] = "must-not-leave-device"
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
        for collection in ["workspaces", "nodes", "splits", "archives"] {
            var invalid = root
            var rows = try XCTUnwrap(invalid[collection] as? [[String: Any]])
            rows[0]["permission"] = "secret"
            invalid[collection] = rows
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
        var invalid = root
        var nodes = try XCTUnwrap(root["nodes"] as? [[String: Any]])
        nodes[1]["target"] = ["kind": "web", "url": "https://example.com/", "password": "secret"]
        invalid["nodes"] = nodes
        XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        invalid = root
        var archives = try XCTUnwrap(root["archives"] as? [[String: Any]])
        var archivedPages = try XCTUnwrap(archives[0]["pages"] as? [[String: Any]])
        archivedPages[0]["session"] = "secret"
        archives[0]["pages"] = archivedPages
        invalid["archives"] = archives
        XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
    }

    func testTargetsRejectCredentialsLocalCodeAndUnsafeHomeWithoutRewriting() throws {
        let root = try object(desktopFile)
        for url in ["https://user:secret@example.com/", "file:///private/secret",
                    "javascript:alert(1)", "data:text/plain,secret", "/relative", "https://example.com/a b"] {
            var invalid = root
            var nodes = try XCTUnwrap(root["nodes"] as? [[String: Any]])
            nodes[0]["target"] = ["kind": "web", "url": url]
            invalid["nodes"] = nodes
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)), url)
        }
        var value = try Codec.decode(desktopFile)
        value.nodes[0].target = try SharedTabTarget(kind: .localOnly, url: "", localScheme: .file)
        XCTAssertThrowsError(try Codec.encode(value))
        value = try Codec.decode(desktopFile)
        value.nodes[0].homeTarget = try SharedTabTarget(kind: .newTab, url: "")
        XCTAssertThrowsError(try Codec.encode(value))
        value.nodes[0].homeTarget = nil
        value.nodes[0].target = try SharedTabTarget(kind: .newTab, url: "")
        value.nodes[0].isTemporary = false
        XCTAssertThrowsError(try Codec.encode(value))
    }

    func testBooleanNumbersVersionsAndMalformedOptionalFieldsFailClosed() throws {
        let root = try object(desktopFile)
        let versions: [Any] = [true, 2, "1", 1.5]
        for version in versions {
            var invalid = root; invalid["version"] = version
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
        let optionals: [Any] = [NSNull(), "ignored-by-some-native-paths", ["kind": "new-tab"]]
        for optional in optionals {
            var invalid = root
            var nodes = try XCTUnwrap(root["nodes"] as? [[String: Any]])
            nodes[0]["home_target"] = optional
            invalid["nodes"] = nodes
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
        var invalid = root
        var nodes = try XCTUnwrap(root["nodes"] as? [[String: Any]])
        nodes[0]["is_temporary"] = 1
        invalid["nodes"] = nodes
        XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        nodes[0]["is_temporary"] = true
        nodes[0]["parent_id"] = NSNull()
        invalid["nodes"] = nodes
        XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
    }

    func testIdentityAndGraphErrorsCannotBecomeAValidExport() throws {
        let original = try bundle()
        var value = original
        value.workspaces.append(value.workspaces[0])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.nodes.append(value.nodes[1])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.nodes[0].parentID = value.nodes[0].id
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.nodes[1].parentID = value.nodes[2].id // A page is not a folder.
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.nodes[1].workspaceID = WorkspaceID()
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.splits.append(value.splits[0])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.splits[0] = split([value.nodes[1].id, TreeNodeID()])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.splits[0] = split([value.nodes[1].id, value.nodes[1].id])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.archives.append(value.archives[0])
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.archives[0].id = UUID()
        XCTAssertThrowsError(try Codec.encode(value))
        value = original; value.archives[0] = try archive([value.nodes[1].id])
        XCTAssertThrowsError(try Codec.encode(value))

        let root = try object(desktopFile)
        let invalidIDs: [Any] = [workspace.rawValue.uuidString.uppercased(),
                                "00000000-0000-0000-0000-000000000000", 123]
        for id in invalidIDs {
            var invalid = root
            var workspaces = try XCTUnwrap(root["workspaces"] as? [[String: Any]])
            workspaces[0]["id"] = id
            invalid["workspaces"] = workspaces
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }

        value = original; value.splits = []; value.archives = []; value.nodes = []
        var parent: TreeNodeID?
        for _ in 0..<64 {
            let folder = Codec.Node(id: TreeNodeID(), workspaceID: workspace, parentID: parent,
                                    kind: .folder, title: "Folder", icon: "", sortKey: "A")
            value.nodes.append(folder); parent = folder.id
        }
        value.nodes.append(try page(parent: parent))
        XCTAssertNoThrow(try Codec.encode(value))
        let extra = Codec.Node(id: TreeNodeID(), workspaceID: workspace, parentID: parent,
                               kind: .folder, title: "Too deep", icon: "", sortKey: "A")
        value.nodes[value.nodes.count - 1].parentID = extra.id
        value.nodes.append(extra)
        XCTAssertThrowsError(try Codec.encode(value))
    }

    func testSplitRatiosArrangementAndArchiveMetadataUseTheExistingContract() throws {
        var value = try bundle()
        let old = value.splits[0]
        value.splits[0] = SharedSplitMetadata(id: old.id, workspaceID: old.workspaceID,
            topology: old.topology, ratios: SharedSplitRatios(primary: 1_000_001, secondary: 0))
        XCTAssertThrowsError(try Codec.encode(value))
        value.splits[0] = SharedSplitMetadata(id: old.id, workspaceID: old.workspaceID,
            topology: SharedSplitTopology(memberIDs: old.topology.memberIDs, axis: .horizontal, arrangement: .mainEnd),
            ratios: old.ratios)
        XCTAssertThrowsError(try Codec.encode(value))
        value.splits[0] = old
        value.archives[0].archivedAtWindowsMicroseconds = epoch
        XCTAssertThrowsError(try Codec.encode(value))
        value.archives[0].archivedAtWindowsMicroseconds = Int64.max
        XCTAssertNoThrow(try Codec.decode(Codec.encode(value))) // Lossless Int64 string, not a floating Date.
    }

    func testFileAndCollectionBoundsAreEnforcedBeforeProjection() throws {
        XCTAssertThrowsError(try Codec.decode(Data()))
        XCTAssertThrowsError(try Codec.decode(Data(repeating: 32, count: Codec.maximumBytes + 1)))
        let root = try object(desktopFile)
        for (key, count) in [("workspaces", 129), ("nodes", 10_001), ("splits", 2_501), ("archives", 10_001)] {
            var invalid = root; invalid[key] = Array(repeating: [String: Any](), count: count)
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
        for missing in ["workspaces", "nodes", "splits", "archives"] {
            var invalid = root; invalid.removeValue(forKey: missing)
            XCTAssertThrowsError(try Codec.decode(encoded(invalid)))
        }
    }

    func testStringBudgetAndUTF16LimitsMatchDesktopAccounting() throws {
        var value = try Codec.decode(desktopFile)
        value.workspaces[0].icon = String(repeating: "🌊", count: 128)
        XCTAssertNoThrow(try Codec.encode(value))
        value.workspaces[0].icon += "🌊"
        XCTAssertThrowsError(try Codec.encode(value))
        value = try Codec.decode(desktopFile)
        value.nodes[0].sortKey = "has space"
        XCTAssertThrowsError(try Codec.encode(value))
        value.nodes[0].sortKey = String(repeating: "A", count: 1_025)
        XCTAssertThrowsError(try Codec.encode(value))
        value = try Codec.decode(desktopFile)
        value.workspaces[0].name = String(repeating: "a", count: 65_537)
        XCTAssertThrowsError(try Codec.encode(value))
        value = try Codec.decode(desktopFile)
        value.nodes = try (0..<43).map { _ in
            var p = try page(); p.title = String(repeating: "a", count: 65_536); return p
        }
        // ~2.8 MiB actual labels exceed native's 8 MiB UTF-16*3 input budget.
        XCTAssertThrowsError(try Codec.encode(value))
    }

    func testCompleteWorkspaceSelectionRetainsDependenciesAndDoesNotMutateInput() throws {
        var value = try bundle()
        let other = WorkspaceID()
        value.workspaces.append(Codec.Workspace(id: other, name: "Other", icon: "", sortKey: "Z"))
        let before = try Codec.encode(value)
        let selection = try Codec.select([workspace], from: value)
        XCTAssertEqual(selection.workspaces.map(\.id), [workspace])
        XCTAssertEqual(selection.nodes, value.nodes)
        XCTAssertEqual(selection.archives, value.archives)
        XCTAssertEqual(selection.splits, value.splits)
        let emptyOther = try Codec.select([other], from: value)
        XCTAssertEqual(emptyOther.nodes, [])
        XCTAssertEqual(emptyOther.archives, [])
        XCTAssertEqual(try Codec.encode(value), before)
        XCTAssertThrowsError(try Codec.select([], from: value))
        XCTAssertThrowsError(try Codec.select([workspace, workspace], from: value))
        XCTAssertThrowsError(try Codec.select([WorkspaceID()], from: value))
    }

    // Uses only the pre-correction 0403c40d API, so this exact method is also
    // the failing baseline reproducer: Encode previously returned file bytes.
    func testBareRootCannotBeWrittenAsACompatiblePortableFile() throws {
        var value = try Codec.decode(desktopFile)
        let root = try SharedTabTarget(kind: .web, url: "https://example.test")
        value.nodes[0].target = root
        XCTAssertEqual(root.url, "https://example.test") // Existing SharedTabTarget accepts it.
        XCTAssertThrowsError(try Codec.encode(value))
    }

    func testRootPreparationIsExplicitAndPreservesEveryOtherURLByte() throws {
        let cases = [
            ("https://example.test", "https://example.test/"),
            ("https://example.test?x=%2F#part", "https://example.test/?x=%2F#part"),
            ("https://example.test#part", "https://example.test/#part"),
            ("http://example.test:8080?x=/keep//slashes", "http://example.test:8080/?x=/keep//slashes"),
            ("https://example.test/a%2Fb?x=%2F#part", "https://example.test/a%2Fb?x=%2F#part"),
        ]
        for (input, expected) in cases {
            let original = try SharedTabTarget(kind: .web, url: input)
            let preparation = try Codec.prepareRootTargetForExport(original)
            XCTAssertEqual(preparation.original, original)
            XCTAssertEqual(preparation.preparedTarget.url, expected)
            XCTAssertEqual(preparation.addsRootSlash, input != expected)
            XCTAssertEqual(original.url, input)
            var value = try Codec.decode(desktopFile)
            value.nodes[0].target = preparation.preparedTarget // Explicit owner adoption.
            XCTAssertEqual(try Codec.decode(Codec.encode(value)).nodes[0].target?.url, expected)
        }
        XCTAssertThrowsError(try Codec.prepareRootTargetForExport(
            SharedTabTarget(kind: .localOnly, url: "", localScheme: .file)))
        let prefix = "https://example.test?x="
        let maximum = try SharedTabTarget(kind: .web, url: prefix + String(repeating: "a", count: 131_072 - prefix.utf8.count))
        XCTAssertThrowsError(try Codec.prepareRootTargetForExport(maximum)) // Adding / must not exceed the target bound.
    }

    func testBareRootGateAlsoProtectsHomeArchiveAndIncomingFile() throws {
        let root = try SharedTabTarget(kind: .web, url: "https://example.test")
        let original = try bundle()
        var value = original
        value.nodes[1].homeTarget = root
        XCTAssertThrowsError(try Codec.encode(value)) { error in
            XCTAssertEqual(error as? Codec.Failure, .rootPathRequiresPreparation)
        }
        let before = original.archives[0].snapshot
        let oldPage = try XCTUnwrap(before.pages.first)
        for isHome in [false, true] {
            let page = SharedArchivePageSnapshot(
                treeNodeID: oldPage.treeNodeID, parentID: oldPage.parentID, sortKey: oldPage.sortKey,
                title: oldPage.title, target: isHome ? oldPage.target : root,
                homeTarget: isHome ? root : oldPage.homeTarget)
            value = original
            value.archives[0].snapshot = SharedArchiveSnapshot(workspaceID: before.workspaceID, pages: [page], split: nil)
            XCTAssertThrowsError(try Codec.encode(value)) { error in
                XCTAssertEqual(error as? Codec.Failure, .rootPathRequiresPreparation)
            }
        }
        let literal = try XCTUnwrap(String(data: desktopFile, encoding: .utf8))
            .replacingOccurrences(of: "https://example.com/", with: "https://example.test")
        XCTAssertThrowsError(try Codec.decode(Data(literal.utf8))) { error in
            XCTAssertEqual(error as? Codec.Failure, .rootPathRequiresPreparation)
        }
    }
}
