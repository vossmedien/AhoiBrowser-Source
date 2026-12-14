import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

// Sheets, confirmation dialogs and the alert layer of the mobile root view.
// Exactly one presentation is active at a time; see MobilePresentationRouter.
extension AhoiMobileBrowserView {
    var isAnyPresentationVisible: Bool {
        presentationRouter.hasPresentation ||
            downloadPreviewURL != nil || renameTab != nil ||
            browser.pendingLink != nil || browser.linkPreview != nil ||
            browser.pendingExternalOpen != nil
    }

    var presentationLayer: some View {
        sheetLayer
        // Browser-owned link presentations stay separate from the routed
        // presentation slot: the page controller stages them, and their
        // dismissal continues the peek/adoption state machine.
        .sheet(item: Binding<MobilePendingLink?>(
            get: { browser.pendingLink },
            set: { if $0 == nil { browser.dismissPendingLink() } }
        ), onDismiss: {
            browser.presentStagedLinkPreview()
        }) { link in
            MobileLinkActionSheet(
                link: link,
                companionModel: companionModel,
                browser: browser
            )
        }
        .fullScreenCover(item: Binding<MobileLinkPreviewSession?>(
            get: { browser.linkPreview },
            set: { if $0 == nil { browser.dismissLinkPreview() } }
        ), onDismiss: {
            browser.completeStagedLinkPreviewAdoption()
        }) { preview in
            MobileLinkPreviewView(preview: preview, browser: browser)
        }
        .sheet(item: Binding<MobileHTTPAuthenticationRequest?>(
            get: { httpAuthentication.pendingRequest },
            // A late dismissal must not cancel the next challenge.
            set: { [requestID = httpAuthentication.pendingRequest?.id] value in
                if value == nil, let requestID {
                    httpAuthentication.cancel(requestID: requestID)
                }
            }
        )) { request in
            MobileHTTPAuthenticationSheet(
                request: request,
                submit: { username, password in
                    httpAuthentication.submit(requestID: request.id, username: username, password: password)
                },
                cancel: { httpAuthentication.cancel(requestID: request.id) }
            )
        }
        .confirmationDialog(
            CompanionL10n.string(
                "browser.clear_website_data.title",
                fallback: "Clear Website Data?"
            ),
            isPresented: presentationBinding(.clearWebsiteData),
            titleVisibility: .visible
        ) {
            Button(
                CompanionL10n.string("action.clear", fallback: "Clear"),
                role: .destructive
            ) {
                Task {
                    await browser.clearWebsiteData()
                    browser.clearPrivateTabs()
                }
            }
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
        } message: {
            Text(CompanionL10n.string(
                "browser.clear_website_data.message",
                fallback: "Cookies, caches and other website storage on this device will be removed. Downloads and Ahoi workspaces stay intact."
            ))
        }
        .confirmationDialog(
            CompanionL10n.string(
                "browser.private.close_all.confirmation",
                fallback: "Close all private tabs?"
            ),
            isPresented: presentationBinding(.clearPrivateTabs),
            titleVisibility: .visible
        ) {
            Button(
                CompanionL10n.string("browser.private.close_all", fallback: "Close Private Tabs"),
                role: .destructive
            ) {
                browser.clearPrivateTabs()
            }
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
        } message: {
            Text(CompanionL10n.string(
                "browser.private.close_all.message",
                fallback: "Open private tabs and their in-memory browsing session will be discarded."
            ))
        }
    }

    var sheetLayer: some View {
        lifecycleLayer
        .sheet(item: sheetRequest, onDismiss: completeSheetDismissal) { request in
            presentedView(for: request.presentation)
        }
    }

    var finalPresentationLayer: some View {
        presentationLayer
        .alert(
            CompanionL10n.string("browser.error.title", fallback: "AhoiBrowser"),
            isPresented: Binding(
                get: { browser.lastError != nil && presentationRouter.presentation != .address },
                // Error state is cleared by the explicit button action. A
                // presentation binding can receive `false` while another
                // sheet is covering the root, which must not consume it.
                set: { _ in }
            )
        ) {
            Button(CompanionL10n.string("action.ok", fallback: "OK")) {
                browser.dismissError()
            }
            .accessibilityIdentifier("browser.error.dismiss")
        } message: {
            Text(browser.lastError ?? "")
                .accessibilityIdentifier("browser.error.message")
        }
        .mobileBrowserSystemAlerts(
            browser: browser,
            permissions: permissions
        )
        .mobilePageTranslationIssueAlert(
            browser: browser,
            canPresent: !isAnyPresentationVisible && afterBrowserActions == nil
                && browser.lastError == nil && permissions.pendingRequest == nil
                && httpAuthentication.pendingRequest == nil
        )
        .overlay {
            if let presenter = browser.selectedDialogPresenter {
                MobileWebDialogHost(
                    presenter: presenter,
                    onPresentationRequested: expandHarborDeck
                )
            }
        }
        .onChange(of: chromeResetContext) { previous, current in
            if current.requiresExpansion(comparedTo: previous) { expandHarborDeck() }
        }
    }

