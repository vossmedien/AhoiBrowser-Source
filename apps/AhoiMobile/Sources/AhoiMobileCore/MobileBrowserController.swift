import Foundation
import SwiftUI
import WebKit
import AhoiCloudKitSpike

public struct MobilePendingExternalOpen: Identifiable, Equatable, Sendable {
    public let id: UUID
    public let url: URL
    public let origin: String
    public let sourceTabID: UUID

    public init(
        id: UUID = UUID(),
        url: URL,
        origin: String,
        sourceTabID: UUID
    ) {
        self.id = id
        self.url = url
        self.origin = origin
        self.sourceTabID = sourceTabID
    }
}

@MainActor
public final class MobileBrowserController: ObservableObject {
    @Published public internal(set) var tabs: [MobileTabRecord] = []
    @Published public var selectedTabID: UUID? {
        didSet {
            guard oldValue != selectedTabID else { return }
            captureTabPreview(oldValue)
            permissionCoordinator.cancelPending(unlessTabID: selectedTabID)
            httpAuthenticationCoordinator.cancelPending(unlessTabID: selectedTabID)
            if pendingExternalOpen?.sourceTabID != selectedTabID {
                pendingExternalOpen = nil
            }
            if let oldValue {
                dialogPresenters[oldValue]?.cancelPending()
                if pendingLink?.sourceTabID == oldValue {
                    pendingLink = nil
                }
                if linkPreview?.link.sourceTabID == oldValue {
                    dismissLinkPreview()
                }
                cancelStagedLinkPreview(sourceTabID: oldValue)
            }
        }
    }
    @Published public internal(set) var lastError: String?
    @Published public internal(set) var recentlyClosedTab: MobileTabRecord?
    @Published public internal(set) var tabFeedback = MobileTabFeedback()
    var recentTabCycler: MobileRecentTabCycler?
    @Published public internal(set) var pendingExternalOpen: MobilePendingExternalOpen?
    @Published public internal(set) var pendingLink: MobilePendingLink?
    @Published var linkPreview: MobileLinkPreviewSession?
    var stagedLinkPreview: MobilePendingLink?
    var stagedLinkPreviewAdoption: MobileLinkPreviewSession?
    var linkPreviewNavigationTask: Task<Void, Never>?
    @Published public internal(set) var pageFailures: [UUID: MobilePageFailureKind] = [:]
    @Published var pageRetryFeedbackTabIDs: Set<UUID> = []
    var pageRetryFeedbackRegistry = MobilePageRetryFeedbackRegistry()

    /// Called with a value copy after state update and persistence scheduling.
    /// The receiver may synchronously reenter this controller.
    public var onSharedTabIntent: (@MainActor (MobileTabRecord, MobileSharedTabIntent) -> Void)?

    public let permissionCoordinator: MobilePermissionCoordinator
    public let httpAuthenticationCoordinator: MobileHTTPAuthenticationCoordinator
    public let downloadCoordinator: MobileDownloadCoordinator
    public let performanceRecorder: MobileBrowserPerformanceRecorder

