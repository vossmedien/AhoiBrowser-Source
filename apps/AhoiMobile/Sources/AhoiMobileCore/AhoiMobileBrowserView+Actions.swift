import Foundation
import SwiftUI
import UIKit
import WebKit
import AhoiCloudKitSpike

// Keyboard commands, navigation callbacks and tab lifecycle actions of the
// mobile root view.
extension AhoiMobileBrowserView {
    var commandTabs: [MobileTabRecord] {
        selectedMode == .privateBrowsing ? browser.privateTabs : browser.normalTabs
    }

    private var availablePageCommands: Set<MobileBrowserCommandActions.PageCommand> {
        guard !privatePrivacyCoverPresented, !isAnyPresentationVisible,
              afterBrowserActions == nil, browser.lastError == nil,
              permissions.pendingRequest == nil, httpAuthentication.pendingRequest == nil
        else { return [] }
        var commands = Set<MobileBrowserCommandActions.PageCommand>()
        if browser.selectedPage?.backForwardList.backList.isEmpty == false || browser.backReturnTarget != nil {
            commands.insert(.back)
        }
        if browser.selectedPage?.backForwardList.forwardList.isEmpty == false { commands.insert(.forward) }
        if browser.selectedPage?.url != nil, browser.selectedPageFailure == nil, !browser.selectedPageIsRetrying {
            commands.formUnion([.reload, .find])
        }
        return commands
    }

    var browserCommandActions: MobileBrowserCommandActions {
        .init(
            tabCount: commandTabs.count,
            canReopenClosedTab: browser.recentlyClosedTab != nil,
            canSwitchWorkspace: selectedMode == .normal &&
                companionModel.snapshot.visibleWorkspaces.count > 1,
            canToggleSidebar: horizontalSizeClass == .regular,
            canDismissTabs: presentationRouter.presentation == .tabs,
            pageCommands: availablePageCommands,
            pageCommand: { command in
                guard availablePageCommands.contains(command) else { return }
                switch command {
                case .back: goBackOrReturnToOpener()
                case .forward: browser.goForward()
                case .reload: browser.reload()
                case .find: findNavigatorPresented = true
                }
            },
            executionAllowed: { UIApplication.shared.applicationState == .active &&
                !(privateLock.isLocked && isPrivateContentVisible) },
            newTab: openNewTabCommand,
            newPrivateTab: openNewPrivateTabCommand,
            reopenClosedTab: { browser.undoClose(); reconcileSidebarTabs() },
            closeSelectedTab: {
                if let id = browser.selectedTabID { closeTab(id) }
            },
            presentAddress: presentAddress,
            presentTabs: presentTabs,
            dismissTabs: {
                // Same order as Escape inside the overview: leave the rename
                // page or the group settings on top first and keep the overview.
                if renameTab != nil {
                    renameTab = nil
                } else if tabGroupSettingsPresented {
                    // An unsaved rule draft ends only with Save or Cancel.
                    if !MobileSiteGroupStore.shared.editorHasUnsavedDraft { tabGroupSettingsPresented = false }
                } else {
                    presentationRouter.dismiss(.tabs)
                }
            },
            toggleSidebar: toggleSidebar,
            switchWorkspace: switchWorkspace,
            switchTab: browser.switchSelectedTab,
            selectNumberedTab: selectNumberedTab
        )
    }

    var chromeResetContext: MobileChromeResetContext {
        MobileChromeResetContext(
            selectedTabID: browser.selectedTabID, pageIsLoading: browser.selectedPage?.isLoading == true,
            hasPageFailure: browser.selectedPageFailure != nil, browserErrorMessage: browser.lastError,
            permissionRequestID: permissions.pendingRequest?.id,
            externalRequestID: browser.pendingExternalOpen?.id, pendingLinkID: browser.pendingLink?.id,
            findPresented: findNavigatorPresented,
            addressPresented: presentationRouter.presentation == .address,
            regularWidth: horizontalSizeClass == .regular
        )
    }

