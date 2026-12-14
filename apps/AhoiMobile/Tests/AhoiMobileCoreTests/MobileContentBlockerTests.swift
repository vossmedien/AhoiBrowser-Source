import XCTest
@testable import AhoiMobileCore

final class MobileContentBlockerTests: XCTestCase {
    @MainActor
    func testFullExceptionListAllowsRepeatAndRemovalButNoNewHost() throws {
        let full = Set((0..<64).map { "site\($0).example" })
        let update = MobileContentBlocker.updatedExceptions
        XCTAssertEqual(update(full, "site0.example", false), full)
        XCTAssertNil(update(full, "extra.example", false))
        let reduced = try XCTUnwrap(update(full, "site0.example", true))
        XCTAssertEqual(reduced, full.subtracting(["site0.example"]))
        XCTAssertEqual(update(reduced, "extra.example", false), reduced.union(["extra.example"]))
    }

    @MainActor
    func testOtherTabCannotRelaxProtectionDuringNavigation() {
        let apply = MobileContentBlocker.canApplyChange
        XCTAssertFalse(apply("news.example", "other.example", false, false))
        XCTAssertFalse(apply("news.example", "news.example", true, false))
        XCTAssertTrue(apply("news.example", "news.example", true, true))
        XCTAssertTrue(apply("news.example", "news.example", false, false))
    }

    @MainActor
    func testOnlySameHostCanKeepExceptionBeforeCommit() {
        let host = MobileContentBlocker.provisionalExceptionHost
        XCTAssertEqual(host("News.Example", "news.example"), "news.example")
        XCTAssertNil(host("news.example", "other.example"))
        XCTAssertNil(host("news.example", "sub.news.example"))
        XCTAssertNil(host(nil, "news.example"))
        XCTAssertNil(host("news.example", nil))
    }

    @MainActor
    func testExceptionHostIsExactAndRejectsControlCharacters() {
        XCTAssertEqual(MobileContentBlocker.canonicalHost("News.Example"), "news.example")
        XCTAssertEqual(MobileContentBlocker.canonicalHost("ads.news.example"), "ads.news.example")
        XCTAssertNil(MobileContentBlocker.canonicalHost("news.example\nother.example"))
        XCTAssertNil(MobileContentBlocker.canonicalHost(""))
    }
}
