import Foundation
import Combine
import SwiftUI
import WebKit

extension AhoiMobileBrowserView {
    /// Only normal, active work may reach the persistent Harbor Deck. Private
    /// downloads and all private page state remain absent by construction.
    func refreshMediaCard() {
        let visible = scenePhase == .active && !isAnyPresentationVisible && selectedMode == .normal
            && !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID)
        harborMediaProbe.refresh(tab: browser.selectedTab, page: browser.selectedPage, isVisible: visible)
    }

    /// The media probe is supplied only while the browser surface is visible.
    /// A normal download remains the more actionable status when both exist.
    func harborDeckActivity(media: MobileHarborMediaStatus?) -> MobileHarborDeckActivity? {
        guard selectedMode == .normal else { return nil }
        if let download = downloads.downloads.first(where: {
            !$0.isPrivate && ($0.status == .starting || $0.status == .downloading)
        }) {
            return .download(name: download.suggestedFilename, progress: download.progressFraction)
        }
        return media.map {
            .media(title: $0.title, detail: $0.detail, progress: $0.progress, isPlaying: $0.isPlaying)
        }
    }

    func activateHarborDeckActivity(_ activity: MobileHarborDeckActivity) {
        guard selectedMode == .normal else { return }
        switch activity {
        case .download:
            presentationRouter.present(.downloads)
        case .media:
            guard harborMediaProbe.status?.tabID == browser.selectedTabID else { return }
            Task {
                await browser.toggleSelectedMediaPlayback()
                refreshMediaCard()
            }
        case .reading:
            presentationRouter.present(.browserActions)
        }
    }
}

struct MobileHarborMediaStatus: Equatable {
    let tabID: UUID
    let title: String
    let detail: String
    let progress: Double?
    let isPlaying: Bool
}

/// One bounded DOM snapshot for the visible, loaded normal tab. The lifecycle
/// owner calls `refresh` after a navigation finishes or a tab becomes visible;
/// this type never starts a timer or leaves a listener in page content.
@MainActor
final class MobileHarborMediaProbe: ObservableObject {
    @Published private(set) var status: MobileHarborMediaStatus?

    static let contentWorld = WKContentWorld.world(name: "AhoiHarborMedia")
    private var task: Task<Void, Never>?
    private var generation = 0

    deinit { task?.cancel() }

    func refresh(tab: MobileTabRecord?, page: WebPage?, isVisible: Bool) {
        generation &+= 1
        let request = generation
        task?.cancel()
        status = nil
        guard isVisible,
              let tab, tab.mode == .normal,
              let url = tab.url, let page,
              !page.isLoading, page.url?.absoluteString == url else {
            status = nil
            return
        }
        task = Task { [weak self, weak page] in
            guard let page else { return }
            let value = try? await page.callJavaScript(
                Self.snapshotScript, contentWorld: Self.contentWorld
            )
            guard !Task.isCancelled, let self, self.generation == request,
                  self.statusMatches(tab: tab, page: page, url: url) else { return }
            self.status = Self.parse(value, tabID: tab.id)
        }
    }

    func clear() {
        generation &+= 1
        task?.cancel()
        task = nil
        status = nil
    }

    private func statusMatches(tab: MobileTabRecord, page: WebPage, url: String) -> Bool {
        tab.mode == .normal && page.url?.absoluteString == url
    }

    private static func parse(_ value: Any?, tabID: UUID) -> MobileHarborMediaStatus? {
        guard let result = value as? [String: Any],
              let titleValue = result["title"] as? String,
              let isPlaying = result["isPlaying"] as? Bool else { return nil }
        let title = titleValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !title.isEmpty, title.utf16.count <= 180 else { return nil }
        let current = (result["current"] as? NSNumber)?.doubleValue
        let duration = (result["duration"] as? NSNumber)?.doubleValue
        let progress: Double? = duration.flatMap { duration in
            guard duration.isFinite, duration > 0, let current, current.isFinite else { return nil }
            return min(max(current / duration, 0), 1)
        }
        let detail = [current, duration].compactMap { $0 }.count == 2
            ? "\(clock(current!)) / \(clock(duration!))" : "Media"
        return MobileHarborMediaStatus(
            tabID: tabID, title: title, detail: detail,
            progress: progress, isPlaying: isPlaying
        )
    }

    private static func clock(_ time: Double) -> String {
        let seconds = Int(min(86_399, max(0, time.rounded(.down))))
        return String(format: "%d:%02d", seconds / 60, seconds % 60)
    }

    private static let snapshotScript = #"""
        return (() => {
          const media = [...document.querySelectorAll('video,audio')];
          const target = media.find((item) => !item.paused && !item.ended)
            ?? media.find((item) => item.readyState > 0);
          if (!target) return null;
          const title = (target.getAttribute('aria-label') || target.getAttribute('title')
            || document.title || 'Media').trim().slice(0, 180);
          const number = (value) => Number.isFinite(value) ? value : null;
          return { title, current: number(target.currentTime), duration: number(target.duration),
            isPlaying: !target.paused && !target.ended };
        })()
        """#
}

extension MobileBrowserController {
    /// A local best-effort media control for a Harbor card. It never injects
    /// into private pages and does not inspect page text or media metadata.
    func toggleSelectedMediaPlayback() async {
        guard selectedTab?.mode == .normal, let page = selectedPage else { return }
        _ = try? await page.callJavaScript(#"""
                return (async () => {
                  const media = [...document.querySelectorAll('video,audio')];
                  const target = media.find((item) => !item.paused && !item.ended) ?? media.find((item) => item.readyState > 0);
                  if (!target) return false;
                  if (target.paused) { await target.play().catch(() => {}); }
                  else { target.pause(); }
                  return true;
                })()
                """#, contentWorld: MobileHarborMediaProbe.contentWorld)
    }
}
