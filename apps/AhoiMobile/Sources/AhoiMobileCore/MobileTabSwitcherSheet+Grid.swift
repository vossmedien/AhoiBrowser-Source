import Foundation
import SwiftUI

/// The visual P7 overview. Editing and VoiceOver deliberately keep the List
/// presentation in `MobileTabSwitcherSheet`, where reordering stays native.
struct MobileTabSwitcherGrid<MenuContent: View>: View {
    let tabs: [MobileTabRecord]
    let selectedTabID: UUID?
    let unreadTabBadgeEnabled: Bool
    let isMuted: (UUID) -> Bool
    let isSplitMember: (MobileTabRecord) -> Bool
    let onSelect: (MobileTabRecord) -> Void
    let onClose: (MobileTabRecord) -> Void
    private let menu: (MobileTabRecord) -> MenuContent

    init(
        tabs: [MobileTabRecord],
        selectedTabID: UUID?,
        unreadTabBadgeEnabled: Bool,
        isMuted: @escaping (UUID) -> Bool,
        isSplitMember: @escaping (MobileTabRecord) -> Bool,
        onSelect: @escaping (MobileTabRecord) -> Void,
        onClose: @escaping (MobileTabRecord) -> Void,
        @ViewBuilder menu: @escaping (MobileTabRecord) -> MenuContent
    ) {
        self.tabs = tabs
        self.selectedTabID = selectedTabID
        self.unreadTabBadgeEnabled = unreadTabBadgeEnabled
        self.isMuted = isMuted
        self.isSplitMember = isSplitMember
        self.onSelect = onSelect
        self.onClose = onClose
        self.menu = menu
    }

    var body: some View {
        LazyVGrid(
            columns: [GridItem(.adaptive(minimum: 150, maximum: 260), spacing: 12)],
            spacing: 12
        ) {
            ForEach(tabs) { tab in
                card(tab)
            }
        }
        .padding(.vertical, 4)
    }

    private func card(_ tab: MobileTabRecord) -> some View {
        let selected = selectedTabID == tab.id
        let tint = tab.mode == .privateBrowsing
            ? MobileBrowserChromeTheme.privateAccent : Color.accentColor
        let unread = unreadTabBadgeEnabled ? tab.unreadTitle : nil
        return Button { onSelect(tab) } label: {
            VStack(alignment: .leading, spacing: 8) {
                preview(tab, tint: tint)
                HStack(alignment: .top, spacing: 7) {
                    MobileSiteIconView(
                        pageURL: tab.url,
                        localData: tab.faviconData,
                        size: 22,
                        cornerRadius: 5
                    )
                    .accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(unread?.title ?? tab.displayTitle)
                            .font(.subheadline.weight(selected ? .semibold : .regular))
                            .lineLimit(2)
                            .multilineTextAlignment(.leading)
                        Text(domain(for: tab))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                    Spacer(minLength: 0)
                    if let unread {
                        MobileUnreadTabBadge(unread: unread, tint: tint)
                    }
                }
            }
            .padding(10)
            .frame(maxWidth: .infinity, minHeight: 190, alignment: .topLeading)
            .background(.thinMaterial, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            .overlay {
                RoundedRectangle(cornerRadius: 16, style: .continuous)
                    .stroke(selected ? tint : .clear, lineWidth: selected ? 2 : 0)
            }
        }
        .buttonStyle(.plain)
        .overlay(alignment: .topTrailing) {
            Button(role: .destructive) { onClose(tab) } label: {
                Image(systemName: "xmark.circle.fill")
                    .font(.title3)
                    .foregroundStyle(.secondary)
                    .frame(width: 44, height: 44)
                    .contentShape(Rectangle())
            }
            .buttonStyle(.borderless)
            .accessibilityLabel(CompanionL10n.format(
                "browser.tab.close_named", fallback: "Close %@", tab.displayTitle
            ))
            .accessibilityIdentifier("browser.tab-close.\(tab.id.uuidString.lowercased())")
        }
        .accessibilityIdentifier("browser.tab-card.\(tab.id.uuidString.lowercased())")
        .accessibilityValue(Text(selected
            ? CompanionL10n.string("browser.tabs.selected", fallback: "Selected") : ""))
        .contextMenu { menu(tab) }
        .simultaneousGesture(
            DragGesture(minimumDistance: 24).onEnded { value in
                guard value.translation.height < -56,
                      abs(value.translation.height) > abs(value.translation.width) else { return }
                onClose(tab)
            }
        )
    }

    @ViewBuilder
    private func preview(_ tab: MobileTabRecord, tint: Color) -> some View {
        if tab.mode == .privateBrowsing {
            VStack(spacing: 8) {
                Image(systemName: "hand.raised.fill")
                    .font(.title2)
                Text(CompanionL10n.string("browser.tabs.private", fallback: "Private"))
                    .font(.caption)
            }
            .foregroundStyle(MobileBrowserChromeTheme.privateAccent)
            .frame(maxWidth: .infinity, minHeight: 112)
            .background(tint.opacity(0.10), in: RoundedRectangle(cornerRadius: 10))
            .accessibilityHidden(true)
        } else {
            VStack(alignment: .leading, spacing: 8) {
                HStack {
                    Capsule().fill(tint.opacity(0.75)).frame(width: 44, height: 7)
                    Spacer()
                    if isMuted(tab.id) {
                        Image(systemName: "speaker.slash.fill")
                            .foregroundStyle(.secondary)
                    }
                    if tab.isSaved {
                        Image(systemName: "bookmark.fill").foregroundStyle(tint)
                    }
                    MobileTabSplitBadge(isSplitMember: isSplitMember(tab))
                }
                RoundedRectangle(cornerRadius: 4)
                    .fill(tint.opacity(0.16))
                    .frame(maxWidth: .infinity, minHeight: 42)
                Capsule().fill(.secondary.opacity(0.22)).frame(height: 6)
                Capsule().fill(.secondary.opacity(0.16)).frame(width: 92, height: 6)
            }
            .padding(12)
            .frame(maxWidth: .infinity, minHeight: 112, alignment: .topLeading)
            .background(.quaternary, in: RoundedRectangle(cornerRadius: 10))
            .accessibilityHidden(true)
        }
    }

    private func domain(for tab: MobileTabRecord) -> String {
        guard let url = tab.url, let host = URL(string: url)?.host else {
            return CompanionL10n.string("browser.new_tab", fallback: "New tab")
        }
        return host
    }
}
