import Foundation
import SwiftUI
import WebKit
import UIKit
import Combine
import AhoiCloudKitSpike

public struct AhoiMobileBrowserView: View {
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var permissions: MobilePermissionCoordinator
    @ObservedObject var httpAuthentication: MobileHTTPAuthenticationCoordinator
    @ObservedObject var downloads: MobileDownloadCoordinator
    @ObservedObject var privateLock: MobilePrivateSessionLock
    @Environment(\.horizontalSizeClass) var horizontalSizeClass
    @Environment(\.scenePhase) var scenePhase
    @Environment(\.accessibilityReduceMotion) var reduceMotion
    @Environment(\.colorScheme) var colorScheme
    @Environment(\.mobileBrowserCommandRouter) var commandRouter
    @StateObject var presentationRouter = MobilePresentationRouter()
    @State var bookmarkCapture: MobileBookmarkCapture?
    @State var afterBrowserActions: (@MainActor () -> Void)?
    @State var harborDeckCollapsed = false
    @State var harborDeckResetGeneration: UInt64 = 0
    @State var downloadPreviewURL: URL?
    @State var renameTab: MobileTabRecord?
    @State var renameText = ""
    /// The group settings sheet on top of the tab overview. The root owns it
    /// like `renameTab`, so the cancel key closes it before the overview.
    @State var tabGroupSettingsPresented = false
    @State var addressText = ""
    @State var addressSelection: TextSelection?
    /// The iPad address card and its keyboard have gone (see `addressOverlay`).
    @State var addressOverlayHidden = true
    @State var tabSwitcherMode: MobileBrowsingMode = .normal
    /// The in-page find bar is page chrome, not a modal presentation: it keeps
    /// its state while a sheet covers the page (unchanged behaviour).
    @State var findNavigatorPresented = false
    @State var columnVisibility: NavigationSplitViewVisibility = .all
    @State var toolbarIsNarrow = false
    /// Session and companion state loaded; system requests may open tabs (#69, #76).
    @State var systemIntegrationReady = false
    @AppStorage(CompanionSyncPreferences.enabledKey) var syncEnabled = false
    @AppStorage(MobileBrowserPreferences.searchEngineKey)
    var searchEngineRawValue = MobileSearchEngine.duckDuckGo.rawValue
    /// See `MobileFirstRun.claim`; offered once, after the session loaded.
    let showsFirstRun: Bool

