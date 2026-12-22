import Foundation
import WebKit

/// Per-tab page display settings: desktop-site user agent and text scale.
extension MobileBrowserController {
    /// Reapplies a normal tab's device-local origin preference only after a
    /// committed document finished. Private and separated tabs retain nothing.
    func applySavedSiteDisplaySettings(on page: WebPage, tabID: UUID) async {
        guard let tab = tabs.first(where: { $0.id == tabID }),
              tab.mode == .normal, !isSeparatedWorkspace(tab.workspaceID),
              page.url?.absoluteString == tab.url else { return }
        let zoom = MobileSitePreferences.shared.values(for: page.url).zoom
        guard zoom != 100 else { return }
        _ = try? await page.callJavaScript(
            "document.documentElement.style.webkitTextSizeAdjust = value + '%'",
            arguments: ["value": zoom]
        )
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
        return await setTextScale(next, on: page)
    }

    /// Private pages retain the adjustment only for their live document. The
    /// normal, shared browser profile also records it per origin.
    func setTextScale(_ requestedScale: Int, on page: WebPage? = nil) async -> Int {
        guard let page = page ?? selectedPage else { return 100 }
        let originalURL = page.url
        let next = min(Self.textScaleRange.upperBound, max(Self.textScaleRange.lowerBound, requestedScale))
        _ = try? await page.callJavaScript(
            "document.documentElement.style.webkitTextSizeAdjust = value + '%'",
            arguments: ["value": next]
        )
        if selectedPage === page, page.url == originalURL, selectedTab?.mode == .normal, !isSeparatedWorkspace(selectedTab?.workspaceID) {
            MobileSitePreferences.shared.setZoom(next, for: page.url)
        }
        return next
    }
}
