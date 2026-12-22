import Foundation
import SwiftUI
import WebKit
import UIKit
import AhoiCloudKitSpike

// Browser surface, chrome and library placement for the mobile root view.
extension AhoiMobileBrowserView {
    private var compactSidebarOpen: Bool {
        presentationRouter.presentation == .tabs && horizontalSizeClass != .regular
    }

    var adaptiveBrowserLayout: some View {
        Group {
            if horizontalSizeClass == .regular {
                NavigationSplitView(columnVisibility: $columnVisibility) {
                    librarySidebar
                        .navigationSplitViewColumnWidth(min: 260, ideal: 294, max: 360)
                        .toolbar(removing: .sidebarToggle)
                } detail: {
                    browserSurface
                        .toolbar { regularToolbar }
                }
                .navigationSplitViewStyle(.balanced)
            } else {
                browserSurface
            }
        }
        .onChange(of: browser.selectedTabID, initial: true) { _, _ in refreshMediaCard() }
        .onChange(of: browser.selectedPage?.isLoading) { _, _ in refreshMediaCard() }
        .onChange(of: scenePhase) { _, _ in refreshMediaCard() }
        .onChange(of: isAnyPresentationVisible) { _, _ in refreshMediaCard() }
        .onDisappear { harborMediaProbe.clear() }
        .allowsHitTesting(!compactSidebarOpen && !privatePrivacyCoverPresented)
        .accessibilityHidden(privatePrivacyCoverPresented || compactSidebarOpen)
        .animation(
            effectiveReduceMotion ? nil : AhoiMotion.contentCrossfade(),
            value: browser.selectedTab?.websiteTintARGB
        )
    }

