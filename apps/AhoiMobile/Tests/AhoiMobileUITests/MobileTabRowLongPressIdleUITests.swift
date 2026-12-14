import XCTest

/// #51 K1: a long press on a tab row in the overview must leave the app idle.
/// On the iPad the list's drag-to-reorder lifted the row at the same time as
/// the context menu opened; UIKit paused the lift's property animator and
/// never finished it, so the app never reported idle again and XCUITest
/// waited 60 s before every later action. Every XCUITest action first waits
/// for that idle report, so the duration of the next tap shows the defect.
final class MobileTabRowLongPressIdleUITests: MobileBrowserUITestCase {
    @MainActor
    func testLongPressOnATabRowLeavesTheAppIdle() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestNormalTabCount", "3"])
        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: 10))
        tabs.tap()
        let row = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", "browser.tab-row."))
            .element(boundBy: 1)
        XCTAssertTrue(waitForHittable(row, timeout: 10))
        let tabID = row.identifier.replacingOccurrences(of: "browser.tab-row.", with: "")
        row.press(forDuration: 1.2)
        let rename = app.buttons.matching(NSPredicate(
            format: "identifier == %@ OR label IN %@",
            "browser.tab-rename.\(tabID)", ["Umbenennen", "Rename"])).firstMatch
        XCTAssertTrue(rename.waitForExistence(timeout: 10), "The long press opens the row's menu.")
        // Dismiss the menu outside of it, then time the next action.
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.04)).tap()
        let done = app.buttons["browser.tabs.done"]
        XCTAssertTrue(done.waitForExistence(timeout: 10))
        let start = Date()
        done.tap()
        let elapsed = Date().timeIntervalSince(start)
        XCTAssertLessThan(elapsed, 20, "The tap waited \(Int(elapsed)) s for the app to become idle.")
        XCTAssertTrue(tabs.waitForExistence(timeout: 10))
    }
}
