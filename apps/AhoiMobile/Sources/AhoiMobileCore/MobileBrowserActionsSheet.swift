import SwiftUI
import UIKit
import AhoiCloudKitSpike

enum MobilePageActionAlert: String, Identifiable {
    case homeUpdateFailed
    case readerUnavailable
    case mediaUnavailable

    var id: String { rawValue }
}

struct MobileBrowserActionsSheet: View {
    @Environment(\.dynamicTypeSize) var dynamicTypeSize
    @Environment(\.scenePhase) private var scenePhase
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @Binding var isPresented: Bool
    @State private var readerArticle: MobileReaderArticle?
    @State private var readerTask: Task<Void, Never>?
    @State var readerLoading = false
    @State var homeUpdateInFlight = false
    @State var pageActionAlert: MobilePageActionAlert?
    @State private var mediaHandoff: MobileMediaHandoffRequest?
    @State private var sendLinkPresented = false

    private let isRegularWidth: Bool
    private let visibleDownloadCount: Int
    private let onWebExtensionAction: @MainActor (Bool) -> Void
    private let onFindOnPage: @MainActor () -> Void
    let onPresentLibrary: @MainActor () -> Void
    private let onPresentHistory: @MainActor () -> Void
    private let onPresentDownloads: @MainActor () -> Void
    private let onPresentSettings: @MainActor () -> Void
    private let onToggleSidebar: @MainActor () -> Void
    private let onSwitchWorkspace: @MainActor (Int) -> Void
    private let onSaveToWorkspace: @MainActor (Workspace) -> Void
    let onCreateTab: @MainActor (MobileBrowsingMode) -> Void
    let onSaveBookmark: @MainActor () -> Void
    private let onCloseSelectedTab: @MainActor () -> Void
    private let onClearPrivateTabs: @MainActor () -> Void
    private let onClearWebsiteData: @MainActor () -> Void

