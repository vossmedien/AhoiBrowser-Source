import SwiftUI
import WebKit

// The two tile rows on top of the page menu: the open page (board V06) and the
// app itself.
extension MobileBrowserActionsSheet {
    private func tileGrid<Content: View>(count: Int = 3, @ViewBuilder content: () -> Content) -> some View {
        LazyVGrid(
            columns: tileColumns(count: count),
            spacing: 10,
            content: content
        )
        .padding(.vertical, 2)
    }

    // Forward is conditional. Four buttons fill two balanced rows.
    private func tileColumns(count: Int) -> [GridItem] {
        let columns = dynamicTypeSize.isAccessibilitySize ? 1 : (count == 4 ? 2 : 3)
        return Array(repeating: GridItem(.flexible(minimum: 0), spacing: 10), count: columns)
    }

    /// Share, Save, Reader and Forward for the open page (board V06).
    func pageTiles(page: WebPage, pageURL: URL) -> some View {
        let canGoForward = !page.backForwardList.forwardList.isEmpty
        return tileGrid(count: canGoForward ? 4 : 3) {
            ShareLink(
                item: MobilePageLink.withoutTrackingParameters(pageURL),
                preview: SharePreview(page.title.isEmpty ? "AhoiBrowser" : page.title)
            ) {
                actionTileLabel(
                    title: CompanionL10n.string("action.share", fallback: "Share"),
                    systemImage: "square.and.arrow.up"
                )
            }
            .buttonStyle(MobileChromeButtonStyle())
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.actions.share")

            // Private pages are saved from a normal Workspace only.
            actionTile(
                title: CompanionL10n.string("action.save", fallback: "Save"),
                systemImage: "bookmark",
                isEnabled: browser.selectedTab?.mode == .normal && browser.selectedTab?.url != nil,
                action: onSaveBookmark
            )
            .accessibilityLabel(CompanionL10n.string("bookmark.add", fallback: "Add Bookmark"))
            .accessibilityIdentifier("browser.actions.add-bookmark")

            actionTile(
                title: readerLoading
                    ? CompanionL10n.string("browser.reader.preparing", fallback: "Preparing Reader…")
                    : CompanionL10n.string("browser.reader", fallback: "Reader"),
                systemImage: "text.book.closed",
                isEnabled: pageActionsAllowed && !readerLoading && !page.isLoading &&
                    MobilePageLink.safeURL(page.url) != nil,
                action: openReader
            )
            .accessibilityIdentifier("browser.actions.reader")

            if canGoForward {
                actionTile(title: CompanionL10n.string("browser.forward", fallback: "Forward"),
                           systemImage: "chevron.forward") {
                    browser.goForward()
                    isPresented = false
                }
                .accessibilityIdentifier("browser.actions.forward")
            }
        }
    }

    var appTiles: some View {
        tileGrid {
            actionTile(
                title: CompanionL10n.string("browser.new_tab", fallback: "New tab"),
                systemImage: "plus"
            ) {
                onCreateTab(.normal)
            }
            .accessibilityIdentifier("browser.actions.new-tab")

            actionTile(
                title: CompanionL10n.string("browser.tabs.private", fallback: "Private"),
                systemImage: "hand.raised.fill"
            ) {
                onCreateTab(.privateBrowsing)
            }
            .accessibilityLabel(CompanionL10n.string("browser.new_private_tab", fallback: "New private tab"))
            .accessibilityIdentifier("browser.new-private-tab")

            actionTile(
                title: CompanionL10n.string("library.title", fallback: "Library"),
                systemImage: "book"
            ) {
                onPresentLibrary()
            }
            .accessibilityIdentifier("browser.actions.workspaces")
        }
    }

    private func actionTile(
        title: String,
        systemImage: String,
        isEnabled: Bool = true,
        action: @escaping @MainActor () -> Void
    ) -> some View {
        Button(action: action) {
            actionTileLabel(title: title, systemImage: systemImage)
                .opacity(isEnabled ? 1 : 0.4)
        }
        .buttonStyle(MobileChromeButtonStyle())
        .disabled(!isEnabled)
        .hoverEffect(.highlight)
    }

    private func actionTileLabel(title: String, systemImage: String) -> some View {
        VStack(spacing: 7) {
            Image(systemName: systemImage)
                .font(.title3.weight(.semibold))
                .foregroundStyle(MobileBrowserChromeTheme.lagoon)
                .frame(height: 24)
            Text(title)
                .font(.caption.weight(.semibold))
                .multilineTextAlignment(.center)
                .lineLimit(dynamicTypeSize.isAccessibilitySize ? nil : 2)
        }
        .frame(
            maxWidth: .infinity,
            minHeight: dynamicTypeSize.isAccessibilitySize ? 92 : 74
        )
        .padding(.horizontal, 8)
        .background(Color(uiColor: .secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay {
            RoundedRectangle(cornerRadius: 16, style: .continuous)
                .stroke(MobileBrowserChromeTheme.lagoon.opacity(0.10), lineWidth: 1)
        }
        .contentShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }
}