    /// The one sheet slot. Non-sheet presentations map to `nil` so the
    /// confirmation dialogs never ask for a sheet. Each activation carries a
    /// fresh identity so a sheet that UIKit dismissed on its own can be opened
    /// again.
    var sheetRequest: Binding<MobilePresentationRequest?> {
        Binding(
            get: {
                // The iPad address editor is the overlay, never a sheet. After
                // a change to compact width the sheet waits until the card and
                // its keyboard have gone (#51 K1).
                guard let request = presentationRouter.sheetRequest else { return nil }
                if request.presentation == .address, usesAddressOverlay || !addressOverlayHidden { return nil }
                return request
            },
            set: { requested in
                guard requested == nil,
                      let current = presentationRouter.presentation else { return }
                // A compact address sheet that leaves because the window grew
                // to regular width hands over to the overlay; it stays open.
                if current == .address, usesAddressOverlay { return }
                // A programmatic dismissal already cleared the presentation and
                // must keep a queued successor; only the user's dismissal lands
                // here with a still-active presentation.
                presentationRouter.dismiss(current)
            }
        )
    }

    /// `isPresented` binding for sheets, dialogs and the find navigator.
    func presentationBinding(_ expected: MobilePresentation) -> Binding<Bool> {
        Binding(
            get: { presentationRouter.presentation == expected },
            set: { isPresented in
                guard !isPresented else { return }
                presentationRouter.dismiss(expected)
            }
        )
    }

    @ViewBuilder
    func presentedView(for presentation: MobilePresentation) -> some View {
        switch presentation {
        case .address:
            addressSheet
        case .tabs:
            tabSwitcher
        case .library:
            librarySheet
        case .bookmarkCapture:
            if let capture = bookmarkCapture {
                BookmarkLibraryView(
                    model: companionModel,
                    openURL: browserOpenURLAction,
                    initialTitle: capture.title,
                    initialURL: capture.url
                )
            }
        case .history:
            MobileBrowserHistoryView(model: companionModel) { url in
                browser.handleExternalURL(url, routesByWorkspaceRules: false)
            }
        case .downloads:
            downloadsSheet
        case .browserActions:
            browserActionsSheet
        case .settings:
            CompanionSettingsView(
                model: companionModel,
                syncEnabled: $syncEnabled,
                contentBlocker: browser.contentBlocker
            )
        case .firstRun:
            MobileFirstRunView(
                model: companionModel,
                searchEngine: MobileSearchEngine.resolved(from: searchEngineRawValue),
                accentTint: chromeTintColor,
                onSetUpSync: { presentationRouter.present(.settings) },
                onFinish: { presentationRouter.dismiss(.firstRun) }
            )
        case .clearWebsiteData, .clearPrivateTabs:
            EmptyView()
        }
    }
    var addressSheet: some View {
        MobileAddressCommandSheet(
            companionModel: companionModel,
            browser: browser,
            isPresented: presentationBinding(.address),
            addressText: $addressText,
            addressSelection: $addressSelection,
            searchEngine: MobileSearchEngine.resolved(from: searchEngineRawValue),
            onOpenTreeNode: openSharedPage
        )
    }

    /// iPad (regular width): the address editor is an app-owned card over
    /// the page instead of a UIKit form sheet (#51 K1). iPhone and compact
    /// width keep the sheet.
    var usesAddressOverlay: Bool {
        // A large iPhone in landscape is regular width too; above its
        // keyboard there is no room for the card.
        horizontalSizeClass == .regular && UIDevice.current.userInterfaceIdiom == .pad
    }

    var addressOverlay: some View {
        MobileAddressOverlayHost(
            isPresented: usesAddressOverlay && presentationRouter.presentation == .address,
            reduceMotion: resolvedPerformanceReduceMotionOverride ?? reduceMotion,
            onDismissed: completeSheetDismissal,
            onHidden: { addressOverlayHidden = $0 }
        ) { outsideTaps in
            MobileAddressCommandSheet(
                companionModel: companionModel,
                browser: browser,
                isPresented: presentationBinding(.address),
                addressText: $addressText,
                addressSelection: $addressSelection,
                searchEngine: MobileSearchEngine.resolved(from: searchEngineRawValue),
                chrome: .overlay,
                cancelRequests: outsideTaps,
                onOpenTreeNode: openSharedPage
            )
        }
    }

    var tabSwitcher: some View {
        MobileTabSwitcherSheet(
            companionModel: companionModel,
            browser: browser,
            isPresented: presentationBinding(.tabs),
            selectedMode: $tabSwitcherMode,
            renameTab: $renameTab,
            renameText: $renameText,
            siteGroupSettingsPresented: $tabGroupSettingsPresented
        )
    }

