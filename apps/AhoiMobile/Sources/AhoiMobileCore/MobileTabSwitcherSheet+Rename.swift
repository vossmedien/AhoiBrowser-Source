import SwiftUI

/// The rename page and the tab icon of the list presentation.
extension MobileTabSwitcherSheet {
    func renameTabPage(_ tab: MobileTabRecord) -> some View {
        Form {
            TextField(
                CompanionL10n.string("browser.tab_name", fallback: "Tab name"),
                text: $renameText
            )
            .accessibilityIdentifier("browser.tabs.rename.field")
        }
        .accessibilityIdentifier("browser.tabs.rename.sheet")
        .navigationTitle(CompanionL10n.string(
            "browser.rename_tab",
            fallback: "Rename Tab"
        ))
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button(CompanionL10n.string("action.cancel", fallback: "Cancel")) {
                    renameTab = nil
                }
                .keyboardShortcut(.cancelAction)
                .accessibilityIdentifier("browser.tabs.rename.cancel")
            }
            ToolbarItem(placement: .confirmationAction) {
                Button(CompanionL10n.string("action.save", fallback: "Save")) {
                    browser.renameTab(tab.id, title: renameText)
                    publishTab(tab.id)
                    renameTab = nil
                }
                .accessibilityIdentifier("browser.tabs.rename.save")
            }
        }
        .onKeyPress(.escape) {
            renameTab = nil
            return .handled
        }
        .accessibilityAction(.escape) { renameTab = nil }
    }

    @ViewBuilder
    func tabIcon(_ tab: MobileTabRecord) -> some View {
        Group {
            if tab.mode == .privateBrowsing {
                Image(systemName: "hand.raised.fill")
                    .foregroundStyle(MobileBrowserChromeTheme.privateAccent)
                    .frame(width: 24, height: 24)
            } else {
                MobileSiteIconView(
                    pageURL: tab.url,
                    localData: tab.faviconData,
                    size: 24,
                    cornerRadius: 5
                )
            }
        }
        .font(.system(size: 20))
        .accessibilityHidden(true)
    }
}
