import CryptoKit
import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class UnifiedSyncWireContractTests: XCTestCase {
    private let codec = DesktopWirePayloadCodec()

    private struct Context {
        var devices: [DeviceID: Device] = [:]
        var workspaces: [WorkspaceID: Workspace] = [:]
        var pages: [TreeNodeID: TreeNode] = [:]
    }

    func testEveryEntityUsesTheSameGoldenBytes() throws {
        let (data, fixture) = try UnifiedSyncFixture.load()
        XCTAssertEqual(SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined(),
                       UnifiedSyncFixture.sha256)
        XCTAssertEqual(fixture.model_version, 3)
        XCTAssertEqual(fixture.records.count, 35)
        XCTAssertEqual(Set(fixture.records.map(\.entity_type)), Set(0...14))
        var context = Context()
        for sample in fixture.records {
            XCTAssertEqual(try reencode(sample, context: &context), sample.data, sample.name)
        }
    }

    /// V8 (#40): the shared vector of `sync_workspace_theme_unittest.cc`
    /// (kThemedPayload), the fixture Workspace with accent coral and a
    /// three-colour theme at 25 % grain, round-trips byte for byte.
    func testWorkspaceThemeMatchesTheDesktopBytes() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let plain = try XCTUnwrap(fixture.records.first {
            SyncDataClass(rawValue: $0.data_class) == .workspace
        })
        func sample(_ value: [String: Any]) throws -> UnifiedSyncFixture.Sample {
            UnifiedSyncFixture.Sample(
                name: "themed", entity_type: plain.entity_type, data_class: plain.data_class,
                payload: String(decoding: try UnifiedSyncFixture.canonical(value), as: UTF8.self)
            )
        }
        func decode(_ sample: UnifiedSyncFixture.Sample) throws -> Workspace {
            try codec.decodeWorkspace(try UnifiedSyncFixture.envelope(sample), plaintext: sample.data)
        }
        XCTAssertNil(try decode(plain).theme)
        XCTAssertEqual(try codec.encode(try decode(plain)), plain.data)

        var value = try UnifiedSyncFixture.object(plain.data)
        value["accent_argb"] = -1_543_334
        value["theme"] = ["grain": 25, "stops": [-1_543_334, -8_754_458, -14_702_674], "v": 1]
        let themed = try sample(value)
        XCTAssertTrue(themed.payload.contains(
            #""sort_key":"M","theme":{"grain":25,"stops":[-1543334,-8754458,-14702674],"v":1},"tombstone""#
        ))
        let workspace = try decode(themed)
        XCTAssertEqual(workspace.theme, SpaceTheme(stops: [0xFFE8_735A, 0xFF7A_6AE6, 0xFF1F_A7AE],
                                                   grainPercent: 25))
        XCTAssertEqual(try codec.encode(workspace), themed.data)

        // An older peer changed only the accent: it wins the first stop.
        value["accent_argb"] = -14_702_674
        XCTAssertEqual(try decode(try sample(value)).theme?.stops.first, 0xFF1F_A7AE)
        // A broken theme shows the accent; the record itself stays valid.
        value["theme"] = ["v": 1, "stops": [true]]
        let broken = try decode(try sample(value))
        XCTAssertNil(broken.theme)
        XCTAssertEqual(broken.accent, "#ff1fa7ae")
    }

    /// V8 (#40): the theme merges and is stamped with the accent group,
    /// exactly like `accent_argb`; there is no field group of its own.
    func testWorkspaceThemeMergesAndStampsWithTheAccentGroup() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let plain = try XCTUnwrap(fixture.records.first {
            SyncDataClass(rawValue: $0.data_class) == .workspace
        })
        func decode(_ value: [String: Any]) throws -> Workspace {
            let sample = UnifiedSyncFixture.Sample(
                name: "themed", entity_type: plain.entity_type, data_class: plain.data_class,
                payload: String(decoding: try UnifiedSyncFixture.canonical(value), as: UTF8.self)
            )
            return try codec.decodeWorkspace(try UnifiedSyncFixture.envelope(sample), plaintext: sample.data)
        }
        var value = try UnifiedSyncFixture.object(plain.data)
        value["accent_argb"] = -1_543_334
        value["theme"] = ["grain": 25, "stops": [-1_543_334, -8_754_458, -14_702_674], "v": 1]
        let local = try decode(value)

        // An older peer renames the Space and re-uploads the accent group
        // without the theme, under the unchanged accent stamp: no conflict,
        // the theme stays and the rename arrives, in either merge order.
        var older = value
        older.removeValue(forKey: "theme")
        older["name"] = "Renamed by an older peer"
        let renameTime = "11644473603500000"
        var olderFields = try XCTUnwrap(older["field_versions"] as? [String: Any])
        for field in ["name", "modified_at"] {
            var clock = try XCTUnwrap(olderFields[field] as? [String: Any])
            clock["physical"] = renameTime
            olderFields[field] = clock
        }
        older["field_versions"] = olderFields
        older["modified_at"] = renameTime
        older["version_physical"] = renameTime
        let renamed = try decode(older)
        let forward = try CompanionFieldMerge.merge(local, renamed)
        let backward = try CompanionFieldMerge.merge(renamed, local)
        for result in [forward, backward] {
            XCTAssertEqual(result.name, "Renamed by an older peer")
            XCTAssertEqual(result.storedTheme, local.storedTheme)
        }
        XCTAssertEqual(forward.version, backward.version)

        // A plain re-upload without the theme republishes it, newer stamp.
        var dropped = local
        dropped.theme = nil
        let republished = try CompanionFieldMerge.merge(local, dropped)
        XCTAssertEqual(republished.storedTheme, local.storedTheme)
        XCTAssertGreaterThan(republished.version.modifiedAt, local.version.modifiedAt)
        // A different accent under the same stamp stays a real conflict.
        older["accent_argb"] = -14_702_674
        XCTAssertThrowsError(try CompanionFieldMerge.merge(local, try decode(older)))

        // A later accent-group edit elsewhere brings its theme along.
        let later = "11644473604000000"
        var fields = try XCTUnwrap(value["field_versions"] as? [String: Any])
        for field in ["accent_argb", "modified_at"] {
            var clock = try XCTUnwrap(fields[field] as? [String: Any])
            clock["physical"] = later
            fields[field] = clock
        }
        value["field_versions"] = fields
        value["modified_at"] = later
        value["version_physical"] = later
        value["theme"] = ["grain": 60, "stops": [-1_543_334, -14_702_674], "v": 1]
        let remote = try decode(value)
        let merged = try CompanionFieldMerge.merge(local, remote)
        XCTAssertEqual(merged.theme, SpaceTheme(stops: [0xFFE8_735A, 0xFF1F_A7AE], grainPercent: 60))
        XCTAssertEqual(try CompanionFieldMerge.merge(remote, local).theme, merged.theme)

        // Changing only the theme locally stamps the accent group, nothing else.
        var edited = local
        edited.theme = SpaceTheme(stops: [0xFFE8_735A, 0xFF7A_6AE6], grainPercent: 10)
        let device = local.version.modifiedBy
        let clock = HybridLogicalClock(physicalMilliseconds: 1_763_300_000_000, logicalCounter: 0,
                                       nodeID: device)
        edited.version = SyncVersion(modifiedAt: clock, modifiedBy: device)
        let stamped = CompanionFieldMerge.stampLocal(previous: local, candidate: edited)
        XCTAssertEqual(stamped.version.fieldVersions["accent_argb"], clock)
        // Removing the theme the same way wins over the themed record.
        var removed = edited
        removed.theme = nil
        let removal = CompanionFieldMerge.stampLocal(previous: local, candidate: removed)
        XCTAssertNil(try CompanionFieldMerge.merge(local, removal).storedTheme)
        XCTAssertEqual(stamped.version.fieldVersions["name"], local.version.fieldVersions["name"])
        XCTAssertEqual(stamped.version.fieldVersions["icon"], local.version.fieldVersions["icon"])
    }

    func testEveryEntityRejectsOldAndUnknownVersions() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        var context = Context()
        for sample in fixture.records {
            _ = try reencode(sample, context: &context)
            for version in [0, 1, 2, 4] {
                var value = try UnifiedSyncFixture.object(sample.data)
                value["model_version"] = version
                value["version_model"] = version
                let invalid = UnifiedSyncFixture.Sample(name: sample.name, entity_type: sample.entity_type,
                                                         data_class: sample.data_class,
                                                         payload: String(decoding: try UnifiedSyncFixture.canonical(value),
                                                                         as: UTF8.self))
                XCTAssertThrowsError(try reencode(invalid, context: &context), "\(sample.name):\(version)")
            }
        }
    }

    func testMissingIncomingFieldClockIsNotAuthoredFromTheTopClock() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        var context = Context()
        for sample in fixture.records {
            _ = try reencode(sample, context: &context)
            var value = try UnifiedSyncFixture.object(sample.data)
            var fields = try XCTUnwrap(value["field_versions"] as? [String: Any])
            let key = try XCTUnwrap(fields.keys.sorted().first)
            fields.removeValue(forKey: key)
            value["field_versions"] = fields
            let invalid = UnifiedSyncFixture.Sample(name: sample.name, entity_type: sample.entity_type,
                                                     data_class: sample.data_class,
                                                     payload: String(decoding: try UnifiedSyncFixture.canonical(value),
                                                                     as: UTF8.self))
            XCTAssertThrowsError(try reencode(invalid, context: &context), sample.name)
        }
    }

    func testCreationAndSaveProvenanceSurviveNewerEditsAndRestart() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let sample = try XCTUnwrap(fixture.records.first { $0.name == "tree_saved_web" })
        let original = try codec.decodeTreeNode(UnifiedSyncFixture.envelope(sample), plaintext: sample.data)
        let creator = try XCTUnwrap(original.version.fieldVersions["created_at"])
        let saved = try XCTUnwrap(original.version.fieldVersions["is_temporary"])
        XCTAssertNotEqual(creator.nodeID, saved.nodeID)
        XCTAssertEqual(original.createdAt.physicalMilliseconds, 1_000)
        XCTAssertEqual(creator.submillisecondMicroseconds, 123)
        var edited = original
        edited.title = "An explicit later edit"
        let later = try original.version.modifiedAt.ticking(at: 5_000)
        edited.version = SyncVersion(modifiedAt: later, modifiedBy: later.nodeID)
        edited = CompanionFieldMerge.stampLocal(previous: original, candidate: edited)
        let forward = try CompanionFieldMerge.merge(original, edited)
        let backward = try CompanionFieldMerge.merge(edited, original)
        XCTAssertEqual(forward, backward)
        XCTAssertEqual(forward.version.schemaVersion, 3)
        XCTAssertEqual(forward.createdAt.physicalMilliseconds, 1_000)
        XCTAssertEqual(forward.creationProvenanceClock, creator)
        XCTAssertEqual(forward.version.fieldVersions["is_temporary"], saved)
        let restarted = try JSONDecoder().decode(TreeNode.self, from: JSONEncoder().encode(forward))
        XCTAssertEqual(restarted.creationProvenanceClock, creator)
        XCTAssertEqual(restarted.homeTarget, original.homeTarget)
        XCTAssertEqual(try codec.encode(restarted), try codec.encode(forward))
    }

    func testOtherDeviceKindRemainsMetadataNotARejectedClient() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let sample = try XCTUnwrap(fixture.records.first { $0.name == "device_mac" })
        var value = try UnifiedSyncFixture.object(sample.data)
        value["device_type"] = 3
        let device = try codec.decodeDevice(UnifiedSyncFixture.envelope(sample),
                                             plaintext: UnifiedSyncFixture.canonical(value))
        XCTAssertEqual(device.kind, .other)
        XCTAssertEqual(try codec.encode(device), try UnifiedSyncFixture.canonical(value))
    }

    private func reencode(_ sample: UnifiedSyncFixture.Sample, context: inout Context) throws -> Data {
        let record = try UnifiedSyncFixture.envelope(sample)
        let bytes = sample.data
        switch record.dataClass {
        case .device:
            let value = try codec.decodeDevice(record, plaintext: bytes)
            context.devices[value.id] = value
            return try codec.encode(value)
        case .workspace:
            let value = try codec.decodeWorkspace(record, plaintext: bytes)
            context.workspaces[value.id] = value
            return try codec.encode(value)
        case .treeNode:
            let value = try codec.decodeTreeNode(record, plaintext: bytes)
            context.pages[value.id] = value
            return try codec.encode(value)
        case .deviceTab:
            let value = try codec.decodeRemoteTab(record, plaintext: bytes,
                                                   devices: context.devices, workspaces: context.workspaces)
            try codec.validatePresenceTarget(value, pages: context.pages)
            return try codec.encode(value)
        case .deviceSession:
            return try codec.encode(codec.decodeSession(record, plaintext: bytes, devices: context.devices))
        case .historyVisit:
            return try codec.encode(codec.decodeHistory(record, plaintext: bytes))
        case .remoteCommand:
            // Shape/serialization only; the synthetic fixture signature never
            // passes an execution authorization path in this test.
            return try codec.encode(codec.decodeRemoteCommand(record, plaintext: bytes))
        case .appearance:
            return try codec.encode(codec.decodeAppearance(record, plaintext: bytes))
        case .permittedSetting:
            let value = try codec.decodePermittedSetting(record, plaintext: bytes)
            if sample.name.hasPrefix("extension_setup_") {
                let setup = try XCTUnwrap(CompanionExtensionSetup.decode(value))
                XCTAssertEqual(try setup.record(version: value.version), value)
            }
            if sample.name.hasPrefix("extension_storage_") {
                let setting = try XCTUnwrap(CompanionExtensionStorage.decode(value))
                XCTAssertEqual(try setting.record(version: value.version), value)
            }
            return try codec.encode(value)
        case .extensionInventory:
            return try codec.encode(codec.decodeExtensionInventory(record, plaintext: bytes))
        case .developerAsset:
            return try codec.encode(codec.decodeDeveloperAsset(record, plaintext: bytes))
        case .bookmark:
            return try codec.encode(codec.decodeBookmark(record, plaintext: bytes))
        case .deviceCapability:
            return try codec.encode(codec.decodeCapability(record, plaintext: bytes, knownDevices: context.devices))
        case .splitGroup:
            return try codec.encode(codec.decodeSplitGroup(record,plaintext:bytes))
        case .tabArchiveEntry:
            return try codec.encode(codec.decodeArchiveEntry(record,plaintext:bytes))
        default:
            throw CompanionSyncBridgeError.unsupportedDataClass(record.dataClass)
        }
    }
}