    private let store: any MobileBrowserSessionStoring
    let saveCoordinator: MobileBrowserSessionSaveCoordinator
    private let storagePreparation: (@Sendable () async throws -> Void)?
    var pages: [UUID: WebPage] = [:]
    var pageTranslations: [UUID: MobilePageTranslation] = [:]
    var dialogPresenters: [UUID: MobileWebDialogPresenter] = [:]
    var linkInteractionCoordinators: [UUID: MobileLinkInteractionCoordinator] = [:]
    var websiteDataStores: [UUID: WKWebsiteDataStore] = [:]
    var privateWebsiteDataStore: WKWebsiteDataStore?
    public private(set) var privateSessionGeneration: UInt64 = 0
    let normalWebsiteDataStore: WKWebsiteDataStore
    let contentBlocker: MobileContentBlocker
    let tabPreviews = MobileTabPreviewStore()
    /// ADR 0011 step 4: pages of a fully separated Workspace use its own
    /// `WKWebsiteDataStore(forIdentifier:)`, never the normal store.
    public let separatedWorkspaceDataStores: MobileSeparatedWorkspaceDataStores?
    /// The Mac's routing of external links (#36); `nil` until iOS has a
    /// source for the settings (#23), and then external links open as before.
    public var linkRouting: MobileLinkRoutingSource?
    private var lastRecordedHistoryURL: [UUID: String] = [:]
    private var desktopSiteTabIDs: Set<UUID> = []
    /// Tabs muted on this device (#78); runtime only, never synchronized.
    @Published public internal(set) var mutedTabIDs: Set<UUID> = []
    var sharedPageSavesInFlight: Set<UUID> = []
    /// #117 K7: tab opened by a link -> the tab that opened it, runtime only.
    var openerTabIDs: [UUID: UUID] = [:]
    var externalOpenDeduplicator: MobileExternalOpenDeduplicator
    var pendingStartupURL: URL?
    var pendingStartupURLWasClaimed = false
    var navigationObservationTasks: [UUID: Task<Void, Never>] = [:]
    var expectedPolicyCancellationTabIDs: Set<UUID> = []
    var faviconFetchInFlight: [UUID: String] = [:]
    var faviconAttemptedDocumentURLs: [UUID: String] = [:]
    var navigationDocumentGenerations: [UUID: UInt64] = [:]
    var sharedNavigationRequests: [UUID: URL] = [:]
    var sharedNavigationGenerations: [UUID: UInt64] = [:]
    var didLoad = false
    // A fallback tab after a failed restore is usable but must never replace
    // an unreadable or newer on-disk session, including on background flush.
    private(set) var sessionWritesEnabled = false
    var sessionRevision: UInt64 = 0
    static let maximumFaviconBytes = MobileTabRecord.maximumFaviconDataBytes
    static let faviconContentWorld = WKContentWorld.world(
        name: "AhoiBrowser.Favicon"
    )
    static let allowedFaviconMIMETypes: Set<String> = [
        "image/avif",
        "image/jpeg",
        "image/png",
        "image/vnd.microsoft.icon",
        "image/webp",
        "image/x-icon",
    ]
#if DEBUG
    var uiTestRetryResponses: [UUID: (request: URLRequest, html: String)] = [:]
#endif

    public init(
        store: any MobileBrowserSessionStoring,
        permissionCoordinator: MobilePermissionCoordinator = MobilePermissionCoordinator(),
        httpAuthenticationCoordinator: MobileHTTPAuthenticationCoordinator = MobileHTTPAuthenticationCoordinator(),
        downloadCoordinator: MobileDownloadCoordinator = MobileDownloadCoordinator(),
        performanceRecorder: MobileBrowserPerformanceRecorder = MobileBrowserPerformanceRecorder(),
        storagePreparation: (@Sendable () async throws -> Void)? = nil,
        startupError: String? = nil,
        externalOpenReceiptURL: URL? = nil,
        normalWebsiteDataStore: WKWebsiteDataStore? = nil,
        separatedWorkspaceDataStores: MobileSeparatedWorkspaceDataStores? = nil
    ) {
        self.store = store
        self.normalWebsiteDataStore = normalWebsiteDataStore ?? .default()
        self.separatedWorkspaceDataStores = separatedWorkspaceDataStores
        self.contentBlocker = MobileContentBlocker()
        self.saveCoordinator = MobileBrowserSessionSaveCoordinator(store: store)
        self.storagePreparation = storagePreparation
        self.permissionCoordinator = permissionCoordinator
        self.httpAuthenticationCoordinator = httpAuthenticationCoordinator
        self.downloadCoordinator = downloadCoordinator
        self.performanceRecorder = performanceRecorder
        self.lastError = startupError
        if let externalOpenReceiptURL {
            self.externalOpenDeduplicator = MobileExternalOpenDeduplicator(
                receiptStore: FileMobileExternalOpenReceiptStore(
                    fileURL: externalOpenReceiptURL
                )
            )
        } else {
            self.externalOpenDeduplicator = MobileExternalOpenDeduplicator()
        }
    }

    public convenience init() {
        self.init(store: InMemoryMobileBrowserSessionStore())
    }

    public var selectedTab: MobileTabRecord? {
        tabs.first { $0.id == selectedTabID }
    }

