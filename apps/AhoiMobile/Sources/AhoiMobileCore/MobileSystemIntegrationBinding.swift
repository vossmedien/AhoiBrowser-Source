import CoreSpotlight
import Foundation
import SwiftUI
import AhoiCloudKitSpike

/// The iOS sender of Handoff for the active tab (#69 K4). The Mac counterpart
/// (K5, `overlay/chromium/`) declares the same activity type; until then the
/// Mac opens `webpageURL` in its default browser.
///
/// Contract, version 1:
/// - `activityType`: `example.ahoibrowser.handoff.tab`
/// - `webpageURL`: the tab's HTTP(S) URL
/// - `userInfo`: `v` (Int, 1), `url` (String, same as `webpageURL`),
///   `title` (String, at most 200 characters), and `workspaceID`
///   (lowercase UUID String) when the tab belongs to a Workspace.
/// - Only the selected normal tab outside fully separated Workspaces;
///   private tabs are never advertised. Not eligible for search or prediction.
public enum MobileSystemHandoff {
    public static let activityType = "example.ahoibrowser.handoff.tab"
    public static let contractVersion = 1

    static func configure(_ activity: NSUserActivity, tab: MobileTabRecord, url: URL) {
        let title = AhoiSystemAppGroup.clipped(tab.displayTitle, limit: 200)
        var info: [String: Any] = ["v": contractVersion, "url": url.absoluteString, "title": title]
        if let workspaceID = tab.workspaceID {
            info["workspaceID"] = workspaceID.rawValue.uuidString.lowercased()
        }
        activity.title = title
        activity.webpageURL = url
        activity.userInfo = info
        activity.requiredUserInfoKeys = ["v", "url"]
        activity.isEligibleForHandoff = true
        activity.isEligibleForSearch = false
        activity.isEligibleForPublicIndexing = false
        activity.isEligibleForPrediction = false
    }
}

/// Connects the root view to the system surfaces of #69 and #76.
struct MobileSystemIntegrationBinding: ViewModifier {
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var model: CompanionAppModel
    @ObservedObject private var requests = MobileSystemRequestCenter.shared
    @Environment(\.scenePhase) private var scenePhase
    @State private var publisher: MobileSystemPublisher?
    @State private var publishGeneration: UInt64 = 0
    /// The session and the companion state have loaded (root view task).
    let ready: Bool
    let enabled: Bool
    let searchTemplate: String
    let openSharedPage: (TreeNodeID) -> Void
    /// Called after something opened, to leave overlays and reconcile tabs.
    let didOpen: () -> Void

    func body(content: Content) -> some View {
        content
            .onChange(of: ready) { _, _ in handlePending(); republish() }
            .onChange(of: scenePhase) { _, _ in handlePending(); republish() }
            .onChange(of: requests.pending) { _, _ in handlePending() }
            .onChange(of: browser.tabs) { _, _ in republish() }
            .onChange(of: model.snapshot.bookmarks) { _, _ in republish() }
            .onChange(of: model.snapshot.workspaces) { _, _ in republish() }
            .onChange(of: model.snapshot.treeNodes) { _, _ in republish() }
            // The Mac's rules follow sync and the sharing choice (#36).
            .onChange(of: model.snapshot.productRecords.permittedSettings) { _, _ in refreshLinkRouting() }
            .onChange(of: model.snapshot.workspaces) { _, _ in refreshLinkRouting() }
            .onChange(of: model.isBrowserSettingsSyncEnabled) { _, _ in refreshLinkRouting() }
            .task(id: publishGeneration) {
                guard ready, enabled else { return }
                // Coalesce bursts (a page load changes title and URL in turn).
                try? await Task.sleep(for: .seconds(scenePhase == .active ? 1.5 : 0))
                guard !Task.isCancelled else { return }
                await publish()
            }
            .userActivity(MobileSystemHandoff.activityType, isActive: handoff != nil) { activity in
                guard let handoff else { return }
                MobileSystemHandoff.configure(activity, tab: handoff.tab, url: handoff.url)
            }
            .onContinueUserActivity(CSSearchableItemActionType) { activity in
                guard let identifier = activity.userInfo?[CSSearchableItemActivityIdentifier] as? String
                else { return }
                requests.submit(.spotlight(identifier: identifier))
            }
    }

