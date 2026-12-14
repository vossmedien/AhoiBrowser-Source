import SwiftUI

/// The per-site exception shown first in the page menu. It deliberately shows
/// no made-up request count: WebKit's public rule-list API exposes none.
struct MobileContentBlockerSiteControl: View {
    @ObservedObject private var browser: MobileBrowserController
    @ObservedObject private var blocker: MobileContentBlocker

    init(browser: MobileBrowserController) {
        _browser = ObservedObject(wrappedValue: browser)
        _blocker = ObservedObject(wrappedValue: browser.contentBlocker)
    }

    var body: some View {
        if let host = browser.selectedContentBlockerHost {
            Toggle(isOn: Binding(
                get: { blocker.status == .active && browser.selectedContentBlockingEnabled == true },
                set: { enabled in _ = browser.setSelectedContentBlockingEnabled(enabled) }
            )) {
                Label {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(CompanionL10n.string(
                            "browser.content_blocker.title",
                            fallback: "Ahoi Content Blocker"
                        ))
                        Text(detail(for: host))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                } icon: {
                    Image(systemName: blocker.status == .active && browser.selectedContentBlockingEnabled == true
                          ? "shield.fill" : "shield.slash")
                }
            }
            .disabled(blocker.status != .active)
            .accessibilityIdentifier("browser.actions.content-blocker")
            .accessibilityLabel(CompanionL10n.format(
                "browser.content_blocker.site",
                fallback: "Content Blocker for %@",
                host
            ))
        }
    }

    private func detail(for host: String) -> String {
        switch blocker.status {
        case .active:
            return browser.selectedContentBlockingEnabled == true
                ? CompanionL10n.string("browser.content_blocker.active", fallback: "Active")
                : CompanionL10n.format(
                    "browser.content_blocker.exception",
                    fallback: "Disabled for %@",
                    host
                )
        case .preparing:
            return CompanionL10n.string("browser.content_blocker.preparing", fallback: "Preparing…")
        case .unavailable:
            return CompanionL10n.string("browser.content_blocker.unavailable", fallback: "Unavailable in this build")
        }
    }
}
