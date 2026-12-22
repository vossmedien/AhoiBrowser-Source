import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

/// Presentation of an already scoped favorites projection. The owner captures
/// the expected DATA Context in every callback, revalidates before opening,
/// and reprojects committed preferences or presents an error after mutation.
struct MobileWorkspaceFavoritesSection: View {
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    let workspaceID: WorkspaceID
    let mode: MobileBrowsingMode
    let favoriteNodes: [TreeNode]
    let eligibleNodes: [TreeNode]
    let faviconData: [TreeNodeID: Data]
    let accentTint: Color
    @Binding var isVisible: Bool
    @Binding var bookmarksVisible: Bool
    // Internal so the memberwise initializer used by the mount stays internal.
    @State var addPresented = false
    let onOpen: (TreeNodeID) -> Void
    let onToggle: (TreeNodeID) -> Void
    let onMove: (TreeNodeID, Int) -> Void

    var body: some View {
        if mode == .normal {
            let favorites = visibleFavorites
            Section {
                if isVisible && !favorites.isEmpty {
                    if dynamicTypeSize.isAccessibilitySize {
                        ForEach(Array(favorites.enumerated()), id: \.element.id) { item in
                            favoriteButton(item.element, expanded: true,
                                           canMoveUp: item.offset > 0,
                                           canMoveDown: item.offset + 1 < favorites.count)
                        }
                        addMenu(expanded: true)
                    } else {
                        LazyVGrid(
                            columns: [GridItem(.adaptive(minimum: 52, maximum: 52), spacing: 8)],
                            alignment: .leading,
                            spacing: 8
                        ) {
                            ForEach(Array(favorites.enumerated()), id: \.element.id) { item in
                                favoriteButton(item.element, expanded: false,
                                               canMoveUp: item.offset > 0,
                                               canMoveDown: item.offset + 1 < favorites.count)
                            }
                            addMenu(expanded: false)
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.vertical, 6)
                        .accessibilityIdentifier("browser.favorites.grid")
                    }
                }
            } header: {
                HStack(spacing: 8) {
                    Text(favoritesTitle)
                        .accessibilityAddTraits(.isHeader)
                    Spacer(minLength: 4)
                    if isVisible && favorites.isEmpty { addMenu(expanded: false) }
                    Menu {
                        Toggle(isOn: $isVisible) {
                            Label(CompanionL10n.string("browser.favorites.show", fallback: "Show favorites"),
                                  systemImage: "star")
                        }
                        .accessibilityIdentifier("browser.favorites.visibility")
                        Toggle(isOn: $bookmarksVisible) {
                            Label(CompanionL10n.string("browser.sidebar.bookmarks.show", fallback: "Show bookmarks"),
                                  systemImage: "bookmark")
                        }
                        .accessibilityIdentifier("browser.bookmarks.visibility")
                    } label: {
                        Image(systemName: "ellipsis")
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .accessibilityLabel(CompanionL10n.string(
                        "browser.favorites.options", fallback: "Favorites and bookmarks"
                    ))
                    .hoverEffect(.highlight)
                    .accessibilityIdentifier("browser.favorites.options")
                }
                .textCase(nil)
            }
            .listRowBackground(Color.clear)
            .tint(accentTint)
        }
    }

    private func favoriteButton(
        _ node: TreeNode, expanded: Bool, canMoveUp: Bool, canMoveDown: Bool
    ) -> some View {
        Button { onOpen(node.id) } label: {
            if expanded {
                HStack(spacing: 10) {
                    icon(node)
                        .frame(width: 44, height: 44)
                    VStack(alignment: .leading, spacing: 3) {
                        Text(title(node))
                            .fixedSize(horizontal: false, vertical: true)
                        if let host = node.url.flatMap(URL.init(string:))?.host() {
                            Text(host)
                                .font(.caption)
                                .foregroundStyle(.secondary)
                                .lineLimit(2)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .padding(.vertical, 6)
                .contentShape(Rectangle())
            } else {
                icon(node)
                    .frame(width: 52, height: 52)
                    .background(accentTint.opacity(0.10), in: RoundedRectangle(cornerRadius: 12))
                    .contentShape(RoundedRectangle(cornerRadius: 12))
            }
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .accessibilityLabel(title(node))
        .accessibilityIdentifier("browser.favorites.node.\(node.id.rawValue.uuidString.lowercased())")
        .contextMenu { favoriteActions(node, canMoveUp: canMoveUp, canMoveDown: canMoveDown) }
        .accessibilityActions { favoriteActions(node, canMoveUp: canMoveUp, canMoveDown: canMoveDown) }
    }

    @ViewBuilder
    private func favoriteActions(_ node: TreeNode, canMoveUp: Bool, canMoveDown: Bool) -> some View {
        if canMoveUp {
            Button { onMove(node.id, -1) } label: {
                Label(CompanionL10n.string("tree.move_up", fallback: "Move up"), systemImage: "arrow.up")
            }
        }
        if canMoveDown {
            Button { onMove(node.id, 1) } label: {
                Label(CompanionL10n.string("tree.move_down", fallback: "Move down"), systemImage: "arrow.down")
            }
        }
        Button { onToggle(node.id) } label: {
            Label(
                CompanionL10n.string("browser.favorites.remove", fallback: "Remove from favorites"),
                systemImage: "star.slash"
            )
        }
    }

    /// A Button with a popover rather than a Menu: inside the sidebar List a
    /// Menu reports the whole row as its frame while only its tile responds,
    /// so a tap on its reported centre (XCUI, VoiceOver) opened nothing.
    private func addMenu(expanded: Bool) -> some View {
        Button { addPresented = true } label: {
            if expanded {
                Label(addTitle, systemImage: "plus")
                    .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                    .contentShape(Rectangle())
            } else {
                Image(systemName: "plus")
                    .frame(width: 44, height: 44)
                    .background(accentTint.opacity(0.06), in: RoundedRectangle(cornerRadius: 12))
                    .contentShape(RoundedRectangle(cornerRadius: 12))
            }
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .disabled(addCandidates.isEmpty)
        .accessibilityLabel(addTitle)
        .accessibilityIdentifier("browser.favorites.add")
        .popover(isPresented: $addPresented) {
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    ForEach(addCandidates) { node in
                        Button {
                            addPresented = false
                            onToggle(node.id)
                        } label: {
                            Label(title(node), systemImage: "star")
                                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                                .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .hoverEffect(.highlight)
                        .padding(.horizontal, 16)
                        .accessibilityIdentifier("browser.favorites.add.\(node.id.rawValue.uuidString.lowercased())")
                    }
                }
                .padding(.vertical, 8)
            }
            .frame(minWidth: 260, maxHeight: 440)
            .presentationCompactAdaptation(.popover)
        }
    }

    @ViewBuilder
    private func icon(_ node: TreeNode) -> some View {
        Group {
            if let data = faviconData[node.id], let image = UIImage(data: data) {
                Image(uiImage: image)
                    .resizable()
                    .scaledToFit()
                    .frame(width: 28, height: 28)
                    .clipShape(RoundedRectangle(cornerRadius: 6))
            } else if !node.icon.isEmpty {
                Text(node.icon).font(.system(size: 24)).lineLimit(1)
            } else {
                MobileSiteIconView(pageURL: node.url, size: 28, cornerRadius: 6) {
                    Image(systemName: "globe").font(.system(size: 24)).foregroundStyle(accentTint)
                }
            }
        }
        .accessibilityHidden(true)
    }

    private var visibleFavorites: [TreeNode] { favoriteNodes.filter(isEligible) }
    private var addCandidates: [TreeNode] {
        let ids = Set(visibleFavorites.map(\.id))
        return eligibleNodes.filter { isEligible($0) && !ids.contains($0.id) }
    }
    private func isEligible(_ node: TreeNode) -> Bool {
        node.workspaceID == workspaceID && node.kind == .savedPage &&
            !node.isDeleted && !node.isTemporary
    }
    private func title(_ node: TreeNode) -> String { node.title.isEmpty ? (node.url ?? favoritesTitle) : node.title }
    private var favoritesTitle: String { CompanionL10n.string("browser.favorites.title", fallback: "Favorites") }
    private var addTitle: String { CompanionL10n.string("browser.favorites.add", fallback: "Add favorite") }
}