    var compactSidebar: some View {
        let open = compactSidebarOpen
        return GeometryReader { geometry in
            ZStack(alignment: .leading) {
                if open {
                    Color.black.opacity(0.35)
                        .ignoresSafeArea()
                        .contentShape(Rectangle())
                        .onTapGesture(perform: closeCompactSidebar)
                        .accessibilityHidden(true)
                        .transition(.opacity)
                    tabSwitcher
                        .frame(width: min(390, max(geometry.size.width - 72,
                                                  geometry.size.width * 0.84)))
                        .frame(maxHeight: .infinity)
                        .accessibilityAddTraits(.isModal)
                        .transition(effectiveReduceMotion ? .opacity : .move(edge: .leading))
                        .onDisappear {
                            // The compact drawer has no UIKit sheet dismissal callback.
                            if presentationRouter.presentation == nil { completeSheetDismissal() }
                        }
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
            .animation(effectiveReduceMotion ? nil : (open ? AhoiMotion.enter(.emphasized) : AhoiMotion.exit()), value: open)
        }
        .allowsHitTesting(open)
    }

    private func closeCompactSidebar() {
        guard renameTab == nil, !tabGroupSettingsPresented else { return }
        presentationRouter.dismiss(.tabs)
    }

    /// Below this width, such as an upright iPad with its sidebar open, the
    /// address keeps the room of Share (page menu) and New tab (sidebar).
    private static let fullToolbarWidth: CGFloat = 640

    @ToolbarContentBuilder
    var regularToolbar: some ToolbarContent {
        if !privatePrivacyCoverPresented {
            ToolbarItemGroup(placement: .topBarLeading) {
                Button(action: toggleSidebar) {
                    Image(systemName: "sidebar.leading")
                }
                .hoverEffect(.highlight)
                .help(CompanionL10n.string("browser.ipad.toolbar.sidebar", fallback: "Show or hide sidebar") + " (⌃⌘S)")
                .accessibilityIdentifier("browser.ipad.toolbar.sidebar")
                .accessibilityLabel(CompanionL10n.string(
                    "browser.ipad.toolbar.sidebar",
                    fallback: "Show or hide sidebar"
                ))

                if !toolbarIsNarrow || browser.selectedPage?.backForwardList.backList.isEmpty == false || browser.backReturnTarget != nil {
                    Button(action: goBackOrReturnToOpener) {
                        Image(systemName: "chevron.backward")
                    }
                    .disabled(browser.selectedPage?.backForwardList.backList.isEmpty != false &&
                        browser.backReturnTarget == nil)
                    .hoverEffect(.highlight)
                    .help(CompanionL10n.string("browser.back", fallback: "Back") + " (⌘[)")
                    .accessibilityIdentifier("browser.back")
                    .accessibilityLabel(CompanionL10n.string(
                        "browser.back",
                        fallback: "Back"
                    ))
                }

                if !toolbarIsNarrow || browser.selectedPage?.backForwardList.forwardList.isEmpty == false {
                    Button(action: browser.goForward) {
                        Image(systemName: "chevron.forward")
                    }
                    .disabled(browser.selectedPage?.backForwardList.forwardList.isEmpty != false)
                    .hoverEffect(.highlight)
                    .help(CompanionL10n.string("browser.forward", fallback: "Forward") + " (⌘])")
                    .accessibilityIdentifier("browser.forward")
                    .accessibilityLabel(CompanionL10n.string(
                        "browser.forward",
                        fallback: "Forward"
                    ))
                }
            }

            ToolbarItem(placement: .principal) {
                harborDeck
            }

            ToolbarItemGroup(placement: .topBarTrailing) {
                if !toolbarIsNarrow,
                   browser.selectedPageFailure == nil, !browser.selectedPageIsRetrying,
                   let page = browser.selectedPage, !page.isLoading,
                   let url = MobilePageLink.safeURL(page.backForwardList.currentItem?.url) {
                    ShareLink(item: MobilePageLink.withoutTrackingParameters(url)) {
                        Image(systemName: "square.and.arrow.up")
                    }
                    .hoverEffect(.highlight)
                    .help(CompanionL10n.string("browser.share", fallback: "Share page"))
                    .accessibilityIdentifier("browser.ipad.toolbar.share")
                    .accessibilityLabel(CompanionL10n.string(
                        "browser.share",
                        fallback: "Share page"
                    ))
                }

                if !toolbarIsNarrow {
                    Button {
                        beginNewTab(workspaceID: browser.activeNormalWorkspaceID, mode: selectedMode)
                    } label: {
                        Image(systemName: "plus")
                    }
                    .hoverEffect(.highlight)
                    .help(newTabLabel + (isPrivateBrowsing ? " (⇧⌘N)" : " (⌘T)"))
                    .accessibilityIdentifier("browser.ipad.toolbar.new-tab")
                    .accessibilityLabel(newTabLabel)
                }

                MobileTabCountButton(count: visibleTabCount, onPresentTabs: presentTabs)
                    .help(CompanionL10n.string("browser.tabs", fallback: "Tab overview") + " (⇧⌘\\)")

                Button { presentationRouter.present(.browserActions) } label: {
                    Image(systemName: "ellipsis.circle")
                }
                .hoverEffect(.highlight)
                .help(CompanionL10n.string("browser.more.accessibility", fallback: "More browser actions"))
                .accessibilityIdentifier("browser.more")
                .accessibilityLabel(CompanionL10n.string(
                    "browser.more.accessibility", fallback: "More browser actions"
                ))
            }
        }
    }

    private var newTabLabel: String {
        isPrivateBrowsing
            ? CompanionL10n.string("browser.new_private_tab", fallback: "New private tab")
            : CompanionL10n.string("browser.new_tab", fallback: "New tab")
    }

    var browserSurface: some View {
        let regular = horizontalSizeClass == .regular
        // The deck can occupy two rows with large text. Keep the web and
        // start-page scroll views entirely outside its touch area.
        return VStack(spacing: 0) {
            ZStack {
                if browser.selectedPageIsRetrying {
                    MobilePageRetryingView()
                } else if let failure = browser.selectedPageFailure {
                    MobilePageFailureView(
                        failure: failure,
                        onRetry: browser.retrySelectedPage,
                        onGoBack: browser.goBack
                    )
                } else if activeSplit == nil, browser.selectedPage?.url == nil {
                    focusVoyage
                } else {
                    MobilePageDeck(
                        layout: activeSplit,
                        browser: browser,
                        companionModel: companionModel,
                        findNavigatorPresented: $findNavigatorPresented,
                        chromeCollapsed: regular ? .constant(false) : $harborDeckCollapsed,
                        chromeResetGeneration: harborDeckResetGeneration,
                        onMetadataChange: selectedPageMetadataChanged
                    )
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(Color(uiColor: .systemBackground))
            .overlay(alignment: .top) {
                if browser.selectedPageFailure == nil,
                   let page = browser.selectedPage, page.isLoading {
                    ProgressView(value: page.estimatedProgress)
                        .progressViewStyle(.linear)
                        .tint(chromeTintColor)
                        .accessibilityLabel(CompanionL10n.string(
                            "browser.loading",
                            fallback: "Loading page"
                        ))
                        .accessibilityValue(Text(CompanionL10n.format(
                            "browser.loading.progress",
                            fallback: "%d percent",
                            Int(page.estimatedProgress * 100)
                        )))
                }
            }
            .overlay(alignment: .bottom) {
                if let failedDownload = visibleDownloadFailure {
                    MobileDownloadFailureCard(
                        download: failedDownload,
                        canRetry: downloads.canRetry(failedDownload.id),
                        onRetry: { _ = downloads.retry(failedDownload.id) },
                        onDismiss: { downloads.dismissTerminalDownload(failedDownload.id) }
                    )
                    .padding(.horizontal, 12)
                    .padding(.bottom, 12)
                }
            }
            if !regular {
                harborDeck.layoutPriority(1)
            }
        }
        .background(Color(uiColor: .systemBackground))
        .onGeometryChange(for: [CGFloat].self) { proxy in
            [proxy.size.width, proxy.safeAreaInsets.leading, proxy.safeAreaInsets.trailing,
             proxy.safeAreaInsets.top]
        } action: { values in
            toolbarIsNarrow = values[0] < Self.fullToolbarWidth
            // The web view reaches below the status bar and the sidebar.
            let pageWidth = values[0] + values[1] + values[2]
            browser.tabPreviews.visibleOrigin = pageWidth > 0
                ? CGPoint(x: values[1] / pageWidth, y: values[3] / pageWidth) : .zero
        }
        .tint(chromeTintColor)
        .animation(
            effectiveReduceMotion ? nil : AhoiMotion.contentCrossfade(),
            value: browser.selectedTab?.websiteTintARGB
        )
    }

    private var visibleDownloadFailure: MobileDownloadRecord? {
        downloads.downloads.first {
            $0.status == .failed && $0.isPrivate == (selectedMode == .privateBrowsing)
        }
    }

    /// A split from the Mac shows side by side on the iPad only (#34); the
    /// iPhone keeps its members as ordinary tabs.
    var activeSplit: MobileSplitLayout? {
        guard horizontalSizeClass == .regular else { return nil }
        return MobileSplitLayout.resolve(snapshot: companionModel.snapshot, browser: browser)
    }

    func selectedPageMetadataChanged() {
        Task {
            async let tint: Void = browser.refreshSelectedWebsiteTint()
            async let favicon: Void = browser.refreshSelectedFavicon()
            _ = await (tint, favicon)
        }
        if let navigation = browser.synchronizeSelectedPageMetadata() {
            Task {
                await companionModel.recordMobileNavigation(
                    title: navigation.title,
                    url: navigation.url.absoluteString
                )
                await companionModel.reconcilePublishedMobileTabs(browser)
            }
        }
    }

    var focusVoyage: some View {
        MobileFocusVoyageView(
            mode: selectedMode,
            workspaceName: selectedWorkspace?.name,
            workspaceSystemImage: MobileWorkspaceIconPolicy.systemName(for: selectedWorkspace),
            content: MobileFocusVoyageContent.make(
                mode: selectedMode,
                tabs: browser.normalTabs,
                snapshot: companionModel.snapshot,
                workspaceID: selectedWorkspace?.id
            ),
            accentTint: isPrivateBrowsing ? MobileBrowserChromeTheme.privateAccent : MobileBrowserChromeTheme.lagoon,
            onOpen: openFocusVoyageItem,
            onPresent: { route in
                if route == .tabs { presentTabs() } else { presentationRouter.present(route) }
            },
            workspaceMenu: voyageWorkspaceMenu
        )
        .environment(\.colorScheme, isPrivateBrowsing ? .dark : colorScheme)
    }

    private var voyageWorkspaceMenu: AnyView? {
        let spaces = companionModel.snapshot.visibleWorkspaces
        guard !isPrivateBrowsing, !spaces.isEmpty else { return nil }
        return AnyView(Menu {
            ForEach(spaces) { space in
                Button { selectWorkspace(space.id) } label: {
                    Label(space.name, systemImage: space.id == selectedWorkspace?.id
                          ? "checkmark" : MobileWorkspaceIconPolicy.systemName(for: space))
                }
            }
        } label: {
            MobileWorkspaceTitle(name: selectedWorkspace?.name ?? "AhoiBrowser", showsMenu: true)
        }
        .accessibilityIdentifier("browser.focus-voyage.workspace"))
    }

    var harborDeck: some View {
        MobileHarborDeckView(
            inToolbar: horizontalSizeClass == .regular,
            narrowToolbar: toolbarIsNarrow,
            mode: selectedMode,
            isCollapsed: horizontalSizeClass != .regular && harborDeckCollapsed,
            workspaceName: selectedWorkspace?.name,
            workspaceSystemImage: MobileWorkspaceIconPolicy.systemName(for: selectedWorkspace),
            accentTint: chromeTintColor,
            addressLabel: addressPresentation.label,
            addressAccessibilityValue: addressPresentation.accessibilityValue,
            securitySystemImage: addressPresentation.securitySymbol,
            visibleTabCount: visibleTabCount,
            canGoBack: browser.selectedPage?.backForwardList.backList.isEmpty == false ||
                browser.backReturnTarget != nil,
            canGoForward: browser.selectedPage?.backForwardList.forwardList.isEmpty == false,
            isLoading: browser.selectedPage?.isLoading == true,
            hasPage: browser.selectedTab?.url != nil,
            canSwitchWorkspace: selectedMode == .normal &&
                companionModel.snapshot.visibleWorkspaces.count > 1,
            workspaces: companionModel.snapshot.visibleWorkspaces,
            selectedWorkspaceID: selectedWorkspace?.id,
            onGoBack: goBackOrReturnToOpener,
            onGoForward: browser.goForward,
            onPresentAddress: presentAddress,
            onReloadOrStop: browser.reloadOrStop,
            onPresentTabs: presentTabs,
            onPresentMore: {
                expandHarborDeck()
                presentationRouter.present(.browserActions)
            },
            onCreateTab: {
                beginNewTab(workspaceID: browser.activeNormalWorkspaceID, mode: selectedMode)
            },
            onSwitchWorkspace: switchWorkspace,
            onSelectWorkspace: selectWorkspace,
            onSwitchRecentTab: { browser.switchRecentTab(direction: $0) },
            recentTabPreview: { browser.recentTabPreview(direction: $0) },
            recentTabThumbnail: { browser.tabPreviews.image(for: $0) },
            nearbyTabs: scrubberCandidates,
            chooseNearbyTab: { id in
                if scrubberCandidates().contains(where: { $0.id == id }) { browser.select(id) }
            },
            activity: harborDeckActivity(media: harborMediaProbe.status),
            onActivateActivity: activateHarborDeckActivity
        )
        .accessibilitySortPriority(10)
    }

    var librarySidebar: some View {
        MobileBrowserSidebar(
            model: companionModel,
            browser: browser,
            accentTint: chromeTintColor,
            onPresentCommand: presentAddress,
            onSelectWorkspace: selectWorkspace,
            onSelectTab: browser.select,
            onOpenPage: openSidebarPage,
            onOpenTreeNode: openSharedPage,
            onCreateTab: { workspace, mode in
                beginNewTab(workspaceID: workspace, mode: mode)
            }, onCloseTab: closeTab,
            onLibrary: { presentationRouter.present(.library) },
            onSettings: { presentationRouter.present(.settings) }
        )
    }

    var addressPresentation: MobileAddressPresentation {
        MobileAddressPresentation(
            isPrivate: browser.selectedTab?.mode == .privateBrowsing,
            url: MobileAddressPresentation.addressURL(
                pageFailed: browser.selectedPageFailure != nil,
                tabURL: browser.selectedTab?.url,
                pageURL: browser.selectedPage?.url
            )
        )
    }

    var chromeTintColor: Color {
        MobileBrowserChromeTheme.chromeTint(
            websiteTintARGB: browser.selectedTab?.websiteTintARGB,
            mode: selectedMode,
            colorScheme: colorScheme
        )
    }

    var isPrivateBrowsing: Bool {
        selectedMode == .privateBrowsing
    }

    var selectedMode: MobileBrowsingMode {
        browser.selectedTab?.mode ?? .normal
    }

    var selectedWorkspace: Workspace? {
        guard selectedMode == .normal,
              let workspaceID = browser.selectedTab?.workspaceID else { return nil }
        return companionModel.snapshot.visibleWorkspaces.first { $0.id == workspaceID }
    }

    var visibleTabCount: Int {
        browser.selectedTab?.mode == .privateBrowsing
            ? browser.privateTabs.count
            : browser.normalTabs.count
    }

    var visibleDownloadCount: Int {
        let isPrivate = browser.selectedTab?.mode == .privateBrowsing
        return downloads.downloads.lazy.filter { $0.isPrivate == isPrivate }.count
    }
}
