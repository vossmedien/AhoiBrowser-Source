import XCTest
@testable import AhoiMobileCore

final class MobileReaderExperienceTests: XCTestCase {
    func testPrivateReaderBlocksOnlyPersistentActions() {
        XCTAssertTrue(MobileReadingPrivacyPolicy.allowsPersistentActions(isPrivate: false))
        XCTAssertFalse(MobileReadingPrivacyPolicy.allowsPersistentActions(isPrivate: true))
    }

    func testPeekGestureDirectionsResolveToDistinctActions() {
        XCTAssertEqual(
            MobilePeekDragPolicy.resolve(
                translation: .init(width: 0, height: -110),
                predictedEndTranslation: .init(width: 0, height: -140)
            ),
            .open
        )
        XCTAssertEqual(
            MobilePeekDragPolicy.resolve(
                translation: .init(width: 150, height: 4),
                predictedEndTranslation: .init(width: 180, height: 8)
            ),
            .background
        )
        XCTAssertEqual(
            MobilePeekDragPolicy.resolve(
                translation: .init(width: 0, height: 104),
                predictedEndTranslation: .init(width: 0, height: 128)
            ),
            .dismiss
        )
    }
}
