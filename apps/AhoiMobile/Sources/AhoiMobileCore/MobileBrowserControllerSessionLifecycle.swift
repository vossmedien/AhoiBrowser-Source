import Foundation

extension MobileBrowserController {
    public func discardInactivePages(keeping maximumLivePages: Int) {
        let limit = max(1, maximumLivePages)
        let previousLivePageCount = pages.count
        let rankedTabs = tabs.enumerated().sorted { lhs, rhs in
            let lhsIsSelected = lhs.element.id == selectedTabID
            let rhsIsSelected = rhs.element.id == selectedTabID
            if lhsIsSelected != rhsIsSelected { return lhsIsSelected }
            if lhs.element.lastActiveAt != rhs.element.lastActiveAt {
                return lhs.element.lastActiveAt > rhs.element.lastActiveAt
            }
            if lhs.element.createdAt != rhs.element.createdAt {
                return lhs.element.createdAt > rhs.element.createdAt
            }
            return lhs.offset < rhs.offset
        }
        let keepIDs = Set(rankedTabs.prefix(limit).map(\.element.id))
        for id in Array(pages.keys) where !keepIDs.contains(id) {
            forgetOpenerIfPageMovedOn(id)
            permissionCoordinator.cancelPending(forTabID: id)
            pages.removeValue(forKey: id)
            dropPageTranslation(for: id)
            dialogPresenters.removeValue(forKey: id)?.cancelPending()
            linkInteractionCoordinators.removeValue(forKey: id)?.invalidate()
            if pendingLink?.sourceTabID == id { pendingLink = nil }
            websiteDataStores.removeValue(forKey: id)
            navigationObservationTasks.removeValue(forKey: id)?.cancel()
            pageFailures.removeValue(forKey: id)
            expectedPolicyCancellationTabIDs.remove(id)
            faviconFetchInFlight.removeValue(forKey: id)
            faviconAttemptedDocumentURLs.removeValue(forKey: id)
            navigationDocumentGenerations.removeValue(forKey: id)
            clearSharedNavigation(for: id)
#if DEBUG
            uiTestRetryResponses.removeValue(forKey: id)
#endif
        }
        performanceRecorder.recordDiscard(
            removedPages: previousLivePageCount - pages.count,
            pressure: resourcePressure(forLivePageLimit: limit),
            observedLivePagesBeforeDiscard: previousLivePageCount,
            normalTabs: normalTabs.count,
            privateTabs: privateTabs.count,
            livePages: pages.count
        )
    }

    func updateSelectedMetadata(url: URL?, title: String?) {
        guard let selectedTabID,
              let index = tabs.firstIndex(where: { $0.id == selectedTabID }) else { return }
        if let url, (try? MobileBrowserInputRouter.validateWebURL(url)) != nil {
            guard let newValue = MobileTabRecord.normalizedURLString(url.absoluteString) else {
                return
            }
            if tabs[index].url != newValue {
                tabs[index].faviconData = nil
                faviconFetchInFlight.removeValue(forKey: selectedTabID)
                faviconAttemptedDocumentURLs.removeValue(forKey: selectedTabID)
                tabs[index].url = newValue
            }
        }
        if let title, !title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            tabs[index].title = MobileTabRecord.normalizedTitle(title)
        }
        tabs[index].lastActiveAt = Date()
        persistSoon()
    }

    func persistSoon() {
        guard sessionWritesEnabled else { return }
        sessionRevision &+= 1
        let revision = sessionRevision
        let snapshot = persistentSnapshot()
        Task {
            do {
                try await saveCoordinator.enqueue(snapshot, revision: revision)
            } catch {
                await MainActor.run {
                    self.lastError = MobileBrowserSessionFailurePresentation.saveMessage
                }
            }
        }
    }

    func persistentSnapshot() -> MobileBrowserSessionSnapshot {
        let persistentTabs = normalTabs
        let persistentSelection = persistentTabs.contains { $0.id == selectedTabID }
            ? selectedTabID
            : persistentTabs.last?.id
        return MobileBrowserSessionSnapshot(
            tabs: persistentTabs,
            selectedTabID: persistentSelection
        )
    }

    func recordLaunchCompletion() {
        performanceRecorder.completeLaunch(
            normalTabs: normalTabs.count,
            privateTabs: privateTabs.count,
            livePages: pages.count
        )
    }

    func recordTabState() {
        performanceRecorder.recordTabState(
            normalTabs: normalTabs.count,
            privateTabs: privateTabs.count,
            livePages: pages.count
        )
    }

    private func resourcePressure(
        forLivePageLimit limit: Int
    ) -> MobileBrowserResourcePressure {
        if limit <= MobileBrowserPerformanceBudget.releaseDiagnostic
            .maximumLivePagesAfterMemoryWarning {
            return .memoryWarning
        }
        if limit <= MobileBrowserPerformanceBudget.releaseDiagnostic
            .maximumLivePagesBackground {
            return .background
        }
        return .foreground
    }
}
