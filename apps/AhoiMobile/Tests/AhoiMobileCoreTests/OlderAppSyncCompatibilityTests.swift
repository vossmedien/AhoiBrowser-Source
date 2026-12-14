import CloudKit
import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

/// Issue #73 (iOS-A): how a new sync value travels without locking out an
/// older iOS app, and why an older app must never write such a record back.
/// The rule these tests pin is "Compatibility with older apps" in docs/SYNC.md.
/// Codec probes only: no device, no CloudKit container, no real sync data.
final class OlderAppSyncCompatibilityTests: XCTestCase {
    private let codec = DesktopWirePayloadCodec()
    /// A hypothetical additive value inside the existing `accent_argb` field
    /// group (the shape #40 would need). It is not a contract field.
    private static let additiveKey = "accent_secondary_argb"
    private static let additiveValue = -16_776_961
    private static let accentValue = -16_744_448

    // MARK: Additive value in an existing field group (AK 2 and 3)

    func testBuild10ShowsWorkspaceWithAdditiveValueButLosesItOnWriteBack() throws {
        let plaintext = try workspacePayload(build10Shape: true, additive: true)

        // AK 2: the frozen 0.1 (10) codec accepts the record; the Workspace appears.
        let shown = try TestFlightBuild10WorkspaceCodec.decode(plaintext)
        XCTAssertEqual(shown.name, "Fixture workspace")
        XCTAssertEqual(shown.accentARGB, Self.accentValue)

        // AK 3: its write-back keeps every known value but drops the additive
        // one under the unchanged `accent_argb` group clock.
        let incoming = try UnifiedSyncFixture.object(plaintext)
        let written = try UnifiedSyncFixture.object(TestFlightBuild10WorkspaceCodec.encode(shown))
        XCTAssertNil(written[Self.additiveKey], "0.1 (10) cannot preserve an unknown value")
        XCTAssertEqual(written["accent_argb"] as? Int, Self.accentValue)
        XCTAssertEqual(written["version_physical"] as? String, incoming["version_physical"] as? String)
        XCTAssertEqual(try fieldClock(written, "accent_argb"), try fieldClock(incoming, "accent_argb"))
    }

    func testBuild10AndCurrentFormat3WorkspacesAlreadyLockEachOtherOut() throws {
        // `archive_policy` was added as a new field group after 0.1 (10).
        let current = try workspacePayload(build10Shape: false, additive: false)
        XCTAssertThrowsError(try TestFlightBuild10WorkspaceCodec.decode(current)) {
            XCTAssertEqual($0 as? TestFlightBuild10WorkspaceCodec.Failure, .malformedPayload)
        }
        // The reverse direction: a Workspace written by 0.1 (10) has no
        // `archive_policy` clock, so today's reader rejects its field map.
        let build10 = try workspacePayload(build10Shape: true, additive: false)
        XCTAssertThrowsError(try decodeWorkspace(build10)) {
            XCTAssertEqual($0 as? SharedTabWirePreparationError, .invalidFieldMap)
        }
    }

    func testCurrentCodecShowsWorkspaceWithAdditiveValueButDropsItWhenReencoding() throws {
        let plaintext = try workspacePayload(build10Shape: false, additive: true)
        let shown = try decodeWorkspace(plaintext)
        XCTAssertEqual(shown.name, "Fixture workspace")
        XCTAssertEqual(shown.accent, "#ff008000")

        let incoming = try UnifiedSyncFixture.object(plaintext)
        let reencoded = try UnifiedSyncFixture.object(codec.encode(shown))
        XCTAssertNil(reencoded[Self.additiveKey])
        XCTAssertEqual(reencoded["version_physical"] as? String, incoming["version_physical"] as? String)
        XCTAssertEqual(try fieldClock(reencoded, "accent_argb"), try fieldClock(incoming, "accent_argb"))
    }

    // MARK: New field group (AK 5)

