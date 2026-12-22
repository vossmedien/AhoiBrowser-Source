import Foundation
import SwiftUI
import AhoiCloudKitSpike

/// Root-side consumer of `MobileWorkspaceFavorites` for the regular-width
/// sidebar. It supplies the injected app/development defaults and a fresh main
/// namespace projection; separated Workspaces and private browsing yield no
/// context, so nothing falls back to main data. Every callback captures the
/// rendered Context and DATA revalidates it against the current projection.
/// One projection determines whether to show saved pages and which live
/// tabs still need their own row. A failed call is reported through
/// `failure`; the host presents it outside the List content (`favoritesFailureAlert`).
struct MobileSidebarFavoritesMount<Bookmarks: View>: View {
    @ObservedObject private var model: CompanionAppModel
    @ObservedObject private var browser: MobileBrowserController
    @State private var revision = 0
    @Binding private var failure: MobileWorkspaceFavorites.Failure?

    private let accentTint: Color
    private let showsEmptyFavorites: Bool
    private let onOpenTreeNode: (TreeNodeID) -> Void
    private let enabled: Bool
    private let content: (Bool) -> Bookmarks

    init(
        model: CompanionAppModel,
        browser: MobileBrowserController,
        accentTint: Color,
        enabled: Bool = true,
        showsEmptyFavorites: Bool = true,
        failure: Binding<MobileWorkspaceFavorites.Failure?>,
        onOpenTreeNode: @escaping (TreeNodeID) -> Void,
        @ViewBuilder content: @escaping (Bool) -> Bookmarks
    ) {
        self.model = model
        self.browser = browser
        self._failure = failure
        self.accentTint = accentTint
        self.showsEmptyFavorites = showsEmptyFavorites
        self.onOpenTreeNode = onOpenTreeNode
        self.enabled = enabled
        self.content = content
    }

