import Foundation
import XCTest
@testable import AhoiMobileCore

@MainActor
final class MobilePageInspectorTests: XCTestCase {
    func testAcceptsOnlyWebHosts() {
        XCTAssertEqual(MobilePageInspector.canonicalOrigin("https://Example.COM/path"), "https://example.com")
        XCTAssertEqual(MobilePageInspector.canonicalOrigin("https://example.com:443/a"), "https://example.com")
        XCTAssertEqual(MobilePageInspector.canonicalOrigin("http://example.com:8080/a"), "http://example.com:8080")
        XCTAssertNil(MobilePageInspector.canonicalOrigin("file:///private/document"))
        XCTAssertNil(MobilePageInspector.canonicalOrigin("javascript:alert(1)"))
        XCTAssertNil(MobilePageInspector.canonicalOrigin("https://user@example.test"))
    }

    func testInvalidPersistedStateIsDiscarded() throws {
        let name = "MobilePageInspectorTests-\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: name))
        defer { defaults.removePersistentDomain(forName: name) }
        let invalid = """
        {"baselines":[{"id":"00000000-0000-0000-0000-000000000000","origin":"https://bad host","documentHash":"0000000000000000","selector":"body","fingerprint":"not-a-hash","createdAt":0}],"hiddenSelectorsByOrigin":{"https://example.test":["body > div:nth-of-type(1)","body;alert(1)"]}}
        """
        defaults.set(try XCTUnwrap(invalid.data(using: .utf8)), forKey: "AhoiMobile.Device.PageInspector.v3")

        let inspector = MobilePageInspector(defaults: defaults)

        XCTAssertTrue(inspector.baselines.isEmpty)
        XCTAssertTrue(inspector.baselines(for: "https://example.test").isEmpty)
    }

    func testRestoresDocumentBoundBaselineWithoutURLText() throws {
        let name = "MobilePageInspectorTests-\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: name))
        defer { defaults.removePersistentDomain(forName: name) }
        let stored = """
        {"baselines":[{"id":"00000000-0000-0000-0000-000000000001","origin":"https://example.test","documentHash":"0123456789abcdef","selector":"body > p:nth-of-type(1)","fingerprint":"fedcba9876543210","createdAt":0}],"hiddenSelectorsByOrigin":{}}
        """
        defaults.set(try XCTUnwrap(stored.data(using: .utf8)), forKey: "AhoiMobile.Device.PageInspector.v3")

        let baseline = try XCTUnwrap(MobilePageInspector(defaults: defaults).baselines.first)

        XCTAssertEqual(baseline.origin, "https://example.test")
        XCTAssertEqual(baseline.documentHash, "0123456789abcdef")
        XCTAssertFalse(String(describing: baseline).contains("/article"))
    }
}