    init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        isPresented: Binding<Bool>,
        isRegularWidth: Bool,
        visibleDownloadCount: Int,
        onWebExtensionAction: @escaping @MainActor (Bool) -> Void,
        onFindOnPage: @escaping @MainActor () -> Void,
        onPresentLibrary: @escaping @MainActor () -> Void,
        onPresentHistory: @escaping @MainActor () -> Void,
        onPresentDownloads: @escaping @MainActor () -> Void,
        onPresentSettings: @escaping @MainActor () -> Void,
        onToggleSidebar: @escaping @MainActor () -> Void,
        onSwitchWorkspace: @escaping @MainActor (Int) -> Void,
        onSaveToWorkspace: @escaping @MainActor (Workspace) -> Void,
        onCreateTab: @escaping @MainActor (MobileBrowsingMode) -> Void,
        onSaveBookmark: @escaping @MainActor () -> Void,
        onCloseSelectedTab: @escaping @MainActor () -> Void,
        onClearPrivateTabs: @escaping @MainActor () -> Void,
        onClearWebsiteData: @escaping @MainActor () -> Void
    ) {
        _companionModel = ObservedObject(wrappedValue: companionModel)
        _browser = ObservedObject(wrappedValue: browser)
        _isPresented = isPresented
        self.isRegularWidth = isRegularWidth
        self.visibleDownloadCount = visibleDownloadCount
        self.onWebExtensionAction = onWebExtensionAction
        self.onFindOnPage = onFindOnPage
        self.onPresentLibrary = onPresentLibrary
        self.onPresentHistory = onPresentHistory
        self.onPresentDownloads = onPresentDownloads
        self.onPresentSettings = onPresentSettings
        self.onToggleSidebar = onToggleSidebar
        self.onSwitchWorkspace = onSwitchWorkspace
        self.onSaveToWorkspace = onSaveToWorkspace
        self.onCreateTab = onCreateTab
        self.onSaveBookmark = onSaveBookmark
        self.onCloseSelectedTab = onCloseSelectedTab
        self.onClearPrivateTabs = onClearPrivateTabs
        self.onClearWebsiteData = onClearWebsiteData
    }

    var body: some View {
        NavigationStack {
            List {
                if let page = browser.selectedPage, let pageURL = page.url {
                    Section {
                        MobilePageMenuHeader(
                            tab: browser.selectedTab,
                            title: page.title,
                            url: pageURL,
                            hasOnlySecureContent: page.hasOnlySecureContent
                        )
                        MobileContentBlockerSiteControl(browser: browser)
                    }
                    Section { pageTiles(page: page, pageURL: pageURL) }
                        .listRowBackground(Color.clear)
                        .listRowInsets(EdgeInsets())
                }

                Section { appTiles }
                    .listRowBackground(Color.clear)
                    .listRowInsets(EdgeInsets())

                if let tab = browser.selectedTab, tab.mode == .normal,
                   !browser.isSeparatedWorkspace(tab.workspaceID) {
                    MobilePageTools(browser: browser, model: companionModel, hasSendTarget: hasSendTarget)
                        .disabled(!pageActionsAllowed)
                }

                if let page = browser.selectedPage, page.url != nil {
                    Section(CompanionL10n.string("browser.actions.page", fallback: "Page")) {
                        MobilePageTextSizeRow(browser: browser)
#if DEBUG
                        if ProcessInfo.processInfo.arguments.contains(MobileWebExtensionRuntime.launchArgument),
                           browser.selectedTab?.mode == .normal,
                           !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID) {
                            Button("Ahoi Spike · Default popup") { onWebExtensionAction(true) }
                                .accessibilityIdentifier("browser.actions.spike.popup")
                            Button("Ahoi Spike · Site permission") { onWebExtensionAction(false) }
                                .accessibilityIdentifier("browser.actions.spike.permission")
                        }
#endif
                        Button(action: onFindOnPage) {
                            Label(
                                CompanionL10n.string("browser.find", fallback: "Find on Page"),
                                systemImage: "text.magnifyingglass"
                            )
                        }
                        .keyboardShortcut("f", modifiers: .command)

                        Button {
                            copyPageLink(markdown: false)
                        } label: {
                            Label(
                                CompanionL10n.string("browser.copy_address", fallback: "Copy Address"),
                                systemImage: "doc.on.doc"
                            )
                        }
                        .disabled(!pageActionsAllowed || MobilePageLink.safeURL(page.url) == nil)
                        .accessibilityIdentifier("browser.actions.copy-address")

                        Button { copyPageLink(markdown: true) } label: {
                            Label(
                                CompanionL10n.string(
                                    "browser.copy_markdown",
                                    fallback: "Copy Link as Markdown"
                                ),
                                systemImage: "link"
                            )
                        }
                        .disabled(!pageActionsAllowed || MobilePageLink.safeURL(page.url) == nil)
                        .accessibilityIdentifier("browser.actions.copy-markdown")

                        if browser.selectedTab?.mode == .normal, hasSendTarget {
                            Button { sendLinkPresented = true } label: {
                                Label(
                                    CompanionL10n.string("browser.send_to_mac", fallback: "Send to Mac"),
                                    systemImage: "desktopcomputer"
                                )
                            }
                            .disabled(!pageActionsAllowed || MobilePageLink.safeURL(page.url) == nil)
                            .accessibilityIdentifier("browser.actions.send-to-mac")
                        }

                        if MobileMediaHandoffRequest.isSupported {
                            Button {
                                guard pageActionsAllowed, mediaHandoff == nil else { return }
                                if let request = MobileMediaHandoffRequest(browser: browser) {
                                    mediaHandoff = request
                                } else {
                                    pageActionAlert = .mediaUnavailable
                                }
                            } label: {
                                Label(
                                    CompanionL10n.string("browser.media.open", fallback: "Open in Safari View"),
                                    systemImage: "safari"
                                )
                            }
                            .disabled(!pageActionsAllowed || page.isLoading ||
                                      MobilePageLink.safeURL(page.url) == nil || mediaHandoff != nil)
                            .accessibilityIdentifier("browser.actions.media-handoff")
                            Text(CompanionL10n.string(
                                "browser.media.help",
                                fallback: "Opens this address in a separate Safari view. Your Ahoi login and playback state are not transferred."
                            ))
                            .font(.caption).foregroundStyle(.secondary)
                        }

                        if let homePage = selectedSavedPage {
                            savedPageHomeActions(homePage)
                        }

                        MobilePageSettingsMenu(browser: browser)

                        Button {
                            if browser.duplicateSelectedTab() != nil { isPresented = false }
                        } label: {
                            Label(
                                CompanionL10n.string(
                                    "browser.duplicate_tab",
                                    fallback: "Duplicate Tab"
                                ),
                                systemImage: "plus.square.on.square"
                            )
                        }

                        Button(role: .destructive) {
                            onCloseSelectedTab()
                            isPresented = false
                        } label: {
                            Label(
                                CompanionL10n.string("browser.close_tab", fallback: "Close Tab"),
                                systemImage: "xmark"
                            )
                        }
                        .keyboardShortcut("w", modifiers: .command)
                    }
                }

                Section("Ahoi") {
                    Button(action: onPresentLibrary) {
                        Label(
                            CompanionL10n.string("root.workspaces", fallback: "Workspaces"),
                            systemImage: "sidebar.left"
                        )
                    }
                    .accessibilityIdentifier("browser.actions.library")

                    Menu {
                        Button { onSwitchWorkspace(-1) } label: {
                            Label(
                                CompanionL10n.string(
                                    "browser.workspace.previous",
                                    fallback: "Previous workspace"
                                ),
                                systemImage: "arrow.left"
                            )
                        }
                        .accessibilityIdentifier("browser.actions.workspace-previous")
                        Button { onSwitchWorkspace(1) } label: {
                            Label(
                                CompanionL10n.string(
                                    "browser.workspace.next",
                                    fallback: "Next workspace"
                                ),
                                systemImage: "arrow.right"
                            )
                        }
                        .accessibilityIdentifier("browser.actions.workspace-next")
                    } label: {
                        Label(
                            CompanionL10n.string(
                                "browser.workspace.switch",
                                fallback: "Switch Workspace"
                            ),
                            systemImage: "arrow.left.arrow.right"
                        )
                        .menuRowHitArea()
                    }
                    .disabled(companionModel.snapshot.visibleWorkspaces.isEmpty)
                    .accessibilityIdentifier("browser.actions.workspace-switch")

                    if let tab = browser.selectedTab, tab.mode == .normal,
                       tab.sharedBindingState != .deferred, tab.sharedBindingState != .deleted,
                       tab.treeNodeID != nil || MobileTabRecord.normalizedURLString(tab.url) != nil,
                       !companionModel.snapshot.visibleWorkspaces.isEmpty {
                        Menu {
                            ForEach(companionModel.snapshot.visibleWorkspaces) { workspace in
                                Button(workspace.name) { onSaveToWorkspace(workspace) }
                                    .accessibilityIdentifier(
                                        "browser.actions.save-to-workspace.\(workspace.id.rawValue.uuidString.lowercased())"
                                    )
                            }
                        } label: {
                            Label(
                                CompanionL10n.string(
                                    "browser.save_to_workspace",
                                    fallback: "Save to Workspace"
                                ),
                                systemImage: "bookmark"
                            )
                            .menuRowHitArea()
                        }
                        .accessibilityIdentifier("browser.actions.save-to-workspace")
                    }

                    Button(action: onPresentHistory) {
                        Label(
                            CompanionL10n.string("browser.history.title", fallback: "History"),
                            systemImage: "clock.arrow.circlepath"
                        )
                    }
                    .accessibilityIdentifier("browser.actions.history")

                    Button(action: onPresentDownloads) {
                        Label(
                            CompanionL10n.format(
                                "browser.downloads.count",
                                fallback: "Downloads (%d)",
                                visibleDownloadCount
                            ),
                            systemImage: "arrow.down.circle"
                        )
                    }
                    .accessibilityIdentifier("browser.actions.downloads")

                    if isRegularWidth {
                        Button(action: onToggleSidebar) {
                            Label(
                                CompanionL10n.string(
                                    "browser.sidebar.toggle",
                                    fallback: "Toggle Sidebar"
                                ),
                                systemImage: "sidebar.left"
                            )
                        }
                        .keyboardShortcut("s", modifiers: [.command, .shift])
                    }
                }

#if DEBUG
                if exposesMemoryPressureE2EControl {
                    Button {
                        NotificationCenter.default.post(
                            name: UIApplication.didReceiveMemoryWarningNotification,
                            object: nil
                        )
                        isPresented = false
                    } label: {
                        Label("Simulate Memory Warning", systemImage: "memorychip")
                    }
                    .accessibilityIdentifier("browser.e2e.memory-warning")
                }
#endif
                Section(CompanionL10n.string("browser.actions.data", fallback: "Privacy & Data")) {
                    if !browser.privateTabs.isEmpty {
                        Button(role: .destructive, action: onClearPrivateTabs) {
                            Label(
                                CompanionL10n.string(
                                    "browser.private.close_all",
                                    fallback: "Close Private Tabs"
                                ),
                                systemImage: "hand.raised.slash"
                            )
                        }
                    }
                    Button(role: .destructive, action: onClearWebsiteData) {
                        Label(
                            CompanionL10n.string(
                                "browser.clear_website_data",
                                fallback: "Clear Website Data"
                            ),
                            systemImage: "trash"
                        )
                    }
                    .accessibilityIdentifier("browser.clear-website-data")
                }
            }
            .tint(MobileBrowserChromeTheme.lagoon)
            .listStyle(.insetGrouped).scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
            .listSectionSpacing(.compact)
            .accessibilityIdentifier("browser.actions.list")
            .navigationTitle(CompanionL10n.string(
                "browser.actions.title",
                fallback: "Browser Actions"
            ))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Button(action: onPresentSettings) {
                        Label(CompanionL10n.string("settings.title", fallback: "Settings"), systemImage: "gearshape")
                    }
                    .accessibilityIdentifier("browser.actions.settings")
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("action.done", fallback: "Done")) {
                        isPresented = false
                    }
                    .accessibilityIdentifier("browser.actions.done")
                }
            }
        }
        .presentationDetents([.medium, .large])
        .presentationDragIndicator(.visible)
        .accessibilityAction(.escape) { isPresented = false }
        .background {
            MobileMediaHandoffAnchor(request: mediaHandoff) { request in
                guard pageActionsAllowed, isPresented else { return nil }
                return request.validatedURL(in: browser)
            } onFinish: { requestID, succeeded in
                guard mediaHandoff?.id == requestID else { return }
                mediaHandoff = nil
                if !succeeded, pageActionsAllowed, isPresented {
                    pageActionAlert = .mediaUnavailable
                }
            }
            .frame(width: 0, height: 0)
            .accessibilityHidden(true)
        }
        .sheet(isPresented: $sendLinkPresented) {
            CompanionSendLinkView(
                model: companionModel,
                initialURL: MobilePageLink.safeURL(browser.selectedPage?.url)
                    .map(MobilePageLink.withoutTrackingParameters)
            )
        }
        .sheet(item: $readerArticle) { article in
            MobileReadingExperienceView(
                article: article,
                isPrivate: browser.selectedTab?.mode != .normal || browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID),
                onReturn: { readerArticle = nil; isPresented = false },
                onBookmark: {
                    guard pageActionsAllowed, browser.selectedTab?.mode == .normal,
                          !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID) else { return }
                    readerArticle = nil
                    onSaveBookmark()
                }
            )
        }
        .alert(pageActionAlertTitle, isPresented: pageActionAlertIsPresented) {
            Button(CompanionL10n.string("action.done", fallback: "Done"), role: .cancel) { }
        } message: {
            Text(pageActionAlertMessage)
        }
        .onDisappear {
            readerTask?.cancel()
            readerTask = nil
        }
        .onChange(of: scenePhase) { _, phase in
            if phase != .active {
                readerTask?.cancel()
                readerTask = nil
                readerLoading = false
                mediaHandoff = nil
            }
        }
        .onChange(of: browser.selectedTabID) { _, _ in mediaHandoff = nil }
        .onChange(of: isPresented) { _, presented in
            if !presented { mediaHandoff = nil }
        }
    }

    var pageActionAlertIsPresented: Binding<Bool> {
        Binding(
            get: { pageActionAlert != nil },
            set: { if !$0 { pageActionAlert = nil } }
        )
    }

    var pageActionAlertTitle: String {
        switch pageActionAlert {
        case .homeUpdateFailed:
            CompanionL10n.string("browser.home.failed.title", fallback: "Home Address Not Updated")
        case .mediaUnavailable:
            CompanionL10n.string("browser.media.unavailable.title", fallback: "Page Not Opened")
        case .readerUnavailable, nil:
            CompanionL10n.string("browser.reader", fallback: "Reader")
        }
    }

    var pageActionAlertMessage: String {
        switch pageActionAlert {
        case .homeUpdateFailed:
            CompanionL10n.string(
                "browser.home.failed.message",
                fallback: "The saved page changed before its Home Address could be updated. Try again."
            )
        case .mediaUnavailable:
            CompanionL10n.string(
                "browser.media.unavailable.message",
                fallback: "The page changed or Safari View could not be presented. Return to the page and try again."
            )
        case .readerUnavailable, nil:
            CompanionL10n.string(
                "browser.reader.unavailable",
                fallback: "No readable article found on this page."
            )
        }
    }

    var pageActionsAllowed: Bool {
        scenePhase == .active && (browser.selectedTab?.mode != .privateBrowsing ||
                                 !companionModel.privateSessionLock.isLocked)
    }

    private func copyPageLink(markdown: Bool) {
        guard pageActionsAllowed, let page = browser.selectedPage,
              let url = MobilePageLink.safeURL(page.url).map(MobilePageLink.withoutTrackingParameters)
        else { return }
        let value = markdown ? MobilePageLink.markdown(title: page.title, url: url) : url.absoluteString
        // Private copies are explicit, but must not propagate through Universal Clipboard.
        let options: [UIPasteboard.OptionsKey: Any] = browser.selectedTab?.mode == .privateBrowsing
            ? [.localOnly: true] : [:]
        UIPasteboard.general.setItems([["public.utf8-plain-text": value]], options: options)
    }

    func openReader() {
        guard pageActionsAllowed, !readerLoading else { return }
        readerLoading = true
        readerTask?.cancel()
        readerTask = Task { @MainActor in
            let article = await browser.selectedReaderArticle()
            guard !Task.isCancelled, pageActionsAllowed, isPresented else { return }
            readerLoading = false
            if let article { readerArticle = article }
            else { pageActionAlert = .readerUnavailable }
        }
    }

    private var hasSendTarget: Bool {
        companionModel.snapshot.devices.contains {
            $0.kind == .mac && !$0.isDeleted && !$0.isRevoked
        }
    }

#if DEBUG
    private var exposesMemoryPressureE2EControl: Bool {
        ProcessInfo.processInfo.arguments.filter {
            $0 == "-AhoiUITestMemoryPressureControl"
        }.count == 1
    }
#endif
}

extension View {
    /// A Menu row's label only hit-tests its own glyphs; fill the row so a tap
    /// anywhere on it opens the menu like the neighbouring Button rows.
    func menuRowHitArea() -> some View {
        frame(maxWidth: .infinity, alignment: .leading)
            .contentShape(Rectangle())
    }
}