    private var handoff: (tab: MobileTabRecord, url: URL)? {
        guard enabled, ready, scenePhase == .active else { return nil }
        return MobileSystemProjection.handoffTab(
            selected: browser.selectedTab, isSeparated: browser.isSeparatedWorkspace
        )
    }

    private func refreshLinkRouting() {
        browser.linkRouting = model.sharedLinkRouting?.source
    }

    private func republish() {
        publishGeneration &+= 1
    }

    private func publish() async {
        let publisher = self.publisher ?? MobileSystemPublisher()
        if self.publisher == nil { self.publisher = publisher }
        let isSeparated = browser.isSeparatedWorkspace
        let entries = MobileSystemProjection.spotlightEntries(
            bookmarks: model.snapshot.visibleBookmarks, tabs: browser.tabs, isSeparated: isSeparated
        )
        let excerpt = MobileSystemProjection.excerpt(
            snapshot: model.snapshot, defaults: model.defaults,
            lastWorkspaceID: browser.lastActiveNormalWorkspaceID, isSeparated: isSeparated
        )
        await publisher.publish(spotlight: entries, excerpt: excerpt)
    }

    /// Opens shared links and system requests once the session is loaded and
    /// the scene is in front. Every path opens a normal tab.
    private func handlePending() {
        guard ready, enabled, scenePhase == .active else { return }
        var opened = false
        if let containerURL = AhoiSystemAppGroup.containerURL() {
            for entry in AhoiShareInbox(containerURL: containerURL).drain() {
                opened = browser.openSystemURL(entry.url) != nil || opened
            }
        }
        for request in requests.takeAll() {
            opened = handle(request) || opened
        }
        if opened {
            didOpen()
            republish()
        }
    }

    private func handle(_ request: MobileSystemRequestCenter.Request) -> Bool {
        switch request {
        case let .search(query):
            guard let url = try? MobileBrowserInputRouter.resolve(query, searchTemplate: searchTemplate)
            else { return false }
            return browser.openSystemURL(url) != nil
        case let .favorite(nodeID, workspaceID):
            let workspace = WorkspaceID(rawValue: workspaceID)
            let node = TreeNodeID(rawValue: nodeID)
            guard !browser.isSeparatedWorkspace(workspace),
                  model.snapshot.visibleWorkspaces.contains(where: { $0.id == workspace }) else { return false }
            // Re-resolve against the current favorites: the widget may show
            // an older excerpt than the library.
            let context = MobileWorkspaceFavorites.Context(namespace: .main, workspaceID: workspace, mode: .normal)
            let nodes = model.snapshot.presentedTreeNodes
            let favorites = MobileWorkspaceFavorites(defaults: model.defaults) { (context, nodes) }
            guard (try? favorites.resolvedNodes(in: context))?.contains(where: { $0.id == node }) == true
            else { return false }
            openSharedPage(node)
            return browser.selectedTab?.treeNodeID == node
        case let .spotlight(identifier):
            guard let (kind, id) = MobileSpotlightEntry.parse(identifier) else { return false }
            switch kind {
            case .bookmark:
                guard let bookmark = model.snapshot.visibleBookmarks.first(where: {
                    $0.id.rawValue == id && $0.kind == .url
                }), let url = URL(string: bookmark.url) else { return false }
                return browser.openSystemURL(url) != nil
            case .tab:
                return browser.selectNormalTabFromSystem(id)
            }
        }
    }
}

extension View {
    func mobileSystemIntegration(
        browser: MobileBrowserController,
        model: CompanionAppModel,
        ready: Bool,
        enabled: Bool,
        searchTemplate: String,
        openSharedPage: @escaping (TreeNodeID) -> Void,
        didOpen: @escaping () -> Void
    ) -> some View {
        modifier(MobileSystemIntegrationBinding(
            browser: browser, model: model, ready: ready, enabled: enabled,
            searchTemplate: searchTemplate, openSharedPage: openSharedPage, didOpen: didOpen
        ))
    }
}
