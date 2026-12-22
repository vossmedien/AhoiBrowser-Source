import SwiftUI
import AhoiCloudKitSpike

/// Board V08, "Sync": state, problem banner, what is synced and the devices.
/// Maintenance (account/zone repair, signing key) lives in
/// `CompanionSettingsAdvancedView`.
struct CompanionSettingsSyncView: View {
    @ObservedObject var model: CompanionAppModel
    @Binding var syncEnabled: Bool
    @State private var physicalDeletionRecoveryPresented = false
    @State private var pendingDeviceRemoval: Device?

    var body: some View {
        Form {
            statusSection
            if let status = model.syncStatus, Self.isProblem(status.phase) {
                problemSection(status)
            } else if model.syncSafetyState.accountTransitionPending ||
                        model.syncSafetyState.zoneRecoveryPending {
                Section { repairLink }
            }
            CompanionBrowserSyncSection(model: model)
            coverageSection
            devicesSection
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .accessibilityIdentifier("settings.sync.form")
        .navigationTitle(CompanionL10n.string("settings.sync.title", fallback: "Sync"))
        .navigationBarTitleDisplayMode(.inline)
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
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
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
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {
                pendingDeviceRemoval = nil
            }
        } message: { device in
            Text(CompanionL10n.format(
                "settings.devices.remove.message",
                fallback: "%@ will disappear from synced devices and remote-command targets. This does not rotate the shared encrypted payload key.",
                device.name
            ))
        }
    }

    // MARK: Sections

    private var statusSection: some View {
        Section {
            Toggle(
                CompanionL10n.string("settings.sync.enabled", fallback: "Sync with iCloud"),
                isOn: $syncEnabled
            )
            .accessibilityIdentifier("settings.sync.enabled")
            LabeledContent(
                CompanionL10n.string("settings.sync.state", fallback: "Status"),
                value: model.syncStateText(syncEnabled: syncEnabled)
            )
            .accessibilityElement(children: .combine)
            .accessibilityIdentifier("settings.sync.state")
            .accessibilityValue(Text(model.syncStateText(syncEnabled: syncEnabled)))
            LabeledContent(
                CompanionL10n.string("settings.sync.encryption", fallback: "Protected connection"),
                value: model.keyLifecycleStatus.localizedSummary
            )
            .accessibilityElement(children: .combine)
            .accessibilityIdentifier("settings.sync.key-lifecycle")
            .accessibilityValue(Text(model.keyLifecycleStatus.localizedSummary))
            if syncEnabled, let status = model.syncStatus {
                LabeledContent(
                    CompanionL10n.string("settings.sync.last", fallback: "Last synced"),
                    value: status.updatedAt.formatted(.relative(presentation: .named))
                )
            }
#if DEBUG
            // Test evidence stays out of the release settings screen.
            if let evidence = model.syncVisibleEvidence {
                CompanionSyncVisibleEvidenceView(evidence: evidence)
            }
#endif
            if let status = model.syncStatus, !Self.isProblem(status.phase) {
                Text(status.detail)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                retryText(status)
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
        } header: {
            Text(CompanionL10n.string("settings.sync.section", fallback: "Sync across devices"))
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
    }

    /// Cause plus one main action (board V08, "Problem"). Quarantine actions
    /// keep their former guards; account and zone repair open "Advanced".
    private func problemSection(_ status: CloudKitSyncStatus) -> some View {
        Section {
            HStack(alignment: .top, spacing: 10) {
                Image(systemName: "exclamationmark.triangle.fill")
                    .foregroundStyle(.orange)
                    .accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 4) {
                    Text(status.detail)
                    retryText(status)
                }
            }
            if status.phase == .quarantined {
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
            if model.syncSafetyState.accountTransitionPending ||
                model.syncSafetyState.zoneRecoveryPending {
                repairLink
            }
        }
        .accessibilityIdentifier("settings.sync.problem")
    }

    private var repairLink: some View {
        NavigationLink {
            CompanionSettingsAdvancedView(model: model)
        } label: {
            Label(
                CompanionL10n.string("settings.sync.repair_link", fallback: "Repair sync …"),
                systemImage: "wrench.and.screwdriver"
            )
        }
        .accessibilityIdentifier("settings.sync.repair")
    }

    private var coverageSection: some View {
        Section {
            Label(CompanionL10n.string(
                "settings.sync.covers.tabs", fallback: "Tabs and workspaces"
            ), systemImage: "square.on.square")
            Label(CompanionL10n.string(
                "settings.sync.covers.pages", fallback: "Saved pages and favorites"
            ), systemImage: "bookmark")
            Label(CompanionL10n.string(
                "settings.sync.covers.history", fallback: "History"
            ), systemImage: "clock")
        } header: {
            Text(CompanionL10n.string(
                "settings.sync.covers.section", fallback: "What is synced"
            ))
        } footer: {
            Text(CompanionL10n.string(
                "settings.sync.covers.footer",
                fallback: "End-to-end encrypted. Passwords, cookies and private tabs stay on this device."
            ))
        }
    }

    private var devicesSection: some View {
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
            Text(CompanionL10n.string("settings.devices.section", fallback: "Devices"))
        } footer: {
            Text(CompanionL10n.string(
                "settings.devices.crypto_limit",
                fallback: "Removing a device stops Ahoi Sync and remote-command targeting from current records. Because the encrypted payload key is currently shared, this is not complete per-device cryptographic isolation."
            ))
        }
    }

    // MARK: Helpers

    @ViewBuilder
    private func retryText(_ status: CloudKitSyncStatus) -> some View {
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

    private static func isProblem(_ phase: CloudKitSyncPhase) -> Bool {
        switch phase {
        case .quarantined, .failed, .accountRequired, .retryScheduled: true
        case .idle, .preparing, .syncing, .offline, .conflictResolved: false
        }
    }

    private var isSyncActionEnabled: Bool {
        model.isSyncConfigured ||
            (syncEnabled && model.keyLifecycleStatus.isRotationPending)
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
}
