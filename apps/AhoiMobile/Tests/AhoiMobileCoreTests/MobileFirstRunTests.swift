import XCTest
@testable import AhoiMobileCore

/// iOS-06: the introduction belongs to the first launch of a new installation.
final class MobileFirstRunTests: XCTestCase {
    private var suiteName = ""
    private var defaults: UserDefaults!

    override func setUp() {
        super.setUp()
        suiteName = "MobileFirstRunTests.\(UUID().uuidString)"
        defaults = UserDefaults(suiteName: suiteName)
    }

    override func tearDown() {
        defaults.removePersistentDomain(forName: suiteName)
        super.tearDown()
    }

    func testANewInstallationSeesItOnceAndNeverAgain() {
        XCTAssertTrue(MobileFirstRun.claim(defaults: defaults, hasExistingData: false, arguments: []))
        XCTAssertTrue(MobileFirstRun.markPresented(defaults: defaults))
        XCTAssertFalse(MobileFirstRun.markPresented(defaults: defaults))
        XCTAssertFalse(MobileFirstRun.claim(defaults: defaults, hasExistingData: false, arguments: []))
    }

    func testALaunchThatFailsBeforeItAppearsOffersItAgain() {
        XCTAssertTrue(MobileFirstRun.claim(defaults: defaults, hasExistingData: false, arguments: []))
        // The launch stored its device identity, then failed before the
        // introduction appeared. "Try Again" finds that data.
        XCTAssertTrue(MobileFirstRun.claim(defaults: defaults, hasExistingData: true, arguments: []))
        XCTAssertTrue(MobileFirstRun.markPresented(defaults: defaults))
        XCTAssertFalse(MobileFirstRun.claim(defaults: defaults, hasExistingData: true, arguments: []))
    }

    func testAnUpdateWithStoredDataNeverSeesIt() {
        XCTAssertFalse(MobileFirstRun.claim(defaults: defaults, hasExistingData: true, arguments: []))
        XCTAssertTrue(defaults.bool(forKey: MobileFirstRun.presentedKey))
        XCTAssertFalse(MobileFirstRun.claim(defaults: defaults, hasExistingData: false, arguments: []))
    }

    func testTestLaunchesGoStraightToTheBrowser() {
        XCTAssertFalse(MobileFirstRun.claim(
            defaults: defaults, hasExistingData: false, arguments: [MobileFirstRun.skipArgument]
        ))
#if DEBUG
        let other = UserDefaults(suiteName: suiteName + ".fixture")!
        defer { other.removePersistentDomain(forName: suiteName + ".fixture") }
        XCTAssertFalse(MobileFirstRun.claim(
            defaults: other, hasExistingData: false, arguments: ["-AhoiUITestFixture"]
        ))
#endif
    }
}
