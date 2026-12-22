import Foundation
import WebKit
import AhoiCloudKitSpike

extension MobileBrowserController {
    func page(for tabID: UUID, createIfBlank: Bool = false) -> WebPage? {
        if let page = pages[tabID] { return page }
        guard let record = tabs.first(where: { $0.id == tabID }) else { return nil }
        guard createIfBlank || record.url != nil else { return nil }
        let page = makePage(tabID: tabID, mode: record.mode)
        pages[tabID] = page
        observeNavigations(of: page, tabID: tabID)
        if record.url != nil {
            guard let url = Self.validatedRecoveryURL(for: record) else {
                pageFailures[tabID] = .invalidURL
                return page
            }
            page.load(url)
        }
        return page
    }

    var selectedContentBlockerHost: String? {
        guard selectedPageFailure == nil, !selectedPageIsRetrying,
              let page = selectedPage, !page.isLoading,
              let url = page.backForwardList.currentItem?.url else { return nil }
        return MobileContentBlocker.canonicalHost(url.host)
    }

    var selectedContentBlockingEnabled: Bool? {
        guard let host = selectedContentBlockerHost,
              let mode = selectedTab?.mode else { return nil }
        return contentBlocker.isBlocking(host: host, mode: mode)
    }

    func setSelectedContentBlockingEnabled(_ enabled: Bool) -> Bool {
        guard let host = selectedContentBlockerHost,
              let mode = selectedTab?.mode,
              contentBlocker.setBlocking(enabled, for: host, mode: mode) else {
            return false
        }
        // A setting change on another tab must not reapply a previous
        // host's exception while a cross-host load or redirect is pending.
        for tab in tabs where tab.mode == mode {
            guard let page = pages[tab.id],
                  let controller = linkInteractionCoordinators[tab.id]?.userContentController,
                  MobileContentBlocker.canApplyChange(
                    host: host, committed: page.backForwardList.currentItem?.url.host,
                    loading: page.isLoading, enabling: enabled
                  ) else { continue }
            contentBlocker.configure(controller, host: host, mode: mode)
        }
        selectedPage?.reload()
        return true
    }

    // WebPage.url may still be provisional. Only a committed main document
    // can opt out. On redirects protect the page until the new host commits.
    func reconcileContentBlocker(page: WebPage, tabID: UUID, protectUntilCommit: Bool = false) {
        guard let controller = linkInteractionCoordinators[tabID]?.userContentController,
              let mode = tabs.first(where: { $0.id == tabID })?.mode ??
                (linkPreview?.id == tabID ? linkPreview?.link.sourceMode : nil) else { return }
        let host = protectUntilCommit ? nil : page.backForwardList.currentItem?.url.host
        contentBlocker.configure(controller, host: host, mode: mode)
    }

