import XCTest

/// Current sheet references, captured through the existing browser controls.
/// Fixture setup is not a network, favorites or changed-layout acceptance.
final class IOS15LayoutBaselineUITests: MobileBrowserUITestCase {
    @MainActor
    func testCaptureReadyNormalAndPrivateTabSheets() throws {
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture",
            "-AhoiUITestNormalTabCount", "1",
            "-AhoiUITestPrivateTabCount", "0",
        ])
        defer { app.terminate() }

        let normalPage = app.webViews.staticTexts["Ahoi fixture page"]
        XCTAssertTrue(
            normalPage.waitForExistence(timeout: 10),
            "Capture only after the actual WebPage fixture has rendered."
        )
        openTabs(in: app)
        let rows = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@", "browser.tab-row."
        ))
        XCTAssertTrue(rows.firstMatch.waitForExistence(timeout: 8))
        XCTAssertEqual(rows.count, 1)
        let normalRowID = rows.firstMatch.identifier
        capture("ios15-baseline-normal-tabs", in: app)

        let done = app.buttons["browser.tabs.done"]
        XCTAssertTrue(waitForHittable(done, timeout: 8))
        done.tap()
        XCTAssertTrue(app.descendants(matching: .any)["browser.tabs.mode"]
            .waitForNonExistence(timeout: 8))
        XCTAssertTrue(normalPage.waitForExistence(timeout: 8))

        let more = app.buttons["browser.more"]
        XCTAssertTrue(waitForHittable(more, timeout: 8))
        more.tap()
        let newPrivateTab = app.buttons["browser.new-private-tab"]
        XCTAssertTrue(waitForHittable(newPrivateTab, timeout: 8))
        newPrivateTab.tap()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 8))
        openTabs(in: app)
        XCTAssertTrue(rows.firstMatch.waitForExistence(timeout: 8))
        XCTAssertEqual(rows.count, 1)
        XCTAssertFalse(
            app.buttons[normalRowID].exists,
            "The private sheet must exclude the normal fixture tab."
        )
        capture("ios15-baseline-private-tabs", in: app)
    }

    @MainActor
    private func openTabs(in app: XCUIApplication) {
        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: 8))
        tabs.tap()
        XCTAssertTrue(app.descendants(matching: .any)["browser.tabs.mode"]
            .waitForExistence(timeout: 8))
        XCTAssertTrue(waitForHittable(app.buttons["browser.tabs.done"], timeout: 8))
    }

    @MainActor
    private func capture(_ name: String, in app: XCUIApplication) {
        let screenshot = XCTAttachment(screenshot: app.screenshot())
        screenshot.name = name
        screenshot.lifetime = .keepAlways
        add(screenshot)
        let hierarchy = XCTAttachment(string: app.debugDescription)
        hierarchy.name = name + "-hierarchy"
        hierarchy.lifetime = .keepAlways
        add(hierarchy)
    }
}
