import XCTest

/// Verifies that the single `MobilePresentation` slot really behaves as one:
/// three sheets are opened one after another and only the requested sheet may
/// be on screen. The third sheet is reached from inside the actions sheet, so
/// the handover after its dismissal is part of the journey.
final class MobilePresentationRouterUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 15

    @MainActor
    func testThreeSheetsInSequenceNeverOverlap() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }

        let tabsButton = app.buttons["browser.tabs"]
        XCTAssertTrue(tabsButton.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(tabsButton.isHittable)
        tabsButton.tap()

        let tabSwitcher = anyElement(app, "browser.tabs.mode")
        XCTAssertTrue(
            tabSwitcher.waitForExistence(timeout: stateTimeout),
            "The tab switcher must open first."
        )
        XCTAssertFalse(anyElement(app, "browser.actions.list").exists,
                       "The actions sheet must not be open next to the tab switcher.")
        XCTAssertFalse(anyElement(app, "browser.library.root").exists,
                       "The library must not be open next to the tab switcher.")
        attachScreenshot(named: "presentation-1-tabs", of: app)

        let doneTabs = app.buttons["browser.tabs.done"]
        XCTAssertTrue(doneTabs.waitForExistence(timeout: stateTimeout))
        doneTabs.tap()
        XCTAssertTrue(waitUntil(timeout: stateTimeout) { !tabSwitcher.exists },
                      "The tab switcher must close before the next sheet opens.")

        let moreButton = app.buttons["browser.more"]
        XCTAssertTrue(moreButton.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(moreButton.isHittable)
        moreButton.tap()

        let actions = anyElement(app, "browser.actions.list")
        XCTAssertTrue(
            actions.waitForExistence(timeout: stateTimeout),
            "The actions sheet must open second."
        )
        XCTAssertFalse(tabSwitcher.exists,
                       "The tab switcher must be gone when the actions sheet is open.")
        XCTAssertFalse(anyElement(app, "browser.library.root").exists,
                       "The library must not be open next to the actions sheet.")

        let libraryRow = app.buttons["browser.actions.library"]
        for _ in 0..<8 {
            if libraryRow.exists && libraryRow.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(libraryRow.exists && libraryRow.isHittable,
                      "The library row must be reachable in the actions sheet.")
        attachScreenshot(named: "presentation-2-actions", of: app)
        libraryRow.tap()

        let library = anyElement(app, "browser.library.root")
        XCTAssertTrue(
            library.waitForExistence(timeout: stateTimeout),
            "The library must open third, after the actions sheet dismissed."
        )
        XCTAssertTrue(waitUntil(timeout: stateTimeout) { !actions.exists },
                      "The actions sheet must be gone when the library is open.")
        XCTAssertFalse(tabSwitcher.exists,
                       "The tab switcher must never come back with the library.")
        attachScreenshot(named: "presentation-3-library", of: app)
    }

    @MainActor
    func testAddressSheetOpensAfterTheActionsSheetClosed() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }

        let moreButton = app.buttons["browser.more"]
        XCTAssertTrue(moreButton.waitForExistence(timeout: stateTimeout))
        moreButton.tap()
        let actions = anyElement(app, "browser.actions.list")
        XCTAssertTrue(actions.waitForExistence(timeout: stateTimeout))

        // The address sheet is the one presentation that the page chrome and
        // the keyboard shortcut both request; it must be the only one left.
        let doneActions = app.buttons["browser.actions.done"]
        XCTAssertTrue(doneActions.waitForExistence(timeout: stateTimeout))
        doneActions.tap()
        XCTAssertTrue(waitUntil(timeout: stateTimeout) { !actions.exists },
                      "Closing the actions sheet must dismiss it.")

        let addressButton = app.buttons.matching(
            NSPredicate(format: "identifier == %@ OR identifier == %@",
                        "browser.address", "browser.address.private")
        ).firstMatch
        XCTAssertTrue(addressButton.waitForExistence(timeout: stateTimeout))
        addressButton.tap()

        let addressField = anyElement(app, "browser.address.field")
        XCTAssertTrue(addressField.waitForExistence(timeout: stateTimeout),
                      "The address sheet must open on its own.")
        XCTAssertFalse(actions.exists,
                       "The actions sheet must not reappear behind the address sheet.")
        XCTAssertFalse(anyElement(app, "browser.library.root").exists)
        attachScreenshot(named: "presentation-4-address", of: app)
    }

    @MainActor
    private func anyElement(_ app: XCUIApplication, _ identifier: String) -> XCUIElement {
        app.descendants(matching: .any)[identifier]
    }

    @MainActor
    private func attachScreenshot(named name: String, of app: XCUIApplication) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    @MainActor
    private func waitUntil(
        timeout: TimeInterval,
        _ condition: () -> Bool
    ) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            if condition() { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        } while Date() < deadline
        return condition()
    }
}
