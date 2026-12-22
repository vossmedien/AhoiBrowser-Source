import SwiftUI

/// Native search picker and device preferences. Remote application
/// updates AppStorage, not this user-action Binding, so it cannot reauthor itself.
struct CompanionBrowserSettingsSection: View {
    @ObservedObject var model: CompanionAppModel
    @AppStorage(MobileBrowserPreferences.searchEngineKey)
    private var searchEngineRawValue = MobileSearchEngine.duckDuckGo.rawValue
    @AppStorage(MobileBrowserPreferences.unreadTabBadgeKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var unreadTabBadgeEnabled = false

    let contentBlocker: MobileContentBlocker?

    init(model: CompanionAppModel, contentBlocker: MobileContentBlocker?) {
        self.contentBlocker = contentBlocker
        self.model = model
        _searchEngineRawValue = AppStorage(wrappedValue: MobileSearchEngine.duckDuckGo.rawValue,
                                           MobileBrowserPreferences.searchEngineKey,
                                           store: model.defaults)
    }

    var body: some View {
        Section {
            Picker(selection: Binding(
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
            } label: {
                Label(CompanionL10n.string("settings.search_engine.title", fallback: "Search engine"),
                      systemImage: "magnifyingglass")
            }
            .tint(MobileBrowserChromeTheme.lagoon)
            .accessibilityIdentifier("settings.search.engine")

            Toggle(isOn: $unreadTabBadgeEnabled) {
                Label(CompanionL10n.string("settings.tabs.unread_badge", fallback: "Show unread count on tabs"),
                      systemImage: "square.on.square")
            }
            .accessibilityHint(CompanionL10n.string("settings.tabs.unread_badge.detail", fallback: "Shows the unread count from the page title."))
            .accessibilityIdentifier("settings.tabs.unread-badge")

            if model.defaults.object(forKey: MobileBrowserPreferences.searchEngineKey) != nil {
                Button {
                    model.setBrowserSearchEngine(nil)
                } label: {
                    Label(
                        CompanionL10n.string(
                            "settings.search_engine.reset", fallback: "Use this device's default"
                        ),
                        systemImage: "arrow.counterclockwise"
                    )
                }
                .buttonStyle(MobileChromeButtonStyle())
                .accessibilityIdentifier("settings.search.reset")
            }

            if let contentBlocker {
                MobileContentBlockerSettingsSection(blocker: contentBlocker)
            }
        } header: {
            Text(CompanionL10n.string("settings.browser.section", fallback: "Browsing"))
        } footer: {
            Text(CompanionL10n.string(
                "settings.search_engine.footer",
                fallback: "Search terms are sent only when you choose to navigate."
            ))
        }
    }
}

struct CompanionBrowserSyncSection: View {
    @ObservedObject var model: CompanionAppModel
    var body: some View {
        Section {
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
        } footer: {
            Text(CompanionL10n.string(
                model.isSyncConfigured ? "settings.sync.browser_settings.detail" :
                    "settings.sync.browser_settings.requires_link",
                fallback: model.isSyncConfigured ?
                    "Shares supported settings. On iOS, the search engine is applied; desktop-only settings stay as metadata." :
                    "Turn on iCloud sync to share browser settings. Local search works without it."
            ))
        }
    }
}