    func testNewFieldGroupIsRejectedAndTheErrorNamesTheFieldMap() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let names = [
            "workspace", "device_mac", "tree_folder", "history_visit", "appearance_custom_accent",
            "permitted_setting_glass_enabled", "bookmark_folder", "split_2_panes",
            "archive_single_page",
        ]
        for name in names {
            let base = try XCTUnwrap(fixture.records.first { $0.name == name }, name)
            XCTAssertNoThrow(try decode(base), name)
            var value = try UnifiedSyncFixture.object(base.data)
            var fields = try XCTUnwrap(value["field_versions"] as? [String: Any])
            fields["future_group"] = fields["tombstone"]
            value["field_versions"] = fields
            XCTAssertThrowsError(try decode(sample(base, value)), name) {
                if name == "bookmark_folder" {
                    // The bookmark decoder checks its field map before the
                    // shared helper and reports it as a malformed payload.
                    XCTAssertEqual($0 as? DesktopWirePayloadCodecError, .malformedPayload, name)
                } else {
                    XCTAssertEqual($0 as? SharedTabWirePreparationError, .invalidFieldMap, name)
                }
            }
        }
        // The same holds when the new group also carries its payload value.
        var workspace = try UnifiedSyncFixture.object(
            workspacePayload(build10Shape: false, additive: true))
        var fields = try XCTUnwrap(workspace["field_versions"] as? [String: Any])
        fields[Self.additiveKey] = fields["accent_argb"]
        workspace["field_versions"] = fields
        XCTAssertThrowsError(try decodeWorkspace(UnifiedSyncFixture.canonical(workspace))) {
            XCTAssertEqual($0 as? SharedTabWirePreparationError, .invalidFieldMap)
        }
    }

    // MARK: Data classes 13 and 14 (AK 6)

    func testSplitGroupAndArchiveEntryRejectAnyAdditionalPayloadValue() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let split = try XCTUnwrap(fixture.records.first { $0.name == "split_2_panes" })
        let archive = try XCTUnwrap(fixture.records.first { $0.name == "archive_split_restored" })
        XCTAssertNoThrow(try decode(split))
        XCTAssertNoThrow(try decode(archive))

        var mutations: [(String, UnifiedSyncFixture.Sample)] = []
        var value = try UnifiedSyncFixture.object(split.data)
        value["pane_colors"] = [Self.accentValue, Self.additiveValue]
        mutations.append(("split top level", try sample(split, value)))
        value = try UnifiedSyncFixture.object(split.data)
        var topology = try XCTUnwrap(value["topology"] as? [String: Any])
        topology["focused_index"] = 0
        value["topology"] = topology
        mutations.append(("split topology", try sample(split, value)))
        value = try UnifiedSyncFixture.object(archive.data)
        value["pinned"] = true
        mutations.append(("archive top level", try sample(archive, value)))
        value = try UnifiedSyncFixture.object(archive.data)
        var snapshot = try XCTUnwrap(value["snapshot"] as? [String: Any])
        var pages = try XCTUnwrap(snapshot["pages"] as? [[String: Any]])
        pages[0]["favicon_url"] = "https://example.com/favicon.ico"
        snapshot["pages"] = pages
        value["snapshot"] = snapshot
        mutations.append(("archive page", try sample(archive, value)))

        for (name, mutated) in mutations {
            XCTAssertThrowsError(try decode(mutated), name) {
                XCTAssertEqual($0 as? DesktopWirePayloadCodecError, .malformedPayload, name)
            }
        }
    }

    /// For #35: a new automatic-archive policy value is a changed meaning of
    /// an existing value; today's reader rejects the whole Workspace.
    func testUnknownArchivePolicyValueRejectsTheWholeWorkspace() throws {
        var value = try UnifiedSyncFixture.object(
            workspacePayload(build10Shape: false, additive: false))
        value["archive_policy"] = 5
        XCTAssertThrowsError(try decodeWorkspace(UnifiedSyncFixture.canonical(value))) {
            XCTAssertEqual($0 as? DesktopWirePayloadCodecError, .malformedPayload)
        }
    }

    // MARK: New data class, setting ID and capability (AK 4)

    func testUnknownDataClassFailsCloudKitDecodeWhileItsKnownNeighbourDecodes() throws {
        let cloudKit = AppleCloudKitRecordCodec()
        let zone = CKRecordZone.ID(zoneName: "OlderAppCompat", ownerName: CKCurrentUserDefaultName)
        let known = try sealedWorkspace(additive: false).record
        let unknown = try cloudKit.encode(
            sealedWorkspace(additive: false, id: UUID()).record, zoneID: zone)
        unknown["dataClass"] = "workspaceLink" as NSString

        // CloudKitSyncProvider.applyFetched quarantines exactly this failure
        // ("invalid_or_denied_cloudkit_record") and continues the page.
        XCTAssertThrowsError(try cloudKit.decode(unknown)) {
            XCTAssertEqual($0 as? AppleCloudKitRecordCodecError, .invalidField("dataClass"))
        }
        XCTAssertEqual(try cloudKit.decode(cloudKit.encode(known, zoneID: zone)), known)
    }

    func testUnknownCapabilityFeatureIsReadNotRejected() throws {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let deviceSample = try XCTUnwrap(fixture.records.first { $0.name == "device_mac" })
        let device = try codec.decodeDevice(
            UnifiedSyncFixture.envelope(deviceSample), plaintext: deviceSample.data)
        let base = try XCTUnwrap(fixture.records.first { $0.name == "device_capability_mac" })
        var value = try UnifiedSyncFixture.object(base.data)
        value["features"] = ["accent-gradient-v1", "shared-normal-tabs-v3"]
        let announced = try sample(base, value)
        let decoded = try codec.decodeCapability(
            UnifiedSyncFixture.envelope(announced), plaintext: announced.data,
            knownDevices: [device.id: device])
        XCTAssertEqual(decoded.features, ["accent-gradient-v1", "shared-normal-tabs-v3"])
    }

