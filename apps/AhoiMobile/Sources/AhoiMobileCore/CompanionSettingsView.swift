import SwiftUI
import AhoiCloudKitSpike

public struct CompanionSettingsView: View {
    @ObservedObject private var model: CompanionAppModel
    @Binding private var syncEnabled: Bool
    private let contentBlocker: MobileContentBlocker?
    @Environment(\.dismiss) private var dismiss
    @State private var accountRecoveryPresented = false
    @State private var zoneRecoveryPresented = false
    @State private var physicalDeletionRecoveryPresented = false
    @State private var pendingDeviceRemoval: Device?

    public init(model: CompanionAppModel, syncEnabled: Binding<Bool>) {
        self.init(model: model, syncEnabled: syncEnabled, contentBlocker: nil)
    }

    /// Without a browser beside it (the stand-alone library) there is no
    /// content blocker to configure.
    init(model: CompanionAppModel, syncEnabled: Binding<Bool>, contentBlocker: MobileContentBlocker?) {
        self.model = model
        self.contentBlocker = contentBlocker
        self._syncEnabled = syncEnabled
    }

    public var body: some View {
        NavigationStack {
            Form {
                CompanionBrowserSettingsSection(model: model)
                if let contentBlocker {
                    MobileContentBlockerSettingsSection(blocker: contentBlocker)
                }
                Section(CompanionL10n.string("settings.workspaces.section", fallback: "Workspaces")) {
                    NavigationLink {
                        MobileSiteGroupSettingsView(
                            store: .shared, workspaces: model.snapshot.visibleWorkspaces)
                    } label: {
                        Label(CompanionL10n.string("sitegroups.title", fallback: "Website Groups"),
                              systemImage: "rectangle.stack")
                    }
                    .accessibilityIdentifier("settings.sitegroups")
                    NavigationLink {
                        MobilePortableWorkspaceView(model: model)
                    } label: {
                        Label(CompanionL10n.string(
                            "settings.portable.title", fallback: "Workspace File"),
                            systemImage: "doc.badge.arrow.up")
                    }
                    .accessibilityIdentifier("settings.portable")
                }
                MobilePrivateLockSettingsSection(lock: model.privateSessionLock)
                CompanionExtensionSetupSection(model: model)

                Section {
                    Toggle(
                        CompanionL10n.string(
                            "settings.sync.enabled",
                            fallback: "Sync with iCloud"
                        ),
                        isOn: $syncEnabled
                    )
                    .accessibilityIdentifier("settings.sync.enabled")
                    LabeledContent(
                        CompanionL10n.string(
                            "settings.sync.state",
                            fallback: "Status"
                        ),
                        value: syncStateText
                    )
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("settings.sync.state")
                    .accessibilityValue(Text(syncStateText))
                    LabeledContent(
                        CompanionL10n.string(
                            "settings.sync.encryption",
                            fallback: "Protected connection"
                        ),
                        value: model.keyLifecycleStatus.localizedSummary
                    )
                    .accessibilityElement(children: .combine)
                    .accessibilityIdentifier("settings.sync.key-lifecycle")
                    .accessibilityValue(Text(model.keyLifecycleStatus.localizedSummary))
#if DEBUG
                    // Test evidence stays out of the release settings screen.
                    if let evidence = model.syncVisibleEvidence {
                        CompanionSyncVisibleEvidenceView(evidence: evidence)
                    }
#endif
                    if let status = model.syncStatus {
                        Text(status.detail)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        if let retry = status.retryAfterSeconds {
                            Text(CompanionL10n.format(
                                "settings.sync.retry",
                                fallback: "Retry in %.0f seconds",
                                retry
                            ))
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                        }
                    }
                    Button {
                        Task {
                            if model.isSyncConfigured {
                                await model.sync()
                            } else {
                                await model.retrySyncActivation()
                            }
                        }
                    } label: {
                        Label(
                            CompanionL10n.string(
                                model.keyLifecycleStatus.isRotationPending
                                    ? "action.continue_key_rotation"
                                    : "action.sync_now",
                                fallback: model.keyLifecycleStatus.isRotationPending
                                    ? "Continue key rotation"
                                    : "Sync now"
                            ),
                            systemImage: "arrow.triangle.2.circlepath"
                        )
                    }
                    .disabled(!isSyncActionEnabled)
                    .opacity(isSyncActionEnabled ? 1 : 0.45)
                    .accessibilityIdentifier("settings.sync.now")
                    if model.syncStatus?.phase == .quarantined {
                        if model.physicalDeletionRecoveryRequired {
                            Button {
                                physicalDeletionRecoveryPresented = true
                            } label: {
                                Label(
                                    CompanionL10n.string(
                                        "settings.sync.restore_physical_deletions",
                                        fallback: "Restore retained Cloud records"
                                    ),
                                    systemImage: "arrow.up.doc"
                                )
                            }
                            .disabled(!model.isSyncConfigured)
                        } else {
                            Button {
                                Task { await model.retryQuarantinedSyncRecords() }
                            } label: {
                                Label(
                                    CompanionL10n.string(
                                        "settings.sync.retry_quarantine",
                                        fallback: "Send held-back changes again"
                                    ),
                                    systemImage: "arrow.clockwise.circle"
                                )
                            }
                            .disabled(!model.isSyncConfigured)
                        }
                    }
                } header: {
                    Text(CompanionL10n.string(
                        "settings.sync.section",
                        fallback: "Sync across devices"
                    ))
                } footer: {
                    if syncEnabled && model.keyLifecycleStatus.isRotationPending {
                        Text(CompanionL10n.string(
                            "settings.sync.rotation_paused",
                            fallback: "Encrypted transport is paused during key rotation. Local changes remain available and are uploaded only after every safety acknowledgement succeeds."
                        ))
                        .accessibilityIdentifier("settings.sync.rotation-paused")
                    } else if syncEnabled, let issue = model.syncSetupIssue {
                        Text(issue.localizedDetail)
                            .accessibilityIdentifier(
                                issue == .staticConfiguration
                                    ? "settings.sync.configuration-missing"
                                    : "settings.sync.setup-issue"
                            )
                            .accessibilityValue(Text(issue.evidenceValue))
                    } else if syncEnabled && !model.isSyncConfigured {
                        Text(CompanionL10n.string(
                            "settings.sync.setup_pending",
                            fallback: "Sync setup is still preparing. Local data remains available."
                        ))
                        .accessibilityIdentifier("settings.sync.setup-pending")
                    }
                }

                Section {
                    Picker(
                        CompanionL10n.string(
                            "settings.retention.title",
                            fallback: "Keep history"
                        ),
                        selection: Binding(
                            get: { model.historyRetentionDays },
                            set: { days in
                                Task { await model.setHistoryRetentionDays(days) }
                            }
                        )
                    ) {
                        Text(CompanionL10n.string(
                            "settings.retention.30",
                            fallback: "30 days"
                        )).tag(30)
                        Text(CompanionL10n.string(
                            "settings.retention.90",
                            fallback: "90 days"
                        )).tag(90)
                        Text(CompanionL10n.string(
                            "settings.retention.365",
                            fallback: "365 days"
                        )).tag(365)
                        Text(CompanionL10n.string(
                            "settings.retention.forever",
                            fallback: "Forever"
                        )).tag(-1)
                    }
                } header: {
                    Text(CompanionL10n.string(
                        "settings.retention.section",
                        fallback: "History"
                    ))
                } footer: {
                    Text(CompanionL10n.string(
                        "settings.retention.footer",
                        fallback: "Expired visits are converted to sync tombstones so deletion propagates to your other devices."
                    ))
                }

                if model.syncSafetyState.accountTransitionPending ||
                    model.syncSafetyState.zoneRecoveryPending {
                    Section {
                        if model.syncSafetyState.accountTransitionPending {
                            Button {
                                accountRecoveryPresented = true
                            } label: {
                                Label(
                                    CompanionL10n.string(
                                        "settings.recovery.account",
                                        fallback: "Resolve iCloud account change"
                                    ),
                                    systemImage: "person.crop.circle.badge.exclamationmark"
                                )
                            }
                        }
                        if model.syncSafetyState.zoneRecoveryPending {
                            Button {
                                zoneRecoveryPresented = true
                            } label: {
                                Label(
                                    CompanionL10n.string(
                                        "settings.recovery.zone",
                                        fallback: "Set up sync again"
                                    ),
                                    systemImage: "externaldrive.badge.exclamationmark"
                                )
                            }
                        }
                    } header: {
                        Text(CompanionL10n.string(
                            "settings.recovery.section",
                            fallback: "Repair sync"
                        ))
                    } footer: {
                        Text(CompanionL10n.string(
                            "settings.recovery.footer",
                            fallback: "Recovery never deletes the local snapshot automatically."
                        ))
                    }
                }

                Section {
                    if visibleDevices.isEmpty {
                        Text(CompanionL10n.string(
                            "settings.devices.empty",
                            fallback: "No synced devices yet"
                        ))
                        .foregroundStyle(.secondary)
                    } else {
                        ForEach(visibleDevices) { device in
                            CompanionDeviceStatusRow(
                                device: device,
                                session: freshestSession(for: device.id),
                                isCurrentDevice: model.isCurrentCommandDevice(device.id),
                                canRemove: model.canManageSyncedDevices,
                                onRemove: { pendingDeviceRemoval = device }
                            )
                        }
                    }
                } header: {
                    Text(CompanionL10n.string(
                        "settings.devices.section",
                        fallback: "Devices"
                    ))
                } footer: {
                    Text(CompanionL10n.string(
                        "settings.devices.crypto_limit",
                        fallback: "Removing a device stops Ahoi Sync and remote-command targeting from current records. Because the encrypted payload key is currently shared, this is not complete per-device cryptographic isolation."
                    ))
                }

                Section {
                    NavigationLink {
                        CompanionAdvancedSettingsView(model: model)
                    } label: {
                        VStack(alignment: .leading, spacing: 2) {
                            Text(CompanionL10n.string("settings.advanced.title", fallback: "Advanced"))
                            Text(CompanionL10n.string(
                                "settings.advanced.detail",
                                fallback: "Remote control, keys and shared app data"
                            ))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        }
                    }
                    .accessibilityIdentifier("settings.advanced")
                }
            }
            .accessibilityIdentifier("settings.form")
            .navigationTitle(CompanionL10n.string(
                "settings.title",
                fallback: "Settings"
            ))
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string(
                        "action.done",
                        fallback: "Done"
                    )) {
                        dismiss()
                    }
                    .accessibilityIdentifier("settings.done")
                }
            }
            .confirmationDialog(
                CompanionL10n.string(
                    "settings.recovery.account.prompt",
                    fallback: "Use the local snapshot with the new iCloud account?"
                ),
                isPresented: $accountRecoveryPresented,
                titleVisibility: .visible
            ) {
                Button(CompanionL10n.string(
                    "settings.recovery.account.upload",
                    fallback: "Upload local data"
                )) {
                    Task { await model.confirmAccountTransition(allowLocalUpload: true) }
                }
                Button(CompanionL10n.string(
                    "settings.recovery.account.keep_local",
                    fallback: "Keep local only"
                )) {
                    Task { await model.confirmAccountTransition(allowLocalUpload: false) }
                }
                Button(CompanionL10n.string(
                    "action.cancel",
                    fallback: "Cancel"
                ), role: .cancel) {}
            } message: {
                Text(CompanionL10n.string(
                    "settings.recovery.account.message",
                    fallback: "Nothing is uploaded until you choose. Local data is retained in both cases."
                ))
            }
            .confirmationDialog(
                CompanionL10n.string(
                    "settings.recovery.zone.prompt",
                    fallback: "Set up sync again and upload this device's saved data?"
                ),
                isPresented: $zoneRecoveryPresented,
                titleVisibility: .visible
            ) {
                Button(CompanionL10n.string(
                    "settings.recovery.zone.confirm",
                    fallback: "Set up and upload"
                )) {
                    Task { await model.confirmZoneRecovery() }
                }
                Button(CompanionL10n.string(
                    "action.cancel",
                    fallback: "Cancel"
                ), role: .cancel) {}
            }
            .confirmationDialog(
                CompanionL10n.string(
                    "settings.recovery.physical_delete.prompt",
                    fallback: "Restore retained local records to CloudKit?"
                ),
                isPresented: $physicalDeletionRecoveryPresented,
                titleVisibility: .visible
            ) {
                Button(CompanionL10n.string(
                    "settings.recovery.physical_delete.confirm",
                    fallback: "Restore retained records"
                )) {
                    Task { await model.restorePhysicallyDeletedSyncRecords() }
                }
                Button(CompanionL10n.string(
                    "action.cancel",
                    fallback: "Cancel"
                ), role: .cancel) {}
            } message: {
                Text(CompanionL10n.string(
                    "settings.recovery.physical_delete.message",
                    fallback: "A non-Ahoi client physically deleted CloudKit rows. Ahoi will upload the retained encrypted local versions; local data is never deleted by this recovery."
                ))
            }
            .confirmationDialog(
                pendingDeviceRemoval.map { device in
                    CompanionL10n.format(
                        "settings.devices.remove.prompt",
                        fallback: "Revoke and remove %@?",
                        device.name
                    )
                } ?? CompanionL10n.string(
                    "settings.devices.remove.title",
                    fallback: "Remove device"
                ),
                isPresented: Binding(
                    get: { pendingDeviceRemoval != nil },
                    set: { if !$0 { pendingDeviceRemoval = nil } }
                ),
                titleVisibility: .visible,
                presenting: pendingDeviceRemoval
            ) { device in
                Button(
                    CompanionL10n.string(
                        "settings.devices.remove.confirm",
                        fallback: "Revoke and remove"
                    ),
                    role: .destructive
                ) {
                    pendingDeviceRemoval = nil
                    Task {
                        let outcome = await model.revokeAndRemoveDevice(device.id)
                        if outcome?.removedCurrentDevice == true {
                            syncEnabled = false
                        }
                    }
                }
                .accessibilityIdentifier("settings.devices.remove.confirm")
                Button(CompanionL10n.string(
                    "action.cancel",
                    fallback: "Cancel"
                ), role: .cancel) {
                    pendingDeviceRemoval = nil
                }
            } message: { device in
                Text(CompanionL10n.format(
                    "settings.devices.remove.message",
                    fallback: "%@ will disappear from synced devices and remote-command targets. This does not rotate the shared encrypted payload key.",
                    device.name
                ))
            }
            .task {
                await model.loadDeviceRevocationUITestFixtureIfRequested()
                await model.loadSyncVisibleUITestConflictIfRequested()
            }
        }
    }

    private var visibleDevices: [Device] {
        model.snapshot.devices.filter { !$0.isDeleted }.sorted {
            if $0.isRevoked != $1.isRevoked { return !$0.isRevoked }
            return $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
        }
    }

    private func freshestSession(for id: DeviceID) -> DeviceSession? {
        model.snapshot.sessions.filter {
            $0.deviceID == id && !$0.isDeleted
        }.max { $0.lastActiveAt < $1.lastActiveAt }
    }

    private var syncStateText: String {
        guard syncEnabled else {
            return CompanionL10n.string("sync.state.off", fallback: "Off")
        }
        if let issue = model.syncSetupIssue {
            return issue.localizedState
        }
        guard model.isSyncConfigured else {
            return CompanionL10n.string(
                "sync.state.local_only",
                fallback: "Local only"
            )
        }
        return model.syncStatus.map { status in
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

    private var isSyncActionEnabled: Bool {
        model.isSyncConfigured ||
            (syncEnabled && model.keyLifecycleStatus.isRotationPending)
    }

}

private struct CompanionDeviceStatusRow: View {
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
