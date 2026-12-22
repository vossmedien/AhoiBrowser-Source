import SwiftUI
import AhoiCloudKitSpike

/// Board V08, "Erweitert": maintenance and technical records in everyday
/// wording. Every action asks first. Rows keep their former conditions.
struct CompanionSettingsAdvancedView: View {
    @ObservedObject var model: CompanionAppModel
    @State private var accountRecoveryPresented = false
    @State private var zoneRecoveryPresented = false
    @State private var signingKeyDeletionPresented = false
    @State private var signingKeyRotationPresented = false

    var body: some View {
        Form {
            CompanionExtensionSetupSection(model: model)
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
                if let identity = model.remoteControlIdentity {
                    LabeledContent(
                        CompanionL10n.string(
                            "settings.remote.key",
                            fallback: "Signing key"
                        ),
                        value: identity.fingerprint
                    )
                    Text(CompanionL10n.string(
                        "settings.remote.approval_required",
                        fallback: "This iPhone or iPad must be approved on each Mac before it can send commands."
                    ))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                } else {
                    Text(CompanionL10n.string(
                        model.isRemoteControlAvailable
                            ? "settings.remote.revoked"
                            : "settings.remote.unavailable",
                        fallback: model.isRemoteControlAvailable
                            ? "The local signing key is deleted or revoked. Rotate it to re-enrol remote control."
                            : "Remote control is unavailable until a Keychain signing key is provisioned."
                    ))
                    .foregroundStyle(.secondary)
                }
                if model.isRemoteControlAvailable {
                    Button {
                        signingKeyRotationPresented = true
                    } label: {
                        Label(
                            CompanionL10n.string(
                                "settings.remote.rotate",
                                fallback: "Rotate signing key"
                            ),
                            systemImage: "arrow.triangle.2.circlepath.key"
                        )
                    }
                    .accessibilityIdentifier("settings.remote.rotate")
                    if model.remoteControlIdentity != nil {
                        Button(role: .destructive) {
                            signingKeyDeletionPresented = true
                        } label: {
                            Label(
                                CompanionL10n.string(
                                    "settings.remote.delete",
                                    fallback: "Delete signing key"
                                ),
                                systemImage: "key.slash"
                            )
                        }
                        .accessibilityIdentifier("settings.remote.delete")
                    }
                }
                if let status = model.remoteCommandStatus {
                    Text(status)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .accessibilityIdentifier("settings.remote.status")
                }
                ForEach(model.recentRemoteCommands) { item in
                    VStack(alignment: .leading, spacing: 3) {
                        Text(item.action)
                        Text(commandStatusText(item))
                            .font(.caption)
                            .foregroundStyle(item.status == .failed ? .red : .secondary)
                        if !item.resultCode.isEmpty {
                            Text(item.resultCode)
                                .font(.caption2.monospaced())
                                .foregroundStyle(.secondary)
                        }
                    }
                }
            } header: {
                Text(CompanionL10n.string(
                    "settings.remote.section",
                    fallback: "Remote control"
                ))
            } footer: {
                Text(CompanionL10n.string(
                    "settings.remote.footer",
                    fallback: "The Ed25519 signing key is local to this device. Deleting it blocks new remote-command authentication; rotating it requires fresh approval on every Mac."
                ))
            }

            if !visibleExtensions.isEmpty || !visibleDeveloperAssets.isEmpty ||
                !model.snapshot.productRecords.appearance.isEmpty ||
                !model.snapshot.productRecords.permittedSettings.isEmpty {
                Section {
                    if let appearance = model.snapshot.productRecords.appearance
                        .filter({ !$0.isDeleted })
                        .max(by: { $0.version < $1.version }) {
                        LabeledContent(
                            CompanionL10n.string(
                                "settings.product.appearance",
                                fallback: "Appearance"
                            ),
                            value: appearance.colorMode.rawValue.capitalized
                        )
                    }
                    ForEach(visibleExtensions) { item in
                        VStack(alignment: .leading, spacing: 2) {
                            Text(item.name.isEmpty ? item.extensionID : item.name)
                            Text(CompanionL10n.format(
                                "settings.product.extension_detail",
                                fallback: "%@ · version %@",
                                deviceName(item.deviceID),
                                item.extensionVersion
                            ))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        }
                    }
                    ForEach(visibleDeveloperAssets) { item in
                        LabeledContent(
                            item.name,
                            value: CompanionL10n.string(
                                "settings.product.opted_in",
                                fallback: "Opted in"
                            )
                        )
                    }
                } header: {
                    Text(CompanionL10n.string(
                        "settings.product.section",
                        fallback: "Shared app data"
                    ))
                } footer: {
                    Text(CompanionL10n.string(
                        "settings.product.footer",
                        fallback: "Extension inventory is advisory only. It never installs or enables an extension. Developer assets appear only after explicit per-asset opt-in."
                    ))
                }
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .accessibilityIdentifier("settings.advanced.form")
        .navigationTitle(CompanionL10n.string("settings.advanced.title", fallback: "Advanced"))
        .navigationBarTitleDisplayMode(.inline)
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
                "settings.remote.delete.prompt",
                fallback: "Delete this device's signing key?"
            ),
            isPresented: $signingKeyDeletionPresented,
            titleVisibility: .visible
        ) {
            Button(
                CompanionL10n.string(
                    "settings.remote.delete.confirm",
                    fallback: "Delete key"
                ),
                role: .destructive
            ) {
                Task { await model.deleteRemoteControlSigningIdentity() }
            }
            .accessibilityIdentifier("settings.remote.delete.confirm")
            Button(CompanionL10n.string(
                "action.cancel",
                fallback: "Cancel"
            ), role: .cancel) {}
        } message: {
            Text(CompanionL10n.string(
                "settings.remote.delete.message",
                fallback: "New remote commands are blocked until you explicitly rotate and re-approve a key. Ahoi Sync data remains encrypted with the separate shared payload key."
            ))
        }
        .confirmationDialog(
            CompanionL10n.string(
                "settings.remote.rotate.prompt",
                fallback: "Rotate this device's signing key?"
            ),
            isPresented: $signingKeyRotationPresented,
            titleVisibility: .visible
        ) {
            Button(CompanionL10n.string(
                "settings.remote.rotate.confirm",
                fallback: "Rotate key"
            )) {
                Task { await model.rotateRemoteControlSigningIdentity() }
            }
            .accessibilityIdentifier("settings.remote.rotate.confirm")
            Button(CompanionL10n.string(
                "action.cancel",
                fallback: "Cancel"
            ), role: .cancel) {}
        } message: {
            Text(CompanionL10n.string(
                "settings.remote.rotate.message",
                fallback: "The previous private key is replaced locally. Every Mac must approve the new public fingerprint before accepting commands."
            ))
        }
    }

    private var visibleExtensions: [CompanionExtensionInventoryRecord] {
        model.snapshot.productRecords.extensionInventory
            .filter { !$0.isDeleted }
            .sorted {
                $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
            }
    }

    private var visibleDeveloperAssets: [CompanionDeveloperAssetRecord] {
        model.snapshot.productRecords.developerAssets
            .filter { !$0.isDeleted && $0.optedIn }
            .sorted {
                $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
            }
    }

    private func deviceName(_ id: DeviceID) -> String {
        model.snapshot.devices.first { $0.id == id }?.name ??
            CompanionL10n.string("settings.product.unknown_device", fallback: "Other device")
    }

    private func commandStatusText(_ item: CompanionRemoteCommandStatusItem) -> String {
        if item.isExpired {
            return CompanionL10n.string("remote.state.expired", fallback: "Expired")
        }
        return switch item.status {
        case .queued:
            CompanionL10n.string("remote.state.queued", fallback: "Queued")
        case .delivered:
            CompanionL10n.string("remote.state.delivered", fallback: "Delivered")
        case .executed:
            CompanionL10n.string("remote.state.executed", fallback: "Executed")
        case .failed:
            CompanionL10n.string("remote.state.failed", fallback: "Failed")
        }
    }
}
