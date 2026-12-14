import SwiftUI

/// Page settings retained from the previous menu while the blocker gains the
/// prominent site-specific row specified by the approved V06 board.
struct MobilePageSettingsMenu: View {
    @ObservedObject var browser: MobileBrowserController

    var body: some View {
        Menu {
            Button { browser.toggleDesktopSite() } label: {
                Label(
                    browser.selectedTabUsesDesktopSite
                        ? CompanionL10n.string("browser.mobile_site", fallback: "Request Mobile Site")
                        : CompanionL10n.string("browser.desktop_site", fallback: "Request Desktop Site"),
                    systemImage: "desktopcomputer"
                )
            }
        } label: {
            Label(
                CompanionL10n.string("browser.page_settings", fallback: "Page Settings"),
                systemImage: "slider.horizontal.3"
            )
            .menuRowHitArea()
        }
    }
}
