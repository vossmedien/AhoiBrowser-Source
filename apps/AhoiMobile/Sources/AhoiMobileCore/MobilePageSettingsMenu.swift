import SwiftUI

/// Page settings retained from the previous menu while the blocker gains the
/// prominent site-specific row specified by the approved V06 board.
struct MobilePageSettingsMenu: View {
    @ObservedObject var browser: MobileBrowserController

    private var values: MobileSitePreferences.Values {
        MobileSitePreferences.shared.values(for: browser.selectedPage?.url)
    }

    var body: some View {
        Menu {
            if browser.selectedTab?.mode == .normal, !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID),
               MobileSitePreferences.shared.originLabel(for: browser.selectedPage?.url) != nil {
                if let origin = MobileSitePreferences.shared.originLabel(for: browser.selectedPage?.url) {
                    Text(origin).font(.caption).foregroundStyle(.secondary)
                }
                Menu {
                    Button { changeZoom(-10) } label: {
                        Label(CompanionL10n.string("browser.text_smaller", fallback: "Smaller Text"), systemImage: "minus")
                    }
                    Button { changeZoom(10) } label: {
                        Label(CompanionL10n.string("browser.text_larger", fallback: "Larger Text"), systemImage: "plus")
                    }
                    Button(CompanionL10n.string("browser.zoom.reset", fallback: "Reset Zoom")) {
                        Task { _ = await browser.setTextScale(100) }
                    }
                } label: {
                    Label(CompanionL10n.format("browser.zoom.value", fallback: "Zoom · %d%%", values.zoom), systemImage: "textformat.size")
                }

                Toggle(isOn: Binding(
                    get: { values.cameraBlocked },
                    set: { MobileSitePreferences.shared.setCameraBlocked($0, for: browser.selectedPage?.url) }
                )) {
                    Label(CompanionL10n.string("browser.permission.camera.block", fallback: "Block Camera"), systemImage: "camera")
                }
                Toggle(isOn: Binding(
                    get: { values.microphoneBlocked },
                    set: { MobileSitePreferences.shared.setMicrophoneBlocked($0, for: browser.selectedPage?.url) }
                )) {
                    Label(CompanionL10n.string("browser.permission.microphone.block", fallback: "Block Microphone"), systemImage: "microphone")
                }

            }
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
        .accessibilityIdentifier("browser.actions.page-settings")
    }

    private func changeZoom(_ delta: Int) {
        let zoom = min(MobileSitePreferences.zoomRange.upperBound,
                       max(MobileSitePreferences.zoomRange.lowerBound, values.zoom + delta))
        Task { _ = await browser.setTextScale(zoom) }
    }
}
