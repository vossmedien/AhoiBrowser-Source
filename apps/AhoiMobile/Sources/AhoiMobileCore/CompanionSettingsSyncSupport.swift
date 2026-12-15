import SwiftUI
import AhoiCloudKitSpike

extension CompanionAppModel {
    /// Localised sync status line shared by the settings root and the Sync screen.
    func syncStateText(syncEnabled: Bool) -> String {
        guard syncEnabled else {
            return CompanionL10n.string("sync.state.off", fallback: "Off")
        }
        if let issue = syncSetupIssue {
            return issue.localizedState
        }
        guard isSyncConfigured else {
            return CompanionL10n.string(
                "sync.state.local_only",
                fallback: "Local only"
            )
        }
        return syncStatus.map { status in
            switch status.phase {
            case .idle:
                CompanionL10n.string("sync.state.ready", fallback: "Ready")
            case .preparing:
                CompanionL10n.string("sync.state.preparing", fallback: "Preparing")
            case .syncing:
                CompanionL10n.string("sync.state.syncing", fallback: "Syncing")
            case .offline:
                CompanionL10n.string("sync.state.offline", fallback: "Offline")
            case .accountRequired:
                CompanionL10n.string(
                    "sync.state.account_required",
                    fallback: "Account action required"
                )
            case .retryScheduled:
                CompanionL10n.string(
                    "sync.state.retry_scheduled",
                    fallback: "Retry scheduled"
                )
            case .conflictResolved:
                CompanionL10n.string(
                    "sync.state.conflict_resolved",
                    fallback: "Conflict resolved"
                )
            case .quarantined:
                CompanionL10n.string(
                    "sync.state.quarantined",
                    fallback: "Record quarantined"
                )
            case .failed:
                CompanionL10n.string("sync.state.failed", fallback: "Failed")
            }
        } ?? CompanionL10n.string("sync.state.ready", fallback: "Ready")
    }
}

struct CompanionDeviceStatusRow: View {
    let device: Device
    let session: DeviceSession?
    let isCurrentDevice: Bool
    let canRemove: Bool
    let onRemove: () -> Void

    var body: some View {
        HStack(spacing: 10) {
            Image(systemName: symbol)
                .frame(width: 24)
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 5) {
                    Text(device.name)
                    if isCurrentDevice {
                        Text(CompanionL10n.string(
                            "settings.devices.current",
                            fallback: "This device"
                        ))
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                    }
                }
                Text(status)
                    .font(.caption)
                    .foregroundStyle(device.isRevoked ? .red : .secondary)
            }
            Spacer()
            if let session {
                Text(Date(
                    timeIntervalSince1970: Double(
                        session.lastActiveAt.physicalMilliseconds
                    ) / 1_000
                ), style: .relative)
                .font(.caption2)
                .foregroundStyle(.tertiary)
            }
            Button(role: .destructive, action: onRemove) {
                Image(systemName: "minus.circle")
                    .frame(width: 32, height: 32)
                    .contentShape(Rectangle())
            }
            .buttonStyle(.borderless)
            .disabled(!canRemove)
            .accessibilityIdentifier(
                "settings.devices.remove." + device.id.rawValue.uuidString.lowercased()
            )
            .accessibilityLabel(CompanionL10n.format(
                "settings.devices.remove.label",
                fallback: "Revoke and remove %@",
                device.name
            ))
        }
    }

    private var symbol: String {
        switch device.kind {
        case .mac: "desktopcomputer"
        case .iPhone: "iphone"
        case .iPad: "ipad"
        case .other: "laptopcomputer.and.iphone"
        }
    }

    private var status: String {
        if device.isRevoked {
            return CompanionL10n.string("device.state.revoked", fallback: "Revoked")
        }
        if session?.isOnline == true {
            return CompanionL10n.string("device.state.online", fallback: "Online")
        }
        return CompanionL10n.string("device.state.offline", fallback: "Offline")
    }
}
