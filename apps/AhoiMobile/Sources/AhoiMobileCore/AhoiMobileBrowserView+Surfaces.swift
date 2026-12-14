import Foundation
import SwiftUI
import WebKit
import UIKit
import AhoiCloudKitSpike

// Browser surface, chrome and library placement for the mobile root view.
extension AhoiMobileBrowserView {
    var adaptiveBrowserLayout: some View {
        Group {
            if horizontalSizeClass == .regular {
                NavigationSplitView(columnVisibility: $columnVisibility) {
                    librarySidebar
                        .toolbar(removing: .sidebarToggle)
                } detail: {
                    browserSurface
                        .toolbar { regularToolbar }
                }
            } else {
                browserSurface
            }
        }
        .accessibilityHidden(privatePrivacyCoverPresented)
        .animation(
            effectiveReduceMotion ? nil : AhoiMotion.contentCrossfade(),
            value: browser.selectedTab?.websiteTintARGB
        )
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
                        _ = browser.createTab(
                            workspaceID: selectedWorkspace?.id,
                            mode: selectedMode
                        )
                        reconcileSidebarTabs()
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
        let deckInset = regular ? 0 : MobileBrowserChromeTheme.compactHarborDeckHeight
        return ZStack(alignment: .bottom) {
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
            .padding(.bottom, deckInset)
            .overlay(alignment: .bottom) {
                if let failedDownload = visibleDownloadFailure {
                    MobileDownloadFailureCard(
                        download: failedDownload,
                        canRetry: downloads.canRetry(failedDownload.id),
                        onRetry: { _ = downloads.retry(failedDownload.id) },
                        onDismiss: { downloads.dismissTerminalDownload(failedDownload.id) }
                    )
                    .padding(.horizontal, 12)
                    .padding(.bottom, deckInset + 12)
                }
            }
            if !regular {
                // Keep the floating deck above the scrolling page for hit testing.
                harborDeck.zIndex(1)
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
            accentTint: chromeTintColor,
            onSearch: presentAddress,
            onOpen: openFocusVoyageItem
        )
        .environment(\.colorScheme, isPrivateBrowsing ? .dark : colorScheme)
    }

    var harborDeck: some View {
        MobileHarborDeckView(
            inToolbar: horizontalSizeClass == .regular,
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
            onSwitchWorkspace: switchWorkspace,
            onSelectWorkspace: selectWorkspace,
            onSwitchRecentTab: { browser.switchRecentTab(direction: $0) },
            recentTabPreview: { browser.recentTabPreview(direction: $0) }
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
            onCreateTab: createSidebarTab, onCloseTab: closeTab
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