    public init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        showsFirstRun: Bool = false
    ) {
        self.companionModel = companionModel
        self.browser = browser
        self.showsFirstRun = showsFirstRun
        _privateLock = ObservedObject(wrappedValue: companionModel.privateSessionLock)
        companionModel.privateSessionLock.sessionGeneration = { [weak browser] in
            guard let browser, !browser.privateTabs.isEmpty else { return nil }
            return browser.privateSessionGeneration
        }
        _syncEnabled = AppStorage(wrappedValue: false, CompanionSyncPreferences.enabledKey,
                                  store: companionModel.defaults)
        _searchEngineRawValue = AppStorage(wrappedValue: MobileSearchEngine.duckDuckGo.rawValue,
                                           MobileBrowserPreferences.searchEngineKey,
                                           store: companionModel.defaults)
        _permissions = ObservedObject(wrappedValue: browser.permissionCoordinator)
        _httpAuthentication = ObservedObject(wrappedValue: browser.httpAuthenticationCoordinator)
        _downloads = ObservedObject(wrappedValue: browser.downloadCoordinator)
    }

    public var body: some View {
        evidenceBoundLayer
            .mobileBrowserCommandRegistration(browserCommandActions, router: commandRouter)
            .background(MobileWebExtensionPopupAnchor(browser: browser).frame(width: 1, height: 1))
            .background(MobileBrowserKeyboardFocusAnchor(router: commandRouter).frame(width: 1, height: 1))
            .background(MobilePrivateSceneShield(
                title: CompanionL10n.string("browser.private.cover.title", fallback: "Private browsing protected"),
                message: CompanionL10n.string("browser.private.cover.message", fallback: "Return to AhoiBrowser to view this private tab."),
                lock: privateLock, privateContentVisible: { isPrivateContentVisible },
                presentationVisible: { isAnyPresentationVisible },
                prepareForInactive: { browser.prepareForInactiveScene() },
                dismissPrivatePresentations: dismissPrivatePresentations).frame(width: 0, height: 0)
                .id(ObjectIdentifier(privateLock)))
            .onChange(of: browser.privateTabs.count) { _, _ in privateLock.privateSessionChanged() }
            // UIKit's feedback generators stay silent when System Haptics is
            // off in Settings > Sounds & Haptics.
            .sensoryFeedback(trigger: browser.tabFeedback) { _, feedback in
                switch feedback.kind {
                case .none: nil
                case .switched: .selection
                case .closed: .impact(weight: .medium)
                case .reopened: .impact(weight: .light)
                }
            }
    }

    /// The E2E evidence overlay is a UI-test aid and must not ship in Release.
    @ViewBuilder
    var evidenceBoundLayer: some View {
#if DEBUG
        MobileE2EEvidenceOverlay(content: finalPresentationLayer)
            // `XCUIDevice.appearance` does not reach the app on the iOS 27
            // simulator; journeys that document dark mode ask for it here.
            .preferredColorScheme(MobileUITestColorScheme.requested)
#else
        finalPresentationLayer
#endif
    }

    var privacyLayer: some View {
        ZStack {
            adaptiveBrowserLayout
            addressOverlay
                .zIndex(9_000)
            if privatePrivacyCoverPresented {
                privatePrivacyCover
                    .zIndex(10_000)
            }
        }
        .environment(
            \.mobileBrowserReduceMotionOverride,
            resolvedPerformanceReduceMotionOverride
        )
        .transaction { transaction in
            if privatePrivacyCoverPresented {
                transaction.animation = nil
            }
        }
    }

    var lifecycleLayer: some View {
        privacyLayer.siteGroupLifecycle(browser)
        .task {
            let launchArguments = ProcessInfo.processInfo.arguments
#if DEBUG
            MobileAnimationProbe.startIfRequested(arguments: launchArguments)
#endif
            switch MobilePerformanceLaunchRequest.validate(arguments: launchArguments) {
            case let .valid(request):
#if DEBUG
                await browser.loadPerformanceFixture(request)
                await browser.runPerformanceWorkload(request)
#endif
                return
            case .invalid:
                return
            case .notRequested:
                break
            }
            // A link that launched the app waits for the session: route it too (#36).
            if browser.pendingStartupURL != nil {
                browser.linkRouting = await companionModel.loadSharedLinkRouting()?.source
            }
            await browser.load()
            // Marked only when it is shown at once; otherwise the next launch offers it.
            if showsFirstRun, !presentationRouter.hasPresentation,
               MobileFirstRun.markPresented(defaults: companionModel.defaults) {
                presentationRouter.present(.firstRun)
            }
            await companionModel.load()
#if DEBUG
            if launchArguments.contains("-AhoiUITestFixture") {
                // The fixture replaces the restored local population. Close
                // that population through the product path first, so its
                // temporary shared pages are tombstoned instead of returning
                // as dormant tabs and inflating the requested tab count.
                companionModel.suppressesDormantSharedMirrorsForUITestFixture = true
                await companionModel.closeAllPublishedMobileTabs()
                for tab in browser.normalTabs {
                    _ = await companionModel.closePublishedMobileTab(tab) {}
                }
                browser.loadUITestFixture()
                browser.loadUITestMediaFixtureIfRequested()
            }
            await companionModel.seedWorkspaceStructureForUITestIfRequested(browser: browser)
            await companionModel.seedSystemIntegrationForUITestIfRequested(browser: browser)
            if launchArguments.contains("-AhoiUITestOffline") {
                browser.loadUITestOfflineFailure()
            }
#endif
            systemIntegrationReady = true
            await companionModel.setSyncEnabled(syncEnabled)
            await companionModel.reconcilePublishedMobileTabs(browser)
#if DEBUG
            await companionModel.loadSyncVisibleUITestConflictIfRequested()
#endif
            await companionModel.sync()
        }
        .onOpenURL { url in
            // Widget links are system requests, never web links (#69).
            guard !MobileSystemRequestCenter.shared.submit(systemLink: url) else { return }
            browser.handleExternalURL(url)
        }
        .mobileSystemIntegration(
            browser: browser, model: companionModel, ready: systemIntegrationReady,
            enabled: !isPerformanceRuntime,
            searchTemplate: MobileSearchEngine.resolved(from: searchEngineRawValue).searchTemplate,
            openSharedPage: openSharedPage,
            didOpen: {
                presentationRouter.dismiss(.tabs)
                presentationRouter.dismiss(.library)
                reconcileSidebarTabs()
            }
        )
        .modifier(MobileSharedTabIntentBinding(browser: browser, model: companionModel, enabled: !isPerformanceRuntime))
        .onChange(of: companionModel.snapshot.treeNodes) { _, _ in
            companionModel.reconcileBrowserSharedProjection(browser)
            if !isPerformanceRuntime { companionModel.scheduleMobileSharedCapture(browser) }
        }
        .onChange(of: companionModel.snapshot.workspaces) { _, _ in
            companionModel.reconcileBrowserSharedProjection(browser)
            if !isPerformanceRuntime { companionModel.scheduleMobileSharedCapture(browser) }
        }
        .onChange(of: syncEnabled) { _, enabled in
            guard !isPerformanceRuntime else { return }
            Task { await companionModel.setSyncEnabled(enabled) }
        }
        .onChange(of: scenePhase) { _, phase in
            if phase != .active {
                browser.prepareForInactiveScene()
            }
            if phase == .background {
                browser.discardInactivePages(keeping: 2)
                flushSessionDuringBackgroundTransition()
            } else if phase == .active {
                expandHarborDeck()
                guard !isPerformanceRuntime else { return }
                Task {
                    await companionModel.reconcilePublishedMobileTabs(browser)
                    await companionModel.sync()
                }
            }
        }
        .task(id: scenePhase == .active && !isPerformanceRuntime) {
            // The archive runs only in the foreground, like a Mac window.
            guard scenePhase == .active, !isPerformanceRuntime else { return }
            let interval = MobileTabArchivePolicy.passInterval
            while !Task.isCancelled {
                await companionModel.runMobileAutoArchive(browser)
                try? await Task.sleep(for: .seconds(interval))
            }
        }
        .onReceive(NotificationCenter.default.publisher(
            for: UIApplication.didReceiveMemoryWarningNotification
        )) { _ in
            browser.discardInactivePages(keeping: 1)
            browser.tabPreviews.removeAll()
        }
    }

    var privatePrivacyCoverPresented: Bool {
        (scenePhase != .active || privateLock.isLocked) && isPrivateContentVisible
    }

    var privatePrivacyCover: some View {
        MobilePrivatePrivacyCoverView(accentTint: chromeTintColor)
    }

    var effectiveReduceMotion: Bool {
        reduceMotion || performanceReduceMotionOverride == true
    }

    var resolvedPerformanceReduceMotionOverride: Bool? {
        performanceReduceMotionOverride.map { reduceMotion || $0 }
    }

    var performanceReduceMotionOverride: Bool? {
        MobileWebExtensionPopupAnchor.reduceMotionProbe ?? MobilePerformanceLaunchRequest.currentReduceMotionOverride
    }

    var isPerformanceRuntime: Bool {
        MobilePerformanceLaunchRequest.isCurrentProcessPerformanceRun
    }

    func expandHarborDeck() {
        harborDeckResetGeneration &+= 1
        withAnimation(MobileBrowserChromeTheme.chromeAnimation(
            toCollapsed: false,
            reduceMotion: effectiveReduceMotion
        )) {
            harborDeckCollapsed = false
        }
    }
}