#if DEBUG
    func testUnknownSettingIsIgnoredWithoutQuarantineAndKnownWorkspaceIsKept() async throws {
        let peer = try makePeer()
        defer { try? FileManager.default.removeItem(at: peer.directory) }
        let workspace = try sealedWorkspace(additive: false, sealer: peer.sealer)
        let settingID = UUID()
        let setting = try CompanionPayloadCodec(sealer: peer.sealer).makeRecord(
            recordID: settingID, entityID: settingID, dataClass: .permittedSetting,
            version: workspace.version, plaintext: try futureSettingPayload(id: settingID))

        try await deliver([setting, workspace.record], to: peer)

        let snapshot = try await peer.repository.currentSnapshot()
        XCTAssertEqual(snapshot.visibleWorkspaces.map(\.name), ["Fixture workspace"])
        let quarantined = await peer.quarantine.allQuarantined()
        XCTAssertTrue(quarantined.isEmpty)
        let retainedSetting = try await peer.records.record(for: settingID)
        XCTAssertEqual(retainedSetting, setting, "an ignored setting is kept, not deleted")
    }

    /// Why the rule forbids the state: without any user action, a current
    /// app re-seeds the record it cannot fully encode at the same clock.
    func testCurrentAppSeedsLossyWriteBackAtTheSameClockWithoutUserAction() async throws {
        let peer = try makePeer()
        defer { try? FileManager.default.removeItem(at: peer.directory) }
        let incoming = try sealedWorkspace(additive: true, sealer: peer.sealer)
        try await deliver([incoming.record], to: peer)
        let snapshot = try await peer.repository.currentSnapshot()
        XCTAssertEqual(snapshot.visibleWorkspaces.map(\.name), ["Fixture workspace"])

        try await peer.bridge.enqueueLocalSnapshot()

        let stored = try await peer.records.record(for: incoming.record.recordID)
        let seeded = try XCTUnwrap(stored)
        XCTAssertEqual(seeded.modifiedAt, incoming.record.modifiedAt)
        XCTAssertEqual(seeded.originatingDevice, incoming.record.originatingDevice)
        let plaintext = try UnifiedSyncFixture.object(
            CompanionPayloadCodec(sealer: peer.sealer).openData(seeded))
        XCTAssertNil(plaintext[Self.additiveKey], "same clock, value dropped")
        XCTAssertEqual(plaintext["accent_argb"] as? Int, Self.accentValue)
    }
