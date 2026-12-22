import Foundation
import AhoiCloudKitSpike

extension DesktopWirePayloadCodec {
    public func encode(_ command: RemoteCommandState) throws -> Data {
        let payload = command.envelope.payload
        var value = try common(
            id: payload.commandID,
            tombstone: false,
            version: command.version,
            fields: Self.commandFields
        )
        value["source_device_id"] = uuid(payload.sourceDeviceID.rawValue)
        value["target_device_id"] = uuid(payload.targetDeviceID.rawValue)
        value["nonce"] = payload.nonce.base64EncodedString()
        value["issued_at"] = try timeString(milliseconds: payload.issuedAtMilliseconds)
        value["expires_at"] = try timeString(milliseconds: payload.expiresAtMilliseconds)
        value["signature"] = command.envelope.signature.base64EncodedString()
        value["status"] = command.status.rawValue
        value["result"] = command.resultCode
        switch payload.command {
        case let .open(request):
            value["command_kind"] = 0
            value["url"] = request.url
            value["workspace_id"] = request.workspaceID.map { uuid($0.rawValue) }
        case let .download(request):
            value["command_kind"] = 3
            value["url"] = request.url
        case let .focus(reference):
            guard reference.context == .normal else {
                throw CompanionModelError.incognitoNotSyncable
            }
            value["command_kind"] = 1
            value["url"] = ""
            value["tab_id"] = uuid(reference.tabID.rawValue)
        case let .close(references):
            guard references.count == 1 else {
                throw RemoteCommandValidationError.massActionForbidden
            }
            guard references[0].context == .normal else {
                throw CompanionModelError.incognitoNotSyncable
            }
            value["command_kind"] = 2
            value["url"] = ""
            value["tab_id"] = uuid(references[0].tabID.rawValue)
        }
        return try serialize(value)
    }

    public func decodeRemoteCommand(
        _ record: SyncRecord,
        plaintext: Data
    ) throws -> RemoteCommandState {
        let value = try object(from: plaintext)
        let resultVersion = try version(value, requiredFields: Self.commandFields)
        let commandID = try id(value)
        guard try SharedTabWireReadPolicy.strictBoolean(value, key: "tombstone") == false,
              record.tombstone == nil else { throw SyncBoundaryError.invalidTombstone }
        try validatePortableEnvelope(record, dataClass: .remoteCommand, identity: commandID,
                                     version: resultVersion, tombstone: nil)
        let source = DeviceID(rawValue: try uuid(value, "source_device_id"))
        let target = DeviceID(rawValue: try uuid(value, "target_device_id"))
        let resultCode = try string(value, "result")
        guard source != target, resultCode.utf8.count <= 64 else {
            throw DesktopWirePayloadCodecError.malformedPayload
        }
        guard let nonce = Data(base64Encoded: try string(value, "nonce")),
              let signature = Data(base64Encoded: try string(value, "signature")),
              nonce.count >= 16, nonce.count <= 64, signature.count == 64 else {
            throw DesktopWirePayloadCodecError.malformedPayload
        }
        let issued = try unixMilliseconds(value, "issued_at")
        let expires = try unixMilliseconds(value, "expires_at")
        let (expectedExpiry, expiryOverflow) = issued.addingReportingOverflow(
            RemoteCommandPayload.timeToLiveMilliseconds
        )
        guard !expiryOverflow, expires == expectedExpiry,
              let status = RemoteCommandStatus(rawValue: try integer(value, "status")) else {
            throw DesktopWirePayloadCodecError.malformedPayload
        }
        let command: RemoteCommand
        let workspaceID = try optionalUUID(value, "workspace_id").map(WorkspaceID.init(rawValue:))
        let tabID = try optionalUUID(value, "tab_id").map(TabID.init(rawValue:))
        let url = try string(value, "url")
        switch try integer(value, "command_kind") {
        case 0:
            guard tabID == nil, let parsed = URLComponents(string: url),
                  let scheme = parsed.scheme?.lowercased(), ["http", "https"].contains(scheme),
                  parsed.host?.isEmpty == false, parsed.user == nil, parsed.password == nil,
                  parsed.url != nil else { throw DesktopWirePayloadCodecError.malformedPayload }
            command = .open(.init(
                url: url,
                workspaceID: workspaceID
            ))
        case 3:
            guard tabID == nil, workspaceID == nil,
                  MobileLinkShelfPolicy.acceptedURL(url) != nil else {
                throw DesktopWirePayloadCodecError.malformedPayload
            }
            command = .download(.init(url: url))
        case 1:
            guard let tabID, workspaceID == nil, url.isEmpty else {
                throw DesktopWirePayloadCodecError.malformedPayload
            }
            command = .focus(.init(
                tabID: tabID,
                context: .normal
            ))
        case 2:
            guard let tabID, workspaceID == nil, url.isEmpty else {
                throw DesktopWirePayloadCodecError.malformedPayload
            }
            command = .close([.init(
                tabID: tabID,
                context: .normal
            )])
        default:
            throw DesktopWirePayloadCodecError.malformedPayload
        }
        let payload = RemoteCommandPayload(
            commandID: commandID,
            sourceDeviceID: source,
            targetDeviceID: target,
            nonce: nonce,
            issuedAtMilliseconds: issued,
            command: command
        )
        return RemoteCommandState(
            envelope: .init(payload: payload, signature: signature),
            status: status,
            resultCode: resultCode,
            version: resultVersion
        )
    }

    private func timeString(milliseconds: UInt64) throws -> String {
        guard milliseconds <= UInt64(
            (Int64.max - Self.windowsToUnixMicroseconds) / 1_000
        ) else {
            throw DesktopWirePayloadCodecError.malformedPayload
        }
        return String(Int64(milliseconds) * 1_000 + Self.windowsToUnixMicroseconds)
    }

    private func unixMilliseconds(_ value: [String: Any], _ key: String) throws -> UInt64 {
        let raw = try SharedTabWireReadPolicy.canonicalWindowsMicroseconds(value, key: key)
        guard raw % 1_000 == 0 else { throw DesktopWirePayloadCodecError.malformedPayload }
        return UInt64((raw - Self.windowsToUnixMicroseconds) / 1_000)
    }
}
