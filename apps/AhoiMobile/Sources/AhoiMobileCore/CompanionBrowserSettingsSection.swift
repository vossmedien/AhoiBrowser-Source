import SwiftUI

/// Existing native picker plus one explicit Sync category. Remote application
/// updates AppStorage, not this user-action Binding, so it cannot reauthor itself.
struct CompanionBrowserSettingsSection: View {
    @ObservedObject var model: CompanionAppModel
    @AppStorage(MobileBrowserPreferences.searchEngineKey)
    private var searchEngineRawValue = MobileSearchEngine.duckDuckGo.rawValue
    @AppStorage(MobileBrowserPreferences.globalPrivacyControlKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var globalPrivacyControlEnabled = false
    @AppStorage(MobileBrowserPreferences.unreadTabBadgeKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var unreadTabBadgeEnabled = false

    init(model: CompanionAppModel) {
        self.model = model
        _searchEngineRawValue = AppStorage(wrappedValue: MobileSearchEngine.duckDuckGo.rawValue,
                                           MobileBrowserPreferences.searchEngineKey,
                                           store: model.defaults)
    }

    var body: some View {
        Section {
            Picker(
                CompanionL10n.string("settings.search_engine.title", fallback: "Search engine"),
                selection: Binding(
                    get: { searchEngineRawValue },
                    set: { rawValue in
                        guard let engine = MobileSearchEngine(rawValue: rawValue) else { return }
                        model.setBrowserSearchEngine(engine)
                    }
                )
            ) {
                ForEach(MobileSearchEngine.allCases) { engine in
                    Text(engine.localizedName).tag(engine.rawValue)
                }
            }
            .accessibilityIdentifier("settings.search.engine")

            if #available(iOS 27.0, *) {
                Toggle(
                    CompanionL10n.string(
                        "settings.privacy.gpc", fallback: "Send Global Privacy Control (GPC)"
                    ),
                    isOn: $globalPrivacyControlEnabled
                )
                .accessibilityIdentifier("settings.privacy.gpc")
            }

            Toggle(
                CompanionL10n.string(
                    "settings.tabs.unread_badge", fallback: "Show unread count on tabs"
                ),
                isOn: $unreadTabBadgeEnabled
            )
            .accessibilityIdentifier("settings.tabs.unread-badge")

            if model.defaults.object(forKey: MobileBrowserPreferences.searchEngineKey) != nil {
                Button(CompanionL10n.string(
                    "settings.search_engine.reset", fallback: "Use this device's default"
                )) { model.setBrowserSearchEngine(nil) }
                .accessibilityIdentifier("settings.search.reset")
            }

            Toggle(
                CompanionL10n.string(
                    "settings.sync.browser_settings", fallback: "Sync browser settings"
                ),
                isOn: Binding(
                    get: { model.isBrowserSettingsSyncEnabled },
                    set: { model.setBrowserSettingsSyncEnabled($0) }
                )
            )
            .disabled(!model.isSyncConfigured && !model.isBrowserSettingsSyncEnabled)
            .accessibilityIdentifier("settings.sync.browser-settings")
        } header: {
            Text(CompanionL10n.string("settings.browser.section", fallback: "Browsing"))
        } footer: {
            VStack(alignment: .leading, spacing: 4) {
                Text(CompanionL10n.string(
                    "settings.search_engine.footer",
                    fallback: "Search terms are sent only when you choose to navigate."
                ))
                if #available(iOS 27.0, *) {
                    Text(CompanionL10n.string(
                        "settings.privacy.gpc.detail",
                        fallback: "Ask websites not to sell or share your data. Applies to newly loaded pages in all tabs on this device. This choice is not synced; websites decide how they respond."
                    ))
                }
                Text(CompanionL10n.string(
                    "settings.tabs.unread_badge.detail",
                    fallback: "A page titled “(3) Inbox” shows 3 at its tab in the tab list. Only the page title is read. This choice stays on this device."
                ))
                Text(CompanionL10n.string(
                    model.isSyncConfigured ? "settings.sync.browser_settings.detail" :
                        "settings.sync.browser_settings.requires_link",
                    fallback: model.isSyncConfigured ?
                        "Shares supported settings. On iOS, the search engine is applied; desktop-only settings stay as metadata." :
                        "Enable CloudKit sync to share browser settings. Local search works without it."
                ))
            }
        }
    }
}