    func switchWorkspace(direction: Int) {
        let workspaces = companionModel.snapshot.visibleWorkspaces
        guard !workspaces.isEmpty else { return }
        let currentID = browser.selectedTab?.workspaceID
        let targetIndex: Int
        if let currentIndex = workspaces.firstIndex(where: { $0.id == currentID }) {
            targetIndex = (currentIndex + direction + workspaces.count) % workspaces.count
        } else {
            targetIndex = direction < 0 ? workspaces.count - 1 : 0
        }
        let target = workspaces[targetIndex]
        if let tab = browser.normalTabs
            .filter({ $0.workspaceID == target.id })
            .max(by: { $0.lastActiveAt < $1.lastActiveAt }) {
            browser.select(tab.id)
        } else {
            _ = browser.createTab(workspaceID: target.id)
        }
        Task {
            await companionModel.reconcilePublishedMobileTabs(browser)
        }
    }

    func selectNumberedTab(_ number: Int) {
        guard let index = MobileBrowserCommandTabPolicy.targetIndex(
            number: number,
            tabCount: commandTabs.count
        ) else { return }
        browser.select(commandTabs[index].id)
        expandHarborDeck()
    }

    func selectWorkspace(_ workspaceID: WorkspaceID) {
        if let tab = browser.normalTabs
            .filter({ $0.workspaceID == workspaceID })
            .max(by: { $0.lastActiveAt < $1.lastActiveAt }) {
            browser.select(tab.id)
        } else {
            _ = browser.createTab(workspaceID: workspaceID)
        }
        reconcileSidebarTabs()
    }

    func openSidebarPage(_ url: URL, _ workspaceID: WorkspaceID?) {
        guard (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { return }
        _ = browser.createTab(url: url, workspaceID: workspaceID)
        reconcileSidebarTabs()
    }

    func openFocusVoyageItem(_ item: MobileFocusVoyageItem) {
        if let nodeID = item.treeNodeID {
            openSharedPage(nodeID)
            return
        }
        if let tabID = item.existingTabID,
           browser.normalTabs.contains(where: { $0.id == tabID }) {
            browser.select(tabID)
            return
        }
        guard (try? MobileBrowserInputRouter.validateWebURL(item.url)) != nil else { return }
        if selectedMode == .normal, browser.selectedPage?.url == nil {
            if let workspaceID = item.workspaceID {
                browser.moveSelectedTab(to: workspaceID)
            }
            browser.navigate(item.url.absoluteString)
        } else {
            _ = browser.createTab(url: item.url, workspaceID: item.workspaceID)
        }
        reconcileSidebarTabs()
    }

    func openSharedPage(_ nodeID: TreeNodeID) {
        guard let node = companionModel.snapshot.presentedTreeNodes.first(where: {
            $0.id == nodeID
        }), browser.openSharedPage(node) != nil else { return }
        presentationRouter.dismiss(.library)
        reconcileSidebarTabs()
    }

    func prepareNewTab(workspaceID: WorkspaceID?, mode: MobileBrowsingMode) {
        pendingNewTab = .init(workspaceID: mode == .normal ? workspaceID : nil, mode: mode,
                              startsPrivateSession: mode == .privateBrowsing && privateLock.sessionGeneration() == nil)
    }

    func beginNewTab(workspaceID: WorkspaceID?, mode: MobileBrowsingMode) {
        prepareNewTab(workspaceID: workspaceID, mode: mode)
        showAddressEditor()
    }

    /// Command-T opens its editor first. A tab exists only after a valid
    /// navigation; cancelling, switching tabs or choosing an action is inert.
    func openNewTabCommand() {
        guard canBeginNewTab else { return }
        beginNewTab(workspaceID: browser.activeNormalWorkspaceID, mode: .normal)
    }

    func openNewPrivateTabCommand() {
        guard canBeginNewTab else { return }
        beginNewTab(workspaceID: nil, mode: .privateBrowsing)
    }

    private var canBeginNewTab: Bool {
        !privatePrivacyCoverPresented && !isAnyPresentationVisible && presentationRouter.queued == nil &&
            afterBrowserActions == nil && browser.lastError == nil &&
            permissions.pendingRequest == nil && httpAuthentication.pendingRequest == nil
    }

    func commitAddressNavigation(_ input: String) -> Bool {
        let searchTemplate = MobileSearchEngine.resolved(from: searchEngineRawValue).searchTemplate
        guard let url = try? MobileBrowserInputRouter.resolve(input, searchTemplate: searchTemplate) else {
            browser.lastError = CompanionL10n.string(
                "browser.error.invalid_address", fallback: "Enter a valid address or search term."
            )
            return false
        }
        guard let pendingNewTab else {
            browser.navigate(input, searchTemplate: searchTemplate)
            return browser.lastError == nil
        }
        self.pendingNewTab = nil
        _ = browser.createTab(url: url, workspaceID: pendingNewTab.workspaceID, mode: pendingNewTab.mode)
        reconcileSidebarTabs()
        return true
    }

    func reconcileSidebarTabs() {
        guard !isPerformanceRuntime else { return }
        Task {
            await companionModel.reconcilePublishedMobileTabs(browser)
        }
    }

    func flushSessionDuringBackgroundTransition() {
        let backgroundTask = MobileBackgroundTaskLease(
            name: "AhoiBrowser browser-session flush"
        )
        backgroundTask.begin()
        Task { @MainActor in
            defer { backgroundTask.end() }
            async let sessionFlush: Void = companionModel.flushSharedBrowserSession(browser)
            async let downloadFlush: Void = downloads.flushRecoveryState()
            _ = await (sessionFlush, downloadFlush)
        }
    }

    func toggleSidebar() {
        columnVisibility = columnVisibility == .detailOnly ? .all : .detailOnly
    }

    func saveSelectedPage(to workspace: Workspace) {
        guard let tabID = browser.selectedTabID else { return }
        Task {
            guard let _ = await browser.saveSharedPage(for: tabID, commit: { original, didCommit in
                await companionModel.saveBrowserPage(
                    original, workspaceID: workspace.id, didCommit: didCommit
                )
            }) else { return }
            await companionModel.reconcilePublishedMobileTabs(browser)
        }
    }

    /// #117 K7: Back on the first page of a link-opened tab closes it and
    /// shows its opener; otherwise Back walks the page's history.
    func goBackOrReturnToOpener() {
        guard let opener = browser.backReturnTarget,
              let tabID = browser.selectedTabID else {
            browser.goBack()
            return
        }
        browser.select(opener)
        closeTab(tabID)
    }

    func closeTab(_ id: UUID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }) else { return }
        guard tab.mode == .normal else { browser.close(id); return }
        Task { await companionModel.closePublishedMobileTab(tab) {
            if browser.tabs.first(where: { $0.id == id })?.presenceID == tab.presenceID { browser.close(id) }
        } }
    }
}