    func observeNavigations(of page: WebPage, tabID: UUID) {
        guard pages[tabID] === page,
              tabs.contains(where: { $0.id == tabID }) else {
            return
        }
        navigationObservationTasks.removeValue(forKey: tabID)?.cancel()
        navigationDocumentGenerations[tabID, default: 0] &+= 1
        let initialGeneration = navigationDocumentGenerations[tabID, default: 0]
        // Apple documents that a navigation sequence starts tracking when it
        // is created. Capture it synchronously before callers invoke load(); a
        // MainActor Task may otherwise start after an immediate DNS/URL error.
        let initialNavigations = page.navigations
        navigationObservationTasks[tabID] = Task { @MainActor [weak self, weak page] in
            guard let self, let page else { return }
            var callbackGeneration = initialGeneration
            var recoveryGate = MobileWebContentRecoveryGate()
            var pendingRecoveryURL: URL?
            var navigations = initialNavigations

            while !Task.isCancelled {
                do {
                    if let recoveryURL = pendingRecoveryURL {
                        guard self.isCurrentNavigationCallback(
                            page: page,
                            tabID: tabID,
                            generation: callbackGeneration
                        ) else { return }
                        pendingRecoveryURL = nil
                        navigations = page.navigations
                        // A fresh URL load is an idempotent GET. It restores a
                        // terminated content process without resubmitting a
                        // possibly state-changing form request.
                        page.load(recoveryURL)
                    }

                    for try await event in navigations {
                        guard !Task.isCancelled,
                              self.isCurrentNavigationCallback(
                                  page: page,
                                  tabID: tabID,
                                  generation: callbackGeneration
                              ) else {
                            return
                        }
                        switch event {
                        case .startedProvisionalNavigation:
                            self.navigationDocumentGenerations[tabID, default: 0] &+= 1
                            callbackGeneration = self.navigationDocumentGenerations[
                                tabID,
                                default: 0
                            ]
                            self.beginSharedNavigation(tabID: tabID, generation: callbackGeneration)
                            self.resetTransientNavigationState(for: tabID)
                            self.pageFailures.removeValue(forKey: tabID)
                        case .committed:
                            self.reconcileContentBlocker(page: page, tabID: tabID)
                            self.pageFailures.removeValue(forKey: tabID)
                            self.commitSharedNavigation(tabID: tabID, generation: callbackGeneration,
                                                        url: page.url, title: page.title)
                        case .finished:
                            self.reconcileContentBlocker(page: page, tabID: tabID)
                            recoveryGate.resetAfterFinishedNavigation()
                            self.expectedPolicyCancellationTabIDs.remove(tabID)
                            self.pageFailures.removeValue(forKey: tabID)
                            self.commitSharedNavigation(tabID: tabID, generation: callbackGeneration,
                                                        url: page.url, title: page.title)
                            guard self.isCurrentNavigationCallback(page: page, tabID: tabID,
                                                                   generation: callbackGeneration) else { return }
#if DEBUG
                            if ProcessInfo.processInfo.arguments.contains(MobileWebExtensionRuntime.launchArgument) {
                                await MobileWebExtensionPopupAnchor.probe(page: page)
                            }
#endif
                            if let tab = self.tabs.first(where: { $0.id == tabID }),
                               tab.mode == .normal, !self.isSeparatedWorkspace(tab.workspaceID) {
                                await self.applySavedSiteDisplaySettings(on: page, tabID: tabID)
                                guard self.isCurrentNavigationCallback(page: page, tabID: tabID,
                                                                        generation: callbackGeneration) else { return }
                                await MobilePageInspector.shared.handleFinishedNavigation(on: page, isPrivate: false)
                                guard self.isCurrentNavigationCallback(page: page, tabID: tabID,
                                                                        generation: callbackGeneration) else { return }
                            }
                            await self.sampleWebsiteTint(from: page, tabID: tabID)
                            guard self.isCurrentNavigationCallback(
                                page: page,
                                tabID: tabID,
                                generation: callbackGeneration
                            ) else { return }
                        case .receivedServerRedirect:
                            self.reconcileContentBlocker(page: page, tabID: tabID, protectUntilCommit: true)
                        @unknown default:
                            break
                        }
                    }
                    return
                } catch {
                    guard !Task.isCancelled,
                          self.isCurrentNavigationCallback(
                              page: page,
                              tabID: tabID,
                              generation: callbackGeneration
                          ) else {
                        return
                    }
                    self.reconcileContentBlocker(page: page, tabID: tabID, protectUntilCommit: page.isLoading)
                    let expectedPolicyCancellation =
                        self.expectedPolicyCancellationTabIDs.remove(tabID) != nil
                    switch MobileNavigationObservationFailurePolicy.action(
                        expectedPolicyCancellation: expectedPolicyCancellation,
                        isNavigationCancellation: Self.isNavigationCancellation(error)
                    ) {
                    case .resubscribeAfterCancellation:
                        self.cancelSharedNavigation(for: tabID,
                            failedURL: Self.validatedNavigationFailureURL(error))
                        if !expectedPolicyCancellation || self.pageFailures[tabID] == nil {
                            self.pageFailures.removeValue(forKey: tabID)
                        }
                        // Downloads, stopLoading(), and superseded in-page
                        // loads can all cancel a WebKit navigation sequence.
                        // Rebind after yielding so later page-owned navigation
                        // remains observable without spinning on a completed
                        // AsyncSequence.
                        let resubscribeGeneration = callbackGeneration
                        Task { @MainActor [weak self, weak page] in
                            await Task.yield()
                            guard let self, let page,
                                  self.isCurrentNavigationCallback(
                                      page: page,
                                      tabID: tabID,
                                      generation: resubscribeGeneration
                                  ) else { return }
                            self.observeNavigations(of: page, tabID: tabID)
                        }
                        return
                    case .classifyFailure:
                        break
                    }
                    let classification = Self.navigationFailureClassification(error)
                    if let failedURL = Self.validatedNavigationFailureURL(error) {
                        self.commitSharedNavigation(tabID: tabID, generation: callbackGeneration,
                                                    url: failedURL, title: nil)
                    }
                    self.clearSharedNavigation(for: tabID)
                    self.retainNavigationFailureDestination(
                        from: error,
                        tabID: tabID
                    )
                    if let tab = self.tabs.first(where: { $0.id == tabID }),
                       let recoveryURL = Self.validatedRecoveryURL(
                           for: tab,
                           preferredURL: page.url
                       ),
                       recoveryGate.claim(for: classification) {
                        self.pageFailures.removeValue(forKey: tabID)
                        pendingRecoveryURL = recoveryURL
                        continue
                    }
                    self.pageFailures[tabID] = classification.pageFailureKind
                    return
                }
            }
        }
    }

