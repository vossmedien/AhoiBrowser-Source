import Foundation
import SwiftUI
import AhoiCloudKitSpike

// Tab overview additions from the design draft
// docs/design/ios-2026-11-16-tab-uebersicht-archiv-split (#35, #78 K6, #34).

/// A muted tab shows a muted speaker in its row; tapping it turns the sound
/// back on (#78 K6).
struct MobileTabMuteIndicator: View {
    @ObservedObject var browser: MobileBrowserController
    let tab: MobileTabRecord

    var body: some View {
        if browser.isTabMuted(tab.id) {
            Button {
                browser.setTabMuted(tab.id, false)
            } label: {
                Image(systemName: "speaker.slash.fill")
                    .foregroundStyle(.tint)
                    .frame(width: 44, height: 44)
                    .contentShape(Rectangle())
            }
            .buttonStyle(.borderless)
            .accessibilityLabel(CompanionL10n.format(
                "browser.tab.unmute_named", fallback: "Turn on sound for %@", tab.displayTitle))
            .accessibilityIdentifier("browser.tab-mute.\(tab.id.uuidString.lowercased())")
        }
    }
}

/// Context-menu entry of a tab row: mute or unmute this tab.
struct MobileTabMuteMenuItem: View {
    @ObservedObject var browser: MobileBrowserController
    let tab: MobileTabRecord

    var body: some View {
        let muted = browser.isTabMuted(tab.id)
        Button {
            browser.setTabMuted(tab.id, !muted)
        } label: {
            Label(
                muted
                    ? CompanionL10n.string("browser.tab.unmute", fallback: "Turn On Sound")
                    : CompanionL10n.string("browser.tab.mute", fallback: "Mute"),
                systemImage: muted ? "speaker.wave.2" : "speaker.slash"
            )
        }
        .accessibilityIdentifier("browser.tab-mute-toggle.\(tab.id.uuidString.lowercased())")
    }
}

/// Marks a tab that belongs to a split synced from the Mac (#34). On the
/// iPhone the split stays a group of tabs; the symbol shows the grouping.
struct MobileTabSplitBadge: View {
    let isSplitMember: Bool

    var body: some View {
        if isSplitMember {
            Image(systemName: "rectangle.split.2x1")
                .font(.caption)
                .foregroundStyle(.secondary)
                .accessibilityLabel(CompanionL10n.string("browser.split.member", fallback: "Part of a split"))
        }
    }
}

/// "Archive" section at the end of the overview (#35): newest first, with
/// "Restore" that opens the tab again.
struct MobileTabArchiveSection: View {
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    let onRestore: () -> Void
    static let visibleLimit = 20

    var body: some View {
        let entries = Array(companionModel.snapshot.openArchiveEntries.prefix(Self.visibleLimit))
        if !entries.isEmpty {
            Section {
                ForEach(entries) { entry in row(entry) }
            } header: {
                Text(CompanionL10n.string("browser.archive.title", fallback: "Archive"))
                    .accessibilityIdentifier("browser.archive.title")
            } footer: {
                Text(CompanionL10n.string(
                    "browser.archive.footer",
                    fallback: "Unused temporary tabs move here by their workspace's rule, as on the Mac."))
            }
        }
    }

    private func row(_ entry: TabArchiveEntryRecord) -> some View {
        let page = entry.snapshot.pages.first
        let workspace = companionModel.snapshot.visibleWorkspaces
            .first { $0.id == entry.snapshot.workspaceID }?.name
        let archivedAt = Date(timeIntervalSince1970: Double(
            entry.archivedAtWindowsMicroseconds - LocalFirstRepository.windowsToUnixMicroseconds) / 1_000_000)
        let when = RelativeDateTimeFormatter().localizedString(for: archivedAt, relativeTo: Date())
        return HStack(spacing: 10) {
            Image(systemName: entry.snapshot.split == nil ? "archivebox" : "rectangle.split.2x1")
                .frame(width: 24, height: 24)
                .foregroundStyle(.secondary)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(page?.title.isEmpty == false ? page!.title : (page?.target.url ?? ""))
                    .lineLimit(1)
                Text([workspace, when].compactMap { $0 }.joined(separator: " · "))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 4)
            Button(CompanionL10n.string("browser.archive.restore", fallback: "Restore")) {
                Task {
                    if await companionModel.restoreMobileArchive(entry.id, browser: browser) { onRestore() }
                }
            }
            .buttonStyle(.borderless)
            .frame(minHeight: 44)
            // A split archived on the Mac is restored there (split record).
            .disabled(entry.snapshot.split != nil)
            .accessibilityIdentifier("browser.archive.restore.\(entry.id.uuidString.lowercased())")
        }
    }
}

/// "Close All" at the bottom of the overview (#78 K6): after confirmation it
/// closes the temporary tabs; saved tabs stay. The site-group undo offers
/// "Reopen N tabs" afterwards.
struct MobileTabCloseAllBar: View {
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var siteGroups: MobileSiteGroupStore
    @State private var confirming = false

    var body: some View {
        let temporary = browser.normalTabs.filter { !$0.isSaved }
        let saved = browser.normalTabs.count - temporary.count
        HStack {
            Text(CompanionL10n.format(
                browser.normalTabs.count == 1 ? "browser.tabs.count_summary.one" : "browser.tabs.count_summary",
                fallback: "%1$d tabs · %2$d saved",
                browser.normalTabs.count, saved))
                .font(.footnote)
                .foregroundStyle(.secondary)
            Spacer()
            Button(role: .destructive) {
                confirming = true
            } label: {
                Text(CompanionL10n.string("browser.tabs.close_all", fallback: "Close All"))
                    .fontWeight(.semibold)
                    .frame(minHeight: 44)
            }
            .buttonStyle(.bordered)
            .buttonBorderShape(.capsule)
            .disabled(temporary.isEmpty)
            .accessibilityIdentifier("browser.tabs.close-all")
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 8)
        .background(.bar)
        // Its own container: the list's identifier must not replace the
        // identifiers of the bar's controls.
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("browser.tabs.close-all-bar")
        .confirmationDialog(
            CompanionL10n.format(
                temporary.count == 1 ? "browser.tabs.close_all.title.one" : "browser.tabs.close_all.title",
                fallback: "Close %d temporary tabs?", temporary.count),
            isPresented: $confirming,
            titleVisibility: .visible
        ) {
            Button(CompanionL10n.format(
                temporary.count == 1 ? "browser.tabs.close_all.confirm.one" : "browser.tabs.close_all.confirm",
                fallback: "Close %d tabs", temporary.count), role: .destructive) {
                Task {
                    // "Reopen N tabs" is the way back; the last closed member
                    // must not also appear as a single "Reopen" entry.
                    let previousUndo = browser.recentlyClosedTab
                    await siteGroups.closeAll(tabs: temporary, in: browser, model: companionModel)
                    if let undo = browser.recentlyClosedTab, temporary.contains(where: { $0.id == undo.id }) {
                        browser.recentlyClosedTab = previousUndo
                    }
                }
            }
            .accessibilityIdentifier("browser.tabs.close-all.confirm")
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
        } message: {
            Text(CompanionL10n.string(
                "browser.tabs.close_all.message",
                fallback: "Saved tabs stay open. “Reopen” brings the closed tabs back."))
        }
    }
}