    var downloadsSheet: some View {
        MobileDownloadsSheet(
            downloads: downloads,
            isPresented: presentationBinding(.downloads),
            previewURL: $downloadPreviewURL,
            mode: browser.selectedTab?.mode ?? .normal
        )
    }

    var browserActionsSheet: some View {
        MobileBrowserActionsSheet(
            companionModel: companionModel,
            browser: browser,
            isPresented: presentationBinding(.browserActions),
            isRegularWidth: horizontalSizeClass == .regular,
            visibleDownloadCount: visibleDownloadCount,
            onWebExtensionAction: { popup in
                guard let action = MobileWebExtensionPopupAnchor.request(popup: popup) else { return }
                afterActionsSheet(action)
            },
            onFindOnPage: { afterActionsSheet { findNavigatorPresented = true } },
            onTranslatePage: { afterActionsSheet { browser.toggleSelectedPageTranslation() } },
            onPresentLibrary: { presentationRouter.present(.library) },
            onPresentHistory: { presentationRouter.present(.history) },
            onPresentDownloads: { presentationRouter.present(.downloads) },
            onPresentSettings: { presentationRouter.present(.settings) },
            onToggleSidebar: toggleSidebar,
            onSwitchWorkspace: switchWorkspace,
            onSaveToWorkspace: saveSelectedPage,
            onSaveBookmark: {
                guard let tab = browser.selectedTab, tab.mode == .normal,
                      let url = MobileTabRecord.normalizedURLString(tab.url) else { return }
                bookmarkCapture = .init(title: tab.effectiveTitle, url: url)
                presentationRouter.present(.bookmarkCapture)
            },
            onCloseSelectedTab: {
                guard let selectedTabID = browser.selectedTabID else { return }
                closeTab(selectedTabID)
            },
            onClearPrivateTabs: { presentationRouter.present(.clearPrivateTabs) },
            onClearWebsiteData: { presentationRouter.present(.clearWebsiteData) }
        )
    }

    var librarySheet: some View {
        CompanionRootView(
            model: companionModel,
            syncEnabled: $syncEnabled,
            openURL: browserOpenURLAction,
            onOpenTreeNode: openSharedPage,
            libraryBrowser: selectedMode == .normal ? browser : nil,
            accentTint: chromeTintColor,
            onDone: { presentationRouter.dismiss(.library) }
        )
        .presentationDetents([.medium, .large])
        .presentationDragIndicator(.visible)
    }

    var browserOpenURLAction: OpenURLAction {
        OpenURLAction { url in
            guard (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { return .discarded }
            _ = browser.createTab(url: url)
            reconcileSidebarTabs()
            presentationRouter.dismiss(.library)
            return .handled
        }
    }

    var isPrivateContentVisible: Bool {
        browser.selectedTab?.mode == .privateBrowsing ||
            (presentationRouter.presentation == .tabs && tabSwitcherMode == .privateBrowsing)
    }

    func presentAddress() {
        expandHarborDeck()
        addressText = addressPresentation.url?.absoluteString ?? ""
        selectAllAddressText()
        if presentationRouter.presentation != .address {
            MobileKeyboardDismissal.shared.prepareSheetPresentation()
        }
        presentationRouter.present(.address)
    }

    func presentTabs() {
        expandHarborDeck()
        browser.captureTabPreview(browser.selectedTabID)
        tabSwitcherMode = browser.selectedTab?.mode ?? .normal
        presentationRouter.present(.tabs)
    }

    func presentBookmarkCapture(_ capture: MobileBookmarkCapture) {
        bookmarkCapture = capture
        presentationRouter.present(.bookmarkCapture)
    }

    func completeSheetDismissal() {
        runAfterBrowserActions()
        presentationRouter.completeDismissal()
    }

    /// Runs `action` after the actions sheet finished dismissing. This is the
    /// previous `presentAfterBrowserActions` contract for non-presentation
    /// follow-ups (find bar, web-extension popup).
    func afterActionsSheet(_ action: @escaping @MainActor () -> Void) {
        guard presentationRouter.presentation == .browserActions else {
            action()
            return
        }
        afterBrowserActions = action
        presentationRouter.dismiss(.browserActions)
    }

    func runAfterBrowserActions() {
        guard let action = afterBrowserActions else { return }
        afterBrowserActions = nil
        action()
    }

    func dismissPrivatePresentations() {
        presentationRouter.dismissAll()
        bookmarkCapture = nil
        downloadPreviewURL = nil
        renameTab = nil; renameText = ""; addressText = ""; addressSelection = nil
        tabGroupSettingsPresented = false
        findNavigatorPresented = false
        // The private session is over: a reopened tab switcher must not keep
        // claiming private content, or the private scene shield clears it again
        // right after it appeared.
        tabSwitcherMode = .normal
        browser.prepareForInactiveScene()
    }
}