    private func isCurrentNavigationCallback(
        page: WebPage,
        tabID: UUID,
        generation: UInt64
    ) -> Bool {
        MobileNavigationCallbackValidity.accepts(
            expectedGeneration: generation,
            currentGeneration: navigationDocumentGenerations[tabID],
            tabExists: tabs.contains(where: { $0.id == tabID }),
            pageIsCurrent: pages[tabID] === page
        )
    }

    private func retainNavigationFailureDestination(
        from error: Error,
        tabID: UUID
    ) {
        guard let failedURL = Self.validatedNavigationFailureURL(error),
              let tabIndex = tabs.firstIndex(where: { $0.id == tabID }),
              MobileNavigationFailureDestinationPolicy.apply(
                  failedURL,
                  to: &tabs[tabIndex]
              ) else {
            return
        }
        faviconFetchInFlight.removeValue(forKey: tabID)
        faviconAttemptedDocumentURLs.removeValue(forKey: tabID)
        persistSoon()
    }

    private func resetTransientNavigationState(for tabID: UUID) {
        expectedPolicyCancellationTabIDs.remove(tabID)
        permissionCoordinator.cancelPending(forTabID: tabID)
        httpAuthenticationCoordinator.cancelPending(forTabID: tabID)
        dialogPresenters[tabID]?.cancelPending()
        if pendingLink?.sourceTabID == tabID {
            pendingLink = nil
        }
        if pendingExternalOpen?.sourceTabID == tabID {
            pendingExternalOpen = nil
        }
        faviconFetchInFlight.removeValue(forKey: tabID)
        faviconAttemptedDocumentURLs.removeValue(forKey: tabID)
    }