#endif

    // MARK: Helpers

    private func workspacePayload(build10Shape: Bool, additive: Bool) throws -> Data {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let base = try XCTUnwrap(fixture.records.first { $0.name == "workspace" })
        var value = try UnifiedSyncFixture.object(base.data)
        value["accent_argb"] = Self.accentValue
        if additive { value[Self.additiveKey] = Self.additiveValue }
        if build10Shape {
            var fields = try XCTUnwrap(value["field_versions"] as? [String: Any])
            fields.removeValue(forKey: "archive_policy")
            value["field_versions"] = fields
            value.removeValue(forKey: "archive_policy")
        }
        return try UnifiedSyncFixture.canonical(value)
    }

    private func decodeWorkspace(_ plaintext: Data) throws -> Workspace {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let base = try XCTUnwrap(fixture.records.first { $0.name == "workspace" })
        let record = try UnifiedSyncFixture.envelope(base)
        return try codec.decodeWorkspace(record, plaintext: plaintext)
    }

    private func sealedWorkspace(
        additive: Bool, id: UUID? = nil, sealer: (any CompanionPayloadSealer)? = nil
    ) throws -> (record: SyncRecord, version: SyncVersion) {
        let plaintext = try workspacePayload(build10Shape: false, additive: additive)
        let value = try decodeWorkspace(plaintext)
        let record = try CompanionPayloadCodec(sealer: sealer ?? makeSealer()).makeRecord(
            recordID: id ?? value.id.rawValue, entityID: id ?? value.id.rawValue,
            dataClass: .workspace, version: value.version, plaintext: plaintext)
        return (record, value.version)
    }

    private func futureSettingPayload(id: UUID) throws -> Data {
        let (_, fixture) = try UnifiedSyncFixture.load()
        let base = try XCTUnwrap(
            fixture.records.first { $0.name == "permitted_setting_glass_enabled" })
        var value = try UnifiedSyncFixture.object(base.data)
        value["id"] = id.uuidString.lowercased()
        value["setting_id"] = "ahoi.routing.future_rule"
        return try UnifiedSyncFixture.canonical(value)
    }

    private func fieldClock(_ value: [String: Any], _ group: String) throws -> NSDictionary {
        let fields = try XCTUnwrap(value["field_versions"] as? [String: Any])
        return try XCTUnwrap(fields[group] as? NSDictionary, group)
    }

    private func sample(
        _ base: UnifiedSyncFixture.Sample, _ value: [String: Any]
    ) throws -> UnifiedSyncFixture.Sample {
        UnifiedSyncFixture.Sample(
            name: base.name, entity_type: base.entity_type, data_class: base.data_class,
            payload: String(decoding: try UnifiedSyncFixture.canonical(value), as: UTF8.self))
    }

    private func decode(_ sample: UnifiedSyncFixture.Sample) throws {
        let record = try UnifiedSyncFixture.envelope(sample)
        let bytes = sample.data
        switch record.dataClass {
        case .workspace: _ = try codec.decodeWorkspace(record, plaintext: bytes)
        case .device: _ = try codec.decodeDevice(record, plaintext: bytes)
        case .treeNode: _ = try codec.decodeTreeNode(record, plaintext: bytes)
        case .historyVisit: _ = try codec.decodeHistory(record, plaintext: bytes)
        case .appearance: _ = try codec.decodeAppearance(record, plaintext: bytes)
        case .permittedSetting: _ = try codec.decodePermittedSetting(record, plaintext: bytes)
        case .bookmark: _ = try codec.decodeBookmark(record, plaintext: bytes)
        case .splitGroup: _ = try codec.decodeSplitGroup(record, plaintext: bytes)
        case .tabArchiveEntry: _ = try codec.decodeArchiveEntry(record, plaintext: bytes)
        default: throw CompanionSyncBridgeError.unsupportedDataClass(record.dataClass)
        }
    }

    private func makeSealer() -> KeychainCompanionPayloadSealer {
        KeychainCompanionPayloadSealer(
            configuration: .init(service: "older-app-compat-test", account: "fixture", keyVersion: 1),
            keyLoader: { Data(repeating: 0x42, count: 32) })
    }

#if DEBUG
    private struct Peer {
        let directory: URL
        let repository: LocalFirstRepository
        let records: InMemorySyncRecordStore
        let quarantine: InMemorySyncQuarantineStore
        let sealer: KeychainCompanionPayloadSealer
        let bridge: CompanionSyncBridge
    }

    private func makePeer() throws -> Peer {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(
            "AhoiOlderAppCompat-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        let records = InMemorySyncRecordStore()
        let quarantine = InMemorySyncQuarantineStore()
        let transport = CompanionSyncVisibleTestTransport(
            recordStore: records, quarantineStore: quarantine)
        let repository = LocalFirstRepository(
            store: FileCompanionStore(fileURL: directory.appendingPathComponent("phone.json")),
            localDeviceID: DeviceID())
        let sealer = makeSealer()
        return Peer(
            directory: directory, repository: repository, records: records,
            quarantine: quarantine, sealer: sealer,
            bridge: CompanionSyncBridge(repository: repository, transport: transport, sealer: sealer))
    }

    /// Same delivery as the relay tests: retain the fetched envelopes, stage
    /// them in the inbox and run the production import.
    private func deliver(_ records: [SyncRecord], to peer: Peer) async throws {
        _ = try await peer.records.mergeRecords(records, policy: .transportLastWriterWins)
        try await peer.records.stageFetchedRecords(records)
        try await peer.bridge.importFetchedRecords()
    }
#endif
}

