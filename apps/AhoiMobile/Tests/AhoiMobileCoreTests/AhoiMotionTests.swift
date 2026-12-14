import XCTest
@testable import AhoiMobileCore

final class AhoiMotionTests: XCTestCase {
    func testTokensMatchTheSharedDesktopDurations() {
        XCTAssertEqual(AhoiMotion.Token.quick.duration, 0.12, accuracy: 0.0001)
        XCTAssertEqual(AhoiMotion.Token.standard.duration, 0.18, accuracy: 0.0001)
        XCTAssertEqual(AhoiMotion.Token.emphasized.duration, 0.24, accuracy: 0.0001)
        XCTAssertEqual(
            MobileBrowserChromeTheme.collapseMotionDuration,
            AhoiMotion.Token.standard.duration * 0.75,
            accuracy: 0.0001
        )
    }
}
