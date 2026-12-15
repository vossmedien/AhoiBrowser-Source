import Foundation
import WebKit

/// Per-tab page display settings: desktop-site user agent and text scale.
extension MobileBrowserController {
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
        _ = try? await page.callJavaScript(
            "document.documentElement.style.webkitTextSizeAdjust = value + '%'",
            arguments: ["value": next]
        )
        return next
    }
}
