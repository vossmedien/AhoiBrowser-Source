import SwiftUI
import WebKit

// The two tile rows on top of the page menu: the open page (board V06) and the
// app itself.
extension MobileBrowserActionsSheet {
    private func tileGrid<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        LazyVGrid(
            columns: [GridItem(
                .adaptive(
                    minimum: dynamicTypeSize.isAccessibilitySize ? 140 : 78,
                    maximum: dynamicTypeSize.isAccessibilitySize ? 220 : 160
                ),
                spacing: 10
            )],
            spacing: 10,
            content: content
        )
        .padding(.vertical, 4)
    }

    /// Share, Save, Reader and Forward for the open page (board V06).
    func pageTiles(page: WebPage, pageURL: URL) -> some View {
        tileGrid {
            ShareLink(
                item: MobilePageLink.withoutTrackingParameters(pageURL),
                preview: SharePreview(page.title.isEmpty ? "AhoiBrowser" : page.title)
            ) {
                actionTileLabel(
                    title: CompanionL10n.string("action.share", fallback: "Share"),
                    systemImage: "square.and.arrow.up"
                )
            }
            .buttonStyle(.plain)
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

            actionTile(
                title: CompanionL10n.string("browser.forward", fallback: "Forward"),
                systemImage: "chevron.forward",
                isEnabled: !page.backForwardList.forwardList.isEmpty
            ) {
                browser.goForward()
                isPresented = false
            }
            .accessibilityIdentifier("browser.actions.forward")
        }
    }

    var appTiles: some View {
        tileGrid {
            actionTile(
                title: CompanionL10n.string("browser.new_tab", fallback: "New tab"),
                systemImage: "plus"
            ) {
                _ = browser.createTab()
                isPresented = false
            }
            .accessibilityIdentifier("browser.actions.new-tab")

            actionTile(
                title: CompanionL10n.string("browser.new_private_tab", fallback: "Private tab"),
                systemImage: "hand.raised.fill"
            ) {
                _ = browser.createTab(mode: .privateBrowsing)
                isPresented = false
            }
            .accessibilityIdentifier("browser.new-private-tab")

            actionTile(
                title: CompanionL10n.string("root.workspaces", fallback: "Workspaces"),
                systemImage: "square.grid.2x2"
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
        .buttonStyle(.plain)
        .disabled(!isEnabled)
        .hoverEffect(.highlight)
    }

    private func actionTileLabel(title: String, systemImage: String) -> some View {
        VStack(spacing: 8) {
            Image(systemName: systemImage)
                .font(.title3.weight(.semibold))
                .frame(height: 24)
            Text(title)
                .font(.caption.weight(.semibold))
                .multilineTextAlignment(.center)
                .lineLimit(dynamicTypeSize.isAccessibilitySize ? nil : 2)
        }
        .frame(maxWidth: .infinity, minHeight: 78)
        .padding(.horizontal, 6)
        .background(Color(uiColor: .secondarySystemGroupedBackground))
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
        .contentShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }
}