    public var selectedPage: WebPage? {
        guard let selectedTabID else { return nil }
        return page(for: selectedTabID)
    }

    public var selectedDialogPresenter: MobileWebDialogPresenter? {
        guard let selectedTabID else { return nil }
        return dialogPresenters[selectedTabID]
    }

    var selectedLinkInteractionCoordinator: MobileLinkInteractionCoordinator? {
        guard let selectedTabID else { return nil }
        return linkInteractionCoordinators[selectedTabID]
    }

    public var selectedPageFailure: MobilePageFailureKind? {
        selectedTabID.flatMap { pageFailures[$0] }
    }

    public var normalTabs: [MobileTabRecord] {
        tabs.filter { $0.mode == .normal }
    }

    public var privateTabs: [MobileTabRecord] {
        tabs.filter { $0.mode == .privateBrowsing }
    }

    public func load() async {
        guard !didLoad else { return }
        defer { recordLaunchCompletion() }
        async let downloadRecovery: Void = downloadCoordinator.loadRecoveryState()
        // Compile the bundled rules before creating the first WebPage. A
        // missing or invalid resource leaves blocking unavailable, never half on.
        await contentBlocker.prepare()
        do {
            try await storagePreparation?()
            let snapshot = try await store.load()
            let restoredSnapshot = MobileBrowserSessionSnapshot(
                schemaVersion: snapshot.schemaVersion,
                tabs: snapshot.tabs,
                selectedTabID: snapshot.selectedTabID
            )
            tabs = restoredSnapshot.tabs
            selectedTabID = restoredSnapshot.selectedTabID
            sessionWritesEnabled = true
            didLoad = true
            if tabs.isEmpty {
                _ = createTab(participatesInSharedTabs: false)
            } else if let selectedTabID {
                _ = page(for: selectedTabID)
            }
            lastError = nil
            drainPendingStartupURL()
        } catch {
            tabs = []
            selectedTabID = nil
            didLoad = true
            lastError = MobileBrowserSessionFailurePresentation.restoreMessage
            _ = createTab(participatesInSharedTabs: false)
            drainPendingStartupURL()
        }
        await downloadRecovery
    }

    @discardableResult
    public func createTab(
        url: URL? = nil,
        workspaceID: WorkspaceID? = nil,
        mode: MobileBrowsingMode = .normal,
        select: Bool = true,
        participatesInSharedTabs: Bool = true
    ) -> UUID {
        // A separated Workspace's tabs never enter the main zone's shared tabs.
        let now = Date()
        var record = MobileTabRecord(
            workspaceID: workspaceID,
            url: url?.absoluteString,
            mode: mode,
            participatesInSharedTabs: participatesInSharedTabs &&
                !isSeparatedWorkspace(workspaceID)
        )
        if select {
            // As in select(_:): the tab being left was in use until now, and
            // the new tab is active from the same moment.
            record.lastActiveAt = now
            if let previous = tabs.firstIndex(where: { $0.id == selectedTabID }) {
                tabs[previous].lastActiveAt = now
            }
        }
        tabs.append(record)
        if select { selectedTabID = record.id }
        if let url {
            let page = makePage(tabID: record.id, mode: mode)
            pages[record.id] = page
            observeNavigations(of: page, tabID: record.id)
            prepareExplicitSharedNavigation(tabID: record.id, url: url)
            page.load(url)
        }
        discardInactivePages(keeping: 5)
        persistSoon()
        return record.id
    }

    public func select(_ id: UUID) {
        guard tabs.contains(where: { $0.id == id }) else { return }
        let now = Date()
        if selectedTabID != id {
            tabFeedback.record(.switched)
            // The tab being left was in use until now; its archive age (#35)
            // starts here, not when it was selected.
            if let previous = tabs.firstIndex(where: { $0.id == selectedTabID }) {
                tabs[previous].lastActiveAt = now
            }
        }
        selectedTabID = id
        if let index = tabs.firstIndex(where: { $0.id == id }) {
            tabs[index].lastActiveAt = now
        }
        _ = page(for: id)
        discardInactivePages(keeping: 5)
        persistSoon()
    }