private struct MobileBrowserCommandRouterEnvironmentKey: EnvironmentKey {
    static let defaultValue: MobileBrowserCommandRouter? = nil
}

public extension EnvironmentValues {
    var mobileBrowserCommandRouter: MobileBrowserCommandRouter? {
        get { self[MobileBrowserCommandRouterEnvironmentKey.self] }
        set { self[MobileBrowserCommandRouterEnvironmentKey.self] = newValue }
    }
}

@MainActor
public struct MobileBrowserCommandActions {
    public enum PageCommand: Hashable { case back, forward, reload, find }
    let pageCommands: Set<PageCommand>
    let pageCommand: (PageCommand) -> Void
    public let tabCount: Int
    public let canReopenClosedTab: Bool
    public let canSwitchWorkspace: Bool
    public let canToggleSidebar: Bool
    public let canDismissTabs: Bool
    let newTab: () -> Void
    let newPrivateTab: () -> Void
    let reopenClosedTab: () -> Void
    let closeSelectedTab: () -> Void
    let presentAddress: () -> Void
    let presentTabs: () -> Void
    let dismissTabs: () -> Void
    let toggleSidebar: () -> Void
    let switchWorkspace: (Int) -> Void
    let switchTab: (Int) -> Void
    let selectNumberedTab: (Int) -> Void

