import XCTest
@testable import AhoiMobileCore

final class MobileSitePreferencesTests: XCTestCase {
    @MainActor
    func testZoomIsBoundedAndDefaultHTTPSPortSharesOneOrigin() {
        let name = "MobileSitePreferencesTests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: name)!
        defer { defaults.removePersistentDomain(forName: name) }
        let preferences = MobileSitePreferences(defaults: defaults)
        let first = URL(string: "https://Example.test:443/path?query=1")!
        let sameOrigin = URL(string: "https://example.test/other")!

        preferences.setZoom(999, for: first)

        XCTAssertEqual(preferences.values(for: sameOrigin).zoom, 200)
        XCTAssertEqual(preferences.originLabel(for: first), "https://example.test")
    }

    @MainActor
    func testReturningToDefaultsRemovesPersistedSiteEntry() {
        let name = "MobileSitePreferencesTests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: name)!
        defer { defaults.removePersistentDomain(forName: name) }
        let preferences = MobileSitePreferences(defaults: defaults)
        let url = URL(string: "https://example.test")!

        preferences.setCameraBlocked(true, for: url)
        preferences.setCameraBlocked(false, for: url)

        XCTAssertNil(defaults.data(forKey: "AhoiMobile.Device.SitePreferences.v1"))
    }
}