    public func switchSelectedTab(direction: Int) {
        guard direction != 0, let selectedTab else { return }
        let visibleTabs = selectedTab.mode == .privateBrowsing ? privateTabs : normalTabs
        guard visibleTabs.count > 1,
              let currentIndex = visibleTabs.firstIndex(where: { $0.id == selectedTab.id })
        else { return }
        let step = direction < 0 ? -1 : 1
        let targetIndex = (currentIndex + step + visibleTabs.count) % visibleTabs.count
        select(visibleTabs[targetIndex].id)
    }

    public func navigate(
        _ input: String,
        searchTemplate: String = MobileBrowserInputRouter.defaultSearchTemplate
    ) {
        do {
            let url = try MobileBrowserInputRouter.resolve(
                input,
                searchTemplate: searchTemplate
            )
            guard let selectedTabID,
                  let page = page(for: selectedTabID, createIfBlank: true) else { return }
            observeNavigations(of: page, tabID: selectedTabID)
            prepareExplicitSharedNavigation(tabID: selectedTabID, url: url)
            page.load(url)
            updateSelectedMetadata(url: url, title: nil)
            lastError = nil
        } catch {
            lastError = CompanionL10n.string(
                "browser.error.invalid_address",
                fallback: "Enter a valid address or search term."
            )
        }
    }

    public func goBack() {
        guard let selectedTabID, let page = selectedPage,
              let item = page.backForwardList.backList.last else { return }
        observeNavigations(of: page, tabID: selectedTabID)
        prepareExplicitSharedNavigation(tabID: selectedTabID, url: item.url)
        page.load(item)
    }

    public func goForward() {
        guard let selectedTabID, let page = selectedPage,
              let item = page.backForwardList.forwardList.first else { return }
        observeNavigations(of: page, tabID: selectedTabID)
        prepareExplicitSharedNavigation(tabID: selectedTabID, url: item.url)
        page.load(item)
    }

    public func reloadOrStop() {
        guard let selectedTabID, let page = selectedPage else { return }
        observeNavigations(of: page, tabID: selectedTabID)
        if page.isLoading {
            page.stopLoading()
        } else {
            page.reload()
        }
    }

    public func reload() {
        guard let selectedTabID, let page = selectedPage else { return }
        observeNavigations(of: page, tabID: selectedTabID)
        page.reload()
    }

    /// `feedback` is false where nobody closed a tab by hand (sync, a
    /// removed Workspace) and where one gesture closes many tabs.
    public func close(_ id: UUID, feedback: Bool = true) {
        guard let index = tabs.firstIndex(where: { $0.id == id }) else { return }
        let removed = tabs.remove(at: index)
        if feedback { tabFeedback.record(.closed) }
        permissionCoordinator.cancelPending(forTabID: id)
        httpAuthenticationCoordinator.cancelPending(forTabID: id)
        pages.removeValue(forKey: id)
        tabPreviews.remove(id)
        dropPageTranslation(for: id)
        dialogPresenters.removeValue(forKey: id)?.cancelPending()
        linkInteractionCoordinators.removeValue(forKey: id)?.invalidate()
        if pendingLink?.sourceTabID == id { pendingLink = nil }
        if linkPreview?.link.sourceTabID == id { dismissLinkPreview() }
        cancelStagedLinkPreview(sourceTabID: id)
        if pendingExternalOpen?.sourceTabID == id { pendingExternalOpen = nil }
        websiteDataStores.removeValue(forKey: id)
        navigationObservationTasks.removeValue(forKey: id)?.cancel()
        pageFailures.removeValue(forKey: id)
        pageRetryFeedbackTabIDs.remove(id)
        pageRetryFeedbackRegistry.cancel(tabID: id)
        expectedPolicyCancellationTabIDs.remove(id)
        faviconFetchInFlight.removeValue(forKey: id)
        faviconAttemptedDocumentURLs.removeValue(forKey: id)
        navigationDocumentGenerations.removeValue(forKey: id)
        clearSharedNavigation(for: id)
        desktopSiteTabIDs.remove(id)
        mutedTabIDs.remove(id)
        forgetOpener(of: id)
#if DEBUG
        uiTestRetryResponses.removeValue(forKey: id)
#endif
        // Private browsing metadata must not survive tab closure in an undo
        // buffer or appear later in an app-switcher/tab-switcher snapshot.
        recentlyClosedTab = removed.mode == .normal ? removed : nil
        if removed.mode == .privateBrowsing && privateTabs.isEmpty {
            privateSessionGeneration &+= 1
            contentBlocker.endPrivateSession()
            // Closing the final private tab ends that ephemeral session. A
            // replacement private tab receives a fresh non-persistent store.
            privateWebsiteDataStore = nil
            downloadCoordinator.endPrivateSession()
        }
        if selectedTabID == id {
            if tabs.isEmpty {
                selectedTabID = nil
                _ = createTab(mode: removed.mode, participatesInSharedTabs: false)
            } else {
                selectedTabID = tabs[min(index, tabs.count - 1)].id
            }
        }
        recordTabState()
        persistSoon()
    }

