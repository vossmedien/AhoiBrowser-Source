import SwiftUI
import XCTest
@testable import AhoiMobileCore

final class MobileThumbNavigationTests: XCTestCase {
    @MainActor
    func testNeverSelectsOutsideRowsOrOnReturnToButton() {
        func row(_ distance: CGFloat, x: CGFloat = 0) -> Int? {
            MobileSidebarScrubber.index(CGSize(width: x, height: -distance), count: 3)
        }
        XCTAssertNil(row(0))
        XCTAssertNil(row(35))
        XCTAssertEqual(row(60), 0)
        XCTAssertEqual(row(110), 1)
        XCTAssertEqual(row(170), 2)
        XCTAssertNil(row(200))
        XCTAssertNil(row(60, x: 200))
    }
}