    /// `workspaceID` names the session owner when `tabID` has no tab record
    /// yet (Peek); otherwise the record's Workspace selects the store.
    func makePage(
        tabID: UUID,
        mode: MobileBrowsingMode,
        workspaceID explicitWorkspaceID: WorkspaceID? = nil
    ) -> WebPage {
        var configuration = WebPage.Configuration()
        let websiteDataStore: WKWebsiteDataStore
        if mode == .privateBrowsing {
            if let privateWebsiteDataStore {
                websiteDataStore = privateWebsiteDataStore
            } else {
                let created = WKWebsiteDataStore.nonPersistent()
                privateWebsiteDataStore = created
                websiteDataStore = created
            }
        } else if let workspaceID = tabs.first(where: { $0.id == tabID })?.workspaceID
                    ?? explicitWorkspaceID,
                  isSeparatedWorkspace(workspaceID),
                  let separated = separatedWorkspaceDataStores?.dataStore(
                      for: workspaceID.rawValue
                  ) {
            websiteDataStore = separated
        } else {
            websiteDataStore = normalWebsiteDataStore
        }
        websiteDataStores[tabID] = websiteDataStore
        configuration.websiteDataStore = websiteDataStore
        let contentController = configuration.userContentController
        contentBlocker.configure(contentController, host: nil, mode: mode)
        configuration.upgradeKnownHostsToHTTPS = true
        // MOB-EXT-01 spike (ADR 0012): only with `-AhoiWebExtensionSpike`.
        MobileWebExtensionRuntime.shared.attach(
            to: &configuration,
            mode: mode,
            usesDefaultWebsiteDataStore: websiteDataStore === normalWebsiteDataStore
        )
        // Certificate trust and ATS policy deliberately stay with WebKit's
        // default handling. Never install a permissive challenge override.
        configuration.mediaPlaybackBehavior = .allowsInlinePlayback
        configuration.deviceSensorAuthorization = .init { [weak self] permission, _, origin in
            guard let self,
                  self.selectedTabID == tabID,
                  self.tabs.contains(where: { $0.id == tabID }) else {
                return .deny
            }
            if MobileSitePreferences.shared.blocks(
                permission: permission, origin: origin,
                isPrivate: mode == .privateBrowsing || self.isSeparatedWorkspace(self.selectedTab?.workspaceID)
            ) { return .deny }
            return await self.permissionCoordinator.request(
                permission: permission,
                origin: origin,
                tabID: tabID
            )
        }
        let linkCoordinator = MobileLinkInteractionCoordinator(
            userContentController: configuration.userContentController
        ) { [weak self] url, sourceOrigin in
            guard let self,
                  let sourceTab = self.tabs.first(where: { $0.id == tabID }) else {
                return
            }
            self.pendingLink = MobilePendingLink(
                url: url,
                sourceTabID: tabID,
                sourceOrigin: sourceOrigin,
                workspaceID: sourceTab.workspaceID,
                sourceMode: sourceTab.mode
            )
        }
        linkInteractionCoordinators[tabID] = linkCoordinator
        // Retained by the page's content controller for the page's lifetime.
        _ = MobileTabMuteBridge(userContentController: configuration.userContentController) { [weak self] in
            self?.isTabMuted(tabID) ?? false
        }

        let policy = MobileNavigationPolicyHandler()
        let dataStoreID = websiteDataStore.identifier
        policy.onAuthenticationChallenge = { [weak self] challenge in
            guard let self else {
                return (.cancelAuthenticationChallenge, nil)
            }
            let space = challenge.protectionSpace
            let request = MobileHTTPAuthenticationRequest(
                tabID: tabID,
                host: space.host,
                realm: space.realm,
                isPrivate: mode == .privateBrowsing,
                isSecure: space.protocol?.lowercased() == "https",
                previousFailureCount: challenge.previousFailureCount,
                port: space.port,
                dataStoreID: dataStoreID
            )
            return await self.httpAuthenticationCoordinator.request(
                request,
                mayPrompt: self.selectedTabID == tabID
                    && self.tabs.contains { $0.id == tabID }
            )
        }
        let dialogPresenter = MobileWebDialogPresenter()
        dialogPresenters[tabID] = dialogPresenter
        policy.onOpenNewTab = { [weak self] url in
            guard let self,
                  let sourceTab = self.tabs.first(where: { $0.id == tabID }) else { return }
            let openedID = self.createTab(
                url: url,
                workspaceID: sourceTab.workspaceID,
                mode: mode
            )
            self.openerTabIDs[openedID] = tabID
        }
        policy.onExternalScheme = { [weak self] url, origin in
            guard let self,
                  self.selectedTabID == tabID,
                  self.tabs.contains(where: { $0.id == tabID }) else {
                return
            }
            self.pendingExternalOpen = MobilePendingExternalOpen(
                url: url,
                origin: origin,
                sourceTabID: tabID
            )
        }
        policy.onBlockedNavigation = { [weak self] _ in
            guard let self, self.selectedTabID == tabID else { return }
            self.lastError = CompanionL10n.string(
                "browser.error.blocked_scheme",
                fallback: "AhoiBrowser only opens safe web links and approved app links."
            )
        }
        policy.onHTTPFailure = { [weak self] url, _, failure in
            guard let self else { return }
            if self.linkPreview?.id == tabID {
                self.linkPreview?.failure = failure
                return
            }
            guard let tabIndex = self.tabs.firstIndex(where: { $0.id == tabID }) else {
                return
            }
            self.expectedPolicyCancellationTabIDs.insert(tabID)
            self.pageFailures[tabID] = failure
            if MobileNavigationFailureDestinationPolicy.apply(
                url,
                to: &self.tabs[tabIndex]
            ) {
                self.faviconFetchInFlight.removeValue(forKey: tabID)
                self.faviconAttemptedDocumentURLs.removeValue(forKey: tabID)
                self.persistSoon()
            }
        }
        policy.onDownload = { [weak self] request, sourceOrigin in
            guard let self,
                  self.tabs.contains(where: { $0.id == tabID }) else { return }
            self.expectedPolicyCancellationTabIDs.insert(tabID)
            self.pageFailures.removeValue(forKey: tabID)
            self.downloadCoordinator.start(
                request: request,
                websiteDataStore: websiteDataStore,
                initiatingOrigin: sourceOrigin,
                isPrivate: mode == .privateBrowsing
            )
        }
        policy.onDownloadRejected = { [weak self] url, initiatingOrigin, reason in
            guard let self,
                  self.tabs.contains(where: { $0.id == tabID }) else { return }
            let message: String
            switch reason {
            case .unsafeMethod(let method):
                message = CompanionL10n.format(
                    "browser.download.error.unsafe_method",
                    fallback: "AhoiBrowser did not repeat this %@ download request because it could submit data twice.",
                    method
                )
            case .unmatchedResponse:
                message = CompanionL10n.string(
                    "browser.download.error.unmatched_response",
                    fallback: "AhoiBrowser could not safely match this download response to its original request, so no request was repeated."
                )
            }
            self.expectedPolicyCancellationTabIDs.insert(tabID)
            self.pageFailures.removeValue(forKey: tabID)
            self.lastError = message
            guard let url else { return }
            self.downloadCoordinator.recordFailure(
                sourceURL: url,
                initiatingOrigin: initiatingOrigin,
                isPrivate: mode == .privateBrowsing,
                message: message
            )
        }
        let page = WebPage(
            configuration: configuration,
            navigationDecider: policy,
            dialogPresenter: dialogPresenter
        )
        policy.onAllowedMainFrameNavigation = { [weak self, weak page] url, kind in
            guard let self, let page else { return }
            let isPreview = self.linkPreview?.id == tabID && self.linkPreview?.page === page
            let isAdopting = self.stagedLinkPreviewAdoption?.page === page
            guard isPreview || isAdopting || self.pages[tabID] === page else { return }
            let host = MobileContentBlocker.provisionalExceptionHost(
                committed: page.backForwardList.currentItem?.url.host, destination: url.host
            )
            self.contentBlocker.configure(contentController, host: host, mode: mode)
            if isAdopting { return }
            if isPreview {
                self.linkPreview?.failure = nil
                return
            }
            self.noteAllowedSharedNavigation(tabID: tabID, url: url, kind: kind)
        }
        return page
    }

}
