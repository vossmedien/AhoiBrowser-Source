import AppIntents
import AhoiMobileCore

/// "Search in Ahoi" for Shortcuts and Siri (#69 K2). It opens the app and
/// hands the query to the browser, which opens a normal tab with the chosen
/// search engine in the last active Workspace, never a private tab.
struct SearchInAhoiIntent: AppIntent {
    static let title: LocalizedStringResource = "Search in Ahoi"
    static let description = IntentDescription(
        "Opens a new tab in Ahoi with the search results for your text."
    )
    static let openAppWhenRun = true

    @Parameter(
        title: "Search Text",
        requestValueDialog: IntentDialog("What should Ahoi search for?")
    )
    var query: String

    static var parameterSummary: some ParameterSummary {
        Summary("Search \(\.$query) in Ahoi")
    }

    @MainActor
    func perform() async throws -> some IntentResult {
        MobileSystemRequestCenter.shared.submit(.search(query))
        return .result()
    }
}

struct AhoiAppShortcuts: AppShortcutsProvider {
    static var appShortcuts: [AppShortcut] {
        AppShortcut(
            intent: SearchInAhoiIntent(),
            phrases: [
                "Search in \(.applicationName)",
                "Search with \(.applicationName)",
            ],
            shortTitle: "Search in Ahoi",
            systemImageName: "magnifyingglass"
        )
    }
}