    public init(
        tabCount: Int,
        canReopenClosedTab: Bool,
        canSwitchWorkspace: Bool,
        canToggleSidebar: Bool,
        canDismissTabs: Bool = false,
        pageCommands: Set<PageCommand> = [],
        pageCommand: @escaping (PageCommand) -> Void = { _ in },
        executionAllowed: @escaping () -> Bool = { true },
        newTab: @escaping () -> Void,
        newPrivateTab: @escaping () -> Void,
        reopenClosedTab: @escaping () -> Void,
        closeSelectedTab: @escaping () -> Void,
        presentAddress: @escaping () -> Void,
        presentTabs: @escaping () -> Void,
        dismissTabs: @escaping () -> Void = {},
        toggleSidebar: @escaping () -> Void,
        switchWorkspace: @escaping (Int) -> Void,
        switchTab: @escaping (Int) -> Void,
        selectNumberedTab: @escaping (Int) -> Void
    ) {
        self.pageCommands = pageCommands
        self.pageCommand = { command in
            guard executionAllowed(), pageCommands.contains(command) else { return }
            pageCommand(command)
        }
        self.tabCount = max(0, tabCount)
        self.canReopenClosedTab = canReopenClosedTab
        self.canSwitchWorkspace = canSwitchWorkspace
        self.canToggleSidebar = canToggleSidebar
        self.canDismissTabs = canDismissTabs
        self.newTab = { if executionAllowed() { newTab() } }
        self.newPrivateTab = { if executionAllowed() { newPrivateTab() } }
        self.reopenClosedTab = { if executionAllowed() { reopenClosedTab() } }
        self.closeSelectedTab = { if executionAllowed() { closeSelectedTab() } }
        self.presentAddress = { if executionAllowed() { presentAddress() } }
        self.presentTabs = { if executionAllowed() { presentTabs() } }
        self.dismissTabs = { if executionAllowed() { dismissTabs() } }
        self.toggleSidebar = { if executionAllowed() { toggleSidebar() } }
        self.switchWorkspace = { if executionAllowed() { switchWorkspace($0) } }
        self.switchTab = { if executionAllowed() { switchTab($0) } }
        self.selectNumberedTab = { if executionAllowed() { selectNumberedTab($0) } }
    }

    func selectTab(number: Int) {
        guard MobileBrowserCommandTabPolicy.targetIndex(
            number: number,
            tabCount: tabCount
        ) != nil else { return }
        selectNumberedTab(number)
    }
}

private struct MobileBrowserCommandAvailability: Equatable {
    let pageCommands: Set<MobileBrowserCommandActions.PageCommand>
    let tabCount: Int
    let canReopenClosedTab: Bool
    let canSwitchWorkspace: Bool
    let canToggleSidebar: Bool
    let canDismissTabs: Bool

    @MainActor
    init(_ actions: MobileBrowserCommandActions) {
        pageCommands = actions.pageCommands
        tabCount = actions.tabCount
        canReopenClosedTab = actions.canReopenClosedTab
        canSwitchWorkspace = actions.canSwitchWorkspace
        canToggleSidebar = actions.canToggleSidebar
        canDismissTabs = actions.canDismissTabs
    }
}

@MainActor
private struct MobileBrowserCommandRegistration: ViewModifier {
    @State private var ownerID = UUID()
    let actions: MobileBrowserCommandActions
    let router: MobileBrowserCommandRouter?

    private var availability: MobileBrowserCommandAvailability {
        MobileBrowserCommandAvailability(actions)
    }

    func body(content: Content) -> some View {
        content
            .onAppear { router?.register(actions, ownerID: ownerID) }
            .onChange(of: availability) { _, _ in
                router?.register(actions, ownerID: ownerID)
            }
            .onDisappear { router?.clear(ownerID: ownerID) }
    }
}

extension View {
    @MainActor
    func mobileBrowserCommandRegistration(
        _ actions: MobileBrowserCommandActions,
        router: MobileBrowserCommandRouter?
    ) -> some View {
        modifier(MobileBrowserCommandRegistration(actions: actions, router: router))
    }
}

enum MobileBrowserCommandTabPolicy {
    static func targetIndex(number: Int, tabCount: Int) -> Int? {
        guard (1...9).contains(number), tabCount > 0 else { return nil }
        let index = number == 9 ? tabCount - 1 : number - 1
        return index < tabCount ? index : nil
    }
}
