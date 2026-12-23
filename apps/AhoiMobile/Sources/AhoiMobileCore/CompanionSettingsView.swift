import SwiftUI
import AhoiCloudKitSpike

/// Board V08: user-language entries on the first level, Sync and "Advanced"
/// one level down. The "Default browser" row stays hidden until Apple grants
/// the entitlement (board question F2, answered: hide).
public struct CompanionSettingsView: View {
    @ObservedObject private var model: CompanionAppModel
    @Binding private var syncEnabled: Bool
    @AppStorage(MobileBrowserPreferences.harborHapticsKey) private var haptics = true
    private let contentBlocker: MobileContentBlocker?
    private let extensions: MobileExtensionCenter?
    @Environment(\.dismiss) private var dismiss

    public init(model: CompanionAppModel, syncEnabled: Binding<Bool>) {
        self.init(model: model, syncEnabled: syncEnabled, contentBlocker: nil)
    }

    /// Without a browser beside it (the stand-alone library) there is no
    /// content blocker to configure.
    init(
        model: CompanionAppModel, syncEnabled: Binding<Bool>, contentBlocker: MobileContentBlocker?,
        extensions: MobileExtensionCenter? = nil
    ) {
        self.model = model
        self.extensions = extensions
        self.contentBlocker = contentBlocker
        self._syncEnabled = syncEnabled
    }

    public var body: some View {
        NavigationStack {
            Form {
                CompanionBrowserSettingsSection(model: model, contentBlocker: contentBlocker)
                MobilePrivateLockSettingsSection(lock: model.privateSessionLock)
                if let extensions {
                    Section {
                        NavigationLink {
                            MobileExtensionSettingsView(center: extensions)
                        } label: {
                            Label(CompanionL10n.string("extensions.title", fallback: "Extensions"),
                                  systemImage: "puzzlepiece.extension")
                        }
                        .accessibilityIdentifier("settings.extensions.link")
                    }
                }
                Section {
                    NavigationLink { MobileBrowserGuide() } label: {
                        Label(MobileBrowserGuide.title, systemImage: "book")
                    }
                    .accessibilityIdentifier("settings.guide")
                    Toggle(isOn: $haptics) {
                        Label(CompanionL10n.string("guide.haptics", fallback: "Tab Haptics"), systemImage: "hand.tap")
                    }
                    .accessibilityIdentifier("settings.harbor.haptics")
                }
                historySection
                workspacesSection
                devicesSection
            }
            .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
            .listSectionSpacing(.custom(20))
            .accessibilityIdentifier("settings.form")
            .navigationBarTitleDisplayMode(.inline)
            .navigationTitle(CompanionL10n.string("settings.title", fallback: "Settings"))
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("action.done", fallback: "Done")) {
                        dismiss()
                    }
                    .accessibilityIdentifier("settings.done")
                }
            }
            .task {
                await model.loadDeviceRevocationUITestFixtureIfRequested()
                await model.loadSyncVisibleUITestConflictIfRequested()
            }
        }
        .tint(MobileBrowserChromeTheme.lagoon)
        .presentationDetents([.large])
    }

    private var workspacesSection: some View {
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
    }

    private var historySection: some View {
        Section {
            Picker(selection: Binding(
                    get: { model.historyRetentionDays },
                    set: { days in
                        Task { await model.setHistoryRetentionDays(days) }
                    }
                )
            ) {
                Text(CompanionL10n.string("settings.retention.30", fallback: "30 days")).tag(30)
                Text(CompanionL10n.string("settings.retention.90", fallback: "90 days")).tag(90)
                Text(CompanionL10n.string("settings.retention.365", fallback: "365 days")).tag(365)
                Text(CompanionL10n.string("settings.retention.forever", fallback: "Forever")).tag(-1)
            } label: {
                Label(CompanionL10n.string("settings.retention.title", fallback: "Keep history"), systemImage: "clock")
            }
            .accessibilityIdentifier("settings.history.retention")
        } header: {
            Text(CompanionL10n.string("browser.history.title", fallback: "History"))
        } footer: {
            Text(CompanionL10n.string(
                "settings.retention.footer",
                fallback: "Expired visits are converted to sync tombstones so deletion propagates to your other devices."
            ))
        }
    }

    private var devicesSection: some View {
        Section(CompanionL10n.string("settings.devices.section", fallback: "Devices")) {
            NavigationLink {
                CompanionSettingsSyncView(model: model, syncEnabled: $syncEnabled)
            } label: {
                LabeledContent {
                    Text(model.syncStateText(syncEnabled: syncEnabled))
                } label: {
                    Label {
                        VStack(alignment: .leading, spacing: 2) {
                            Text(CompanionL10n.string("settings.sync.title", fallback: "Sync"))
                            Text(CompanionL10n.string(
                                "settings.sync.row.subtitle", fallback: "Sync with Mac and iPad"
                            ))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                        }
                    } icon: { Image(systemName: "icloud") }
                }
            }
            .accessibilityIdentifier("settings.sync.link")
            NavigationLink {
                CompanionSettingsAdvancedView(model: model)
            } label: {
                Label {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(CompanionL10n.string("settings.advanced.title", fallback: "Advanced"))
                        Text(advancedSubtitle)
                            .font(.caption)
                            .foregroundStyle(repairPending ? Color.orange : Color.secondary)
                    }
                } icon: { Image(systemName: "slider.horizontal.3") }
            }
            .accessibilityIdentifier("settings.advanced")
        }
    }

    private var repairPending: Bool {
        model.syncSafetyState.accountTransitionPending ||
            model.syncSafetyState.zoneRecoveryPending
    }

    private var advancedSubtitle: String {
        repairPending
            ? CompanionL10n.string("settings.advanced.repair_needed", fallback: "Sync repair needed")
            : CompanionL10n.string(
                "settings.advanced.detail", fallback: "Remote control, keys and shared app data")
    }
}