    var body: some View {
        // DATA publishes no observation; `revision` reprojects after a call.
        let _ = revision
        let favorites = api
        Group {
            if !enabled {
                content(false)
            } else if let context = Self.currentContent(model: model, browser: browser)?.context {
                switch Self.project(favorites, in: context) {
                case .success(let projection):
                    if showsEmptyFavorites || !projection.eligible.isEmpty || !projection.favorites.isEmpty {
                        MobileWorkspaceFavoritesSection(
                            workspaceID: context.workspaceID,
                            mode: context.mode,
                            favoriteNodes: projection.favorites,
                            eligibleNodes: projection.eligible,
                            faviconData: faviconData,
                            accentTint: accentTint,
                            isVisible: visibility(.favorites, projection.favoritesVisible, favorites, context),
                            bookmarksVisible: visibility(.bookmarks, projection.bookmarksVisible, favorites, context),
                            onOpen: { open($0, favorites, context) },
                            onToggle: { toggle($0, favorites, context) },
                            onMove: { id, offset in perform { try favorites.move(id, by: offset, in: context) } }
                        )
                    }
                    content(projection.bookmarksVisible)
                case .failure:
                    // Damaged stored preferences stay untouched; reads fail closed.
                    Section {
                        Label(CompanionL10n.string(
                            "browser.favorites.unavailable",
                            fallback: "Favorites could not be loaded. Stored settings were not changed."
                        ), systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .accessibilityIdentifier("browser.favorites.unavailable")
                    }
                    content(true)
                }
            } else {
                content(true)
            }
        }
    }

    private struct Projection {
        let favorites: [TreeNode]
        let eligible: [TreeNode]
        let favoritesVisible: Bool
        let bookmarksVisible: Bool
    }

    private var api: MobileWorkspaceFavorites {
        MobileWorkspaceFavorites(defaults: model.defaults) { [model, browser] in
            Self.currentContent(model: model, browser: browser)
        }
    }

    /// The selected normal tab's main-namespace Workspace, or nil. Separated
    /// Workspaces are rejected here; their own repository is not mounted yet.
    static func currentContent(
        model: CompanionAppModel,
        browser: MobileBrowserController
    ) -> (context: MobileWorkspaceFavorites.Context, nodes: [TreeNode])? {
        guard let tab = browser.selectedTab, tab.mode == .normal,
              let workspaceID = tab.workspaceID,
              !browser.isSeparatedWorkspace(workspaceID),
              model.snapshot.visibleWorkspaces.contains(where: { $0.id == workspaceID }) else {
            return nil
        }
        let context = MobileWorkspaceFavorites.Context(
            namespace: .main, workspaceID: workspaceID, mode: .normal
        )
        return (context, model.snapshot.presentedTreeNodes)
    }

    private static func project(
        _ favorites: MobileWorkspaceFavorites,
        in context: MobileWorkspaceFavorites.Context
    ) -> Result<Projection, MobileWorkspaceFavorites.Failure> {
        do {
            return .success(Projection(
                favorites: try favorites.resolvedNodes(in: context),
                eligible: favorites.eligibleNodes(in: context),
                favoritesVisible: try favorites.isVisible(.favorites, in: context),
                bookmarksVisible: try favorites.isVisible(.bookmarks, in: context)
            ))
        } catch let failure as MobileWorkspaceFavorites.Failure {
            return .failure(failure)
        } catch {
            return .failure(.invalidPreferences)
        }
    }

    private var faviconData: [TreeNodeID: Data] {
        var result: [TreeNodeID: Data] = [:]
        for tab in browser.normalTabs {
            if let id = tab.treeNodeID, let data = tab.faviconData { result[id] = data }
        }
        return result
    }

    /// Reads committed state; a rejected write keeps it and shows the error.
    private func visibility(
        _ section: MobileWorkspaceFavorites.Section,
        _ committed: Bool,
        _ favorites: MobileWorkspaceFavorites,
        _ context: MobileWorkspaceFavorites.Context
    ) -> Binding<Bool> {
        Binding(get: { committed }, set: { value in
            perform { try favorites.setVisible(value, section: section, in: context) }
        })
    }

    private func toggle(
        _ id: TreeNodeID,
        _ favorites: MobileWorkspaceFavorites,
        _ context: MobileWorkspaceFavorites.Context
    ) {
        perform {
            if try favorites.referenceIDs(in: context).contains(id) {
                try favorites.remove(id, in: context)
            } else {
                try favorites.add(id, in: context)
            }
        }
    }

    /// Re-resolve at activation, then use the existing open-by-ID route.
    private func open(
        _ id: TreeNodeID,
        _ favorites: MobileWorkspaceFavorites,
        _ context: MobileWorkspaceFavorites.Context
    ) {
        perform {
            guard try favorites.resolvedNodes(in: context).contains(where: { $0.id == id }) else {
                throw MobileWorkspaceFavorites.Failure.invalidTarget
            }
            onOpenTreeNode(id)
        }
    }

    private func perform(_ action: () throws -> Void) {
        do {
            try action()
        } catch let error as MobileWorkspaceFavorites.Failure {
            failure = error
        } catch {
            failure = .unavailableContext
        }
        revision &+= 1
    }
}

extension View {
    /// Presents a failed favorites call once, from a host outside the List
    /// content, so it is neither distributed to child Sections nor lost while
    /// no favorites Section is rendered.
    func favoritesFailureAlert(_ failure: Binding<MobileWorkspaceFavorites.Failure?>) -> some View {
        alert(
            CompanionL10n.string("browser.favorites.failed", fallback: "Favorites Not Changed"),
            isPresented: Binding(get: { failure.wrappedValue != nil }, set: { if !$0 { failure.wrappedValue = nil } }),
            presenting: failure.wrappedValue
        ) { _ in
            Button(CompanionL10n.string("action.ok", fallback: "OK"), role: .cancel) {}
        } message: { failure in
            if failure == .invalidPreferences {
                Text(CompanionL10n.string(
                    "browser.favorites.unavailable",
                    fallback: "Favorites could not be loaded. Stored settings were not changed."
                ))
            } else {
                Text(CompanionL10n.string(
                    "browser.favorites.failed.message",
                    fallback: "The workspace or page changed. Favorites were reloaded."
                ))
            }
        }
    }
}