    public func isSeparatedWorkspace(_ workspaceID: WorkspaceID?) -> Bool {
        separatedWorkspaceDataStores?.isSeparated(workspaceID?.rawValue) ?? false
    }

    /// Closes every tab of one Workspace, e.g. before its data store is removed.
    public func closeTabs(inWorkspace workspaceID: UUID) {
        for id in tabs.filter({ $0.workspaceID?.rawValue == workspaceID }).map(\.id) {
            close(id, feedback: false)
        }
        // The store goes with its sign-ins; other sites just ask once more.
        httpAuthenticationCoordinator.forgetSignIns()
    }

    public func closeSelectedTab() {
        guard let selectedTabID else { return }
        close(selectedTabID)
    }

    public func toggleDesktopSite() {
        guard let selectedTabID, let page = selectedPage else { return }
        if desktopSiteTabIDs.contains(selectedTabID) {
            desktopSiteTabIDs.remove(selectedTabID)
            page.customUserAgent = nil
        } else {
            desktopSiteTabIDs.insert(selectedTabID)
            page.customUserAgent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) "
                + "AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15"
        }
        observeNavigations(of: page, tabID: selectedTabID)
        page.reload()
    }

    public var selectedTabUsesDesktopSite: Bool {
        selectedTabID.map(desktopSiteTabIDs.contains) ?? false
    }

    static let textScaleRange = 50...200

    /// Returns the scale the open page has afterwards; 0 only reads it.
    func adjustTextScale(by delta: Int) async -> Int {
        guard let page = selectedPage else { return 100 }
        let current = (try? await page.callJavaScript(
            "return parseInt(document.documentElement.style.webkitTextSizeAdjust) || 100"
        ) as? Int) ?? 100
        let next = min(Self.textScaleRange.upperBound, max(Self.textScaleRange.lowerBound, current + delta))
        guard next != current else { return current }
        _ = try? await page.callJavaScript(
            "document.documentElement.style.webkitTextSizeAdjust = value + '%'",
            arguments: ["value": next]
        )
        return next
    }

    public func searchOpenTabs(_ query: String) -> [MobileTabRecord] {
        let normalized = query.trimmingCharacters(in: .whitespacesAndNewlines)
            .folding(options: [.diacriticInsensitive, .caseInsensitive], locale: .current)
        guard !normalized.isEmpty, selectedTab?.mode == .normal else { return [] }
        return tabs.filter { tab in
            guard tab.mode == .normal else { return false }
            let haystack = "\(tab.effectiveTitle) \(tab.title) \(tab.url ?? "")"
                .folding(options: [.diacriticInsensitive, .caseInsensitive], locale: .current)
            return haystack.contains(normalized)
        }.sorted { $0.lastActiveAt > $1.lastActiveAt }
    }

    public func synchronizeSelectedPageMetadata() -> MobileNavigationObservation? {
        guard let selectedTabID, let page = selectedPage else { return nil }
        // A cancelled or failed provisional navigation can leave `page.url`
        // pointing at the previous committed document. The failure handlers
        // retain the attempted destination in the tab record, which must stay
        // authoritative for the address bar, retry, history, and sync.
        guard pageFailures[selectedTabID] == nil else { return nil }
        updateSelectedMetadata(url: page.url, title: page.title)
        guard let tab = selectedTab,
              let value = tab.url,
              let url = URL(string: value),
              (try? MobileBrowserInputRouter.validateWebURL(url)) != nil,
              lastRecordedHistoryURL[selectedTabID] != value,
              tab.mode == .normal else { return nil }
        lastRecordedHistoryURL[selectedTabID] = value
        return MobileNavigationObservation(
            tabID: selectedTabID,
            title: tab.title,
            url: url,
            tab: tab
        )
    }

    public func dismissError() {
        lastError = nil
    }

    public func dismissPendingLink() {
        pendingLink = nil
    }

    @discardableResult
    public func openPendingLink(
        mode: MobileBrowsingMode? = nil,
        workspaceID: WorkspaceID? = nil
    ) -> UUID? {
        guard let pendingLink else { return nil }
        self.pendingLink = nil
        let openedMode = mode ?? pendingLink.sourceMode
        let openedWorkspace = workspaceID ?? pendingLink.workspaceID
        let opened = createTab(
            url: pendingLink.url,
            workspaceID: openedWorkspace,
            mode: openedMode
        )
        rememberOpener(of: opened, link: pendingLink, mode: openedMode, workspaceID: openedWorkspace)
        return opened
    }

    /// Resolves page-owned continuations before UIKit snapshots or suspends the
    /// scene. A hidden permission or JavaScript dialog must never survive in a
    /// background tab and reappear without the initiating page in view.
    public func prepareForInactiveScene() {
        permissionCoordinator.cancelPending(unlessTabID: nil)
        httpAuthenticationCoordinator.cancelPending(unlessTabID: nil)
        dialogPresenters.values.forEach { $0.cancelPending() }
        pendingLink = nil
        cancelStagedLinkPreview()
        dismissLinkPreview()
        pendingExternalOpen = nil
    }

    public func clearPrivateTabs() {
        privateSessionGeneration &+= 1
        contentBlocker.endPrivateSession()
        let privateIDs = Set(privateTabs.map(\.id))
        tabs.removeAll { privateIDs.contains($0.id) }
        if recentlyClosedTab?.mode == .privateBrowsing { recentlyClosedTab = nil }
        for id in privateIDs {
            permissionCoordinator.cancelPending(forTabID: id)
            httpAuthenticationCoordinator.cancelPending(forTabID: id)
        }
        for id in privateIDs { pages.removeValue(forKey: id) }
        for id in privateIDs { dropPageTranslation(for: id) }
        for id in privateIDs { dialogPresenters.removeValue(forKey: id)?.cancelPending() }
        for id in privateIDs { linkInteractionCoordinators.removeValue(forKey: id)?.invalidate() }
        if let pendingLink, privateIDs.contains(pendingLink.sourceTabID) {
            self.pendingLink = nil
        }
        if let linkPreview, privateIDs.contains(linkPreview.link.sourceTabID) {
            dismissLinkPreview()
        }
        if let stagedLinkPreview, privateIDs.contains(stagedLinkPreview.sourceTabID) {
            cancelStagedLinkPreview()
        }
        for id in privateIDs { websiteDataStores.removeValue(forKey: id) }
        for id in privateIDs { navigationObservationTasks.removeValue(forKey: id)?.cancel() }
        for id in privateIDs { pageFailures.removeValue(forKey: id) }
        for id in privateIDs { faviconFetchInFlight.removeValue(forKey: id) }
        for id in privateIDs { faviconAttemptedDocumentURLs.removeValue(forKey: id) }
        for id in privateIDs { navigationDocumentGenerations.removeValue(forKey: id) }
        for id in privateIDs { clearSharedNavigation(for: id) }
#if DEBUG
        for id in privateIDs { uiTestRetryResponses.removeValue(forKey: id) }
#endif
        privateWebsiteDataStore = nil
        downloadCoordinator.endPrivateSession()
        if let selectedTabID, privateIDs.contains(selectedTabID) {
            self.selectedTabID = normalTabs.last?.id
            if self.selectedTabID == nil { _ = createTab(participatesInSharedTabs: false) }
        }
        recordTabState()
        persistSoon()
    }

}
