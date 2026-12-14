import SwiftUI

/// "Translate Page" in the page section of the actions sheet; while a
/// translation runs or stands it puts the page's own text back.
struct MobilePageTranslationAction: View {
    @ObservedObject var browser: MobileBrowserController
    let isEnabled: Bool
    let action: @MainActor () -> Void

    var body: some View {
        Button(action: action) {
            switch browser.selectedPageTranslationState {
            case .idle:
                Label(
                    CompanionL10n.string("browser.translate.page", fallback: "Translate Page"),
                    systemImage: "translate"
                )
            case .working:
                HStack {
                    ProgressView()
                    Text(CompanionL10n.string(
                        "browser.translate.cancel", fallback: "Cancel Translation"
                    ))
                }
            case .translated:
                Label(
                    CompanionL10n.string("browser.translate.original", fallback: "Show Original"),
                    systemImage: "arrow.uturn.backward"
                )
            }
        }
        .disabled(!isEnabled)
        .accessibilityIdentifier("browser.actions.translate")
    }
}

/// Tells why the selected page was not translated. A missing language pack
/// gets the system's own download question instead of a silent failure.
private struct MobilePageTranslationIssueAlert: ViewModifier {
    @ObservedObject var browser: MobileBrowserController
    /// An alert cannot appear over a sheet that is still on screen or leaving.
    let canPresent: Bool
    @State private var download: PageTranslationLanguagePair?

    func body(content: Content) -> some View {
        content
            .alert(
                CompanionL10n.string("browser.translate.title", fallback: "Translation"),
                isPresented: Binding(
                    get: { canPresent && browser.selectedPageTranslationIssue != nil },
                    set: { _ in }
                ),
                presenting: browser.selectedPageTranslationIssue
            ) { issue in
                if let pair = issue.missingLanguagePair {
                    Button(CompanionL10n.string(
                        "browser.translate.load_pack", fallback: "Load Language Pack"
                    )) {
                        browser.dismissSelectedPageTranslationIssue()
                        // The system's question is a presentation of its own:
                        // it waits until the alert has left the screen.
                        Task { @MainActor in
                            try? await Task.sleep(for: .milliseconds(450))
                            download = pair
                        }
                    }
                    .accessibilityIdentifier("browser.translate.load-pack")
                }
                Button(
                    CompanionL10n.string("action.ok", fallback: "OK"),
                    role: issue.missingLanguagePair == nil ? nil : .cancel
                ) {
                    browser.dismissSelectedPageTranslationIssue()
                }
                .accessibilityIdentifier("browser.translate.dismiss")
            } message: { issue in
                Text(issue.message)
                    .accessibilityIdentifier("browser.translate.message")
            }
            .pageTranslationLanguageDownload($download)
    }
}

extension View {
    func mobilePageTranslationIssueAlert(
        browser: MobileBrowserController,
        canPresent: Bool
    ) -> some View {
        modifier(MobilePageTranslationIssueAlert(browser: browser, canPresent: canPresent))
    }
}