/// Frozen port of the Workspace wire path of TestFlight build 0.1 (10), source
/// `ab2e709d` `apps/AhoiMobile/Sources/AhoiMobileCore/DesktopWirePayloadCodec.swift`:
/// `workspaceFields` (18-21), `encode(_: Workspace)` (62-77), `decodeWorkspace`
/// (239-255), `common` (419-450), `version` (452-508), `clock` (510-527) and
/// `serialize` (598-603). That build is on testers' devices and cannot change,
/// so this copy must never be updated to the current contract. On 12 Nov 2026
/// the compiled `ab2e709d` codec gave the same two results as this port for
/// the payloads used above (#73).
enum TestFlightBuild10WorkspaceCodec {
    enum Failure: Error, Equatable { case malformedPayload }

    struct Workspace {
        var id: String
        var name: String
        var icon: String
        var accentARGB: Int?
        var sortKey: String?
        var createdAt: String
        var modifiedAt: String
        var tombstone: Bool
        var header: [String: Any]
        var fieldVersions: [String: Any]
    }

    static let workspaceFields: Set<String> = [
        "name", "icon", "sort_key", "accent_argb", "created_at", "modified_at", "tombstone",
    ]
    private static let windowsEpochMicroseconds: Int64 = 11_644_473_600_000_000
    private static let headerKeys = [
        "id", "model_version", "version_model", "version_physical", "version_logical",
        "version_device",
    ]

    static func decode(_ plaintext: Data) throws -> Workspace {
        guard let value = try JSONSerialization.jsonObject(with: plaintext) as? [String: Any],
              let physical = (value["version_physical"] as? String).flatMap({ Int64($0) }),
              physical >= windowsEpochMicroseconds,
              let model = value["version_model"] as? NSNumber,
              let recordModel = value["model_version"] as? NSNumber,
              model.intValue == recordModel.intValue, value["version_logical"] is NSNumber,
              let device = value["version_device"] as? String, UUID(uuidString: device) != nil,
              let id = value["id"] as? String, UUID(uuidString: id) != nil,
              let name = value["name"] as? String,
              let createdAt = time(value, "created_at"), let modifiedAt = time(value, "modified_at")
        else { throw Failure.malformedPayload }
        var fieldVersions: [String: Any] = [:]
        if model.intValue >= 2 {
            guard let fields = value["field_versions"] as? [String: Any],
                  Set(fields.keys) == workspaceFields else { throw Failure.malformedPayload }
            fieldVersions = fields
        }
        return Workspace(
            id: id, name: name, icon: (value["icon"] as? String) ?? "",
            accentARGB: (value["accent_argb"] as? NSNumber).map {
                Int(Int32(bitPattern: $0.uint32Value))
            },
            sortKey: value["sort_key"] as? String, createdAt: createdAt, modifiedAt: modifiedAt,
            tombstone: (value["tombstone"] as? Bool) == true,
            header: value.filter { headerKeys.contains($0.key) }, fieldVersions: fieldVersions)
    }

    /// Writes exactly the fields 0.1 (10) knows; nothing else survives.
    static func encode(_ workspace: Workspace) throws -> Data {
        var value = workspace.header
        value["tombstone"] = workspace.tombstone
        if (value["model_version"] as? NSNumber)?.intValue ?? 0 >= 2 {
            value["field_versions"] = workspace.fieldVersions
        }
        value["name"] = workspace.name
        value["icon"] = workspace.icon
        value["sort_key"] = workspace.sortKey
        value["created_at"] = workspace.createdAt
        value["modified_at"] = workspace.modifiedAt
        if let accent = workspace.accentARGB { value["accent_argb"] = accent }
        return try JSONSerialization.data(
            withJSONObject: value, options: [.sortedKeys, .withoutEscapingSlashes])
    }

    private static func time(_ value: [String: Any], _ key: String) -> String? {
        guard let raw = value[key] as? String, let parsed = Int64(raw),
              parsed >= windowsEpochMicroseconds else { return nil }
        return raw
    }
}
