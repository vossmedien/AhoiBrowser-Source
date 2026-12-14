import XCTest

final class IOS15MediaHandoffUITests: MobileBrowserRealE2ETestCase {
    @MainActor
    func testNativeSafariReturnPreservesTheLiveSourcePage() async throws {
        let fixture = try await requireReachableFixture()
        let app = coldLaunchApplication()
        defer { app.terminate() }
        let url = fixture.url(path: "/navigation?ios15-media=normal")
        navigate(to: url, in: app)
        let markerButton = app.buttons["Activate page-only recovery marker"]
        for _ in 0..<5 {
            if markerButton.isHittable { break }
            app.webViews.firstMatch.swipeUp()
        }
        XCTAssertTrue(waitForHittable(markerButton, timeout: 8))
        markerButton.tap()
        XCTAssertTrue(app.staticTexts["Page-only marker active."].waitForExistence(timeout: 3))
        let count = try XCTUnwrap(app.buttons["browser.tabs"].value as? String)

        openMediaHandoff(in: app)
        let safari = app.descendants(matching: .any)["browser.media.safari"]
        XCTAssertTrue(safari.waitForExistence(timeout: 8))
        XCTAssertFalse(app.alerts.firstMatch.exists, "Normal explicit activation needs no private-mode prompt.")
        XCTAssertTrue(safari.webViews.staticTexts["Redirect and popup controls"].waitForExistence(timeout: 15))
        attachScreenshot(named: "ios15-media-native-safari", of: app)
        tapSafariDone(in: safari, app: app, screenshotName: "ios15-media-normal-scoped-close")
        XCTAssertTrue(safari.waitForNonExistence(timeout: 5))
        XCTAssertTrue(waitForHittable(app.buttons["browser.actions.done"], timeout: 5))
        app.buttons["browser.actions.done"].tap()
        XCTAssertTrue(app.staticTexts["Page-only marker active."].waitForExistence(timeout: 5),
                      "Returning must keep the original document, not load its URL again.")
        assertAddress(url, containsOrigin: fixture.origin, in: app)
        XCTAssertEqual(app.buttons["browser.tabs"].value as? String, count)
        attachScreenshot(named: "ios15-media-normal-source-return", of: app)
    }

    @MainActor
    func testPrivateConfirmationCancelKeepsTheSamePrivatePage() throws {
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate"
        ])
        defer { app.terminate() }
        let address = app.buttons["browser.address.private"]
        XCTAssertTrue(address.waitForExistence(timeout: 8))
        XCTAssertTrue(app.webViews.staticTexts["Scale tab"].waitForExistence(timeout: 8))
        let originalURL = try XCTUnwrap(address.value as? String)
        let count = try XCTUnwrap(app.buttons["browser.tabs"].value as? String)

        openMediaHandoff(in: app)
        let alert = app.alerts.firstMatch
        XCTAssertTrue(alert.waitForExistence(timeout: 5))
        XCTAssertTrue(alert.staticTexts.matching(NSPredicate(
            format: "label CONTAINS %@ OR label CONTAINS %@",
            "separate Safari session", "separaten Safari-Sitzung"
        )).firstMatch.exists)
        XCTAssertFalse(app.descendants(matching: .any)["browser.media.safari"].exists)
        attachScreenshot(named: "ios15-media-private-explanation", of: app)
        alert.buttons.matching(NSPredicate(format: "label IN %@", ["Cancel", "Abbrechen"])).firstMatch.tap()
        XCTAssertTrue(alert.waitForNonExistence(timeout: 5))
        XCTAssertFalse(app.descendants(matching: .any)["browser.media.safari"].exists)
        app.buttons["browser.actions.done"].tap()
        XCTAssertTrue(address.waitForExistence(timeout: 5))
        XCTAssertEqual(address.value as? String, originalURL)
        XCTAssertEqual(app.buttons["browser.tabs"].value as? String, count)
        XCTAssertTrue(app.webViews.staticTexts["Scale tab"].exists)
    }

    @MainActor
    func testPrivateConfirmationOpensSafariAndReturnsToTheSamePrivatePage() async throws {
        let fixture = try await requireReachableFixture()
        let app = coldLaunchApplication()
        defer { app.terminate() }
        app.buttons["browser.more"].tap()
        let newPrivate = app.buttons["browser.new-private-tab"]
        XCTAssertTrue(waitForHittable(newPrivate, timeout: 5))
        newPrivate.tap()
        let address = app.buttons["browser.address.private"]
        openAddressEditor(in: app, isPrivate: true)
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(waitForHittable(field, timeout: 5))
        clearAddressEditor(field, in: app)
        let url = fixture.url(path: "/navigation?ios15-media=private-confirm")
        enterExactAddress(url.absoluteString, into: field, in: app)
        let navigate = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitForHittable(navigate, timeout: 5))
        navigate.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.webViews.staticTexts["Redirect and popup controls"].waitForExistence(timeout: 8))
        let markerButton = app.buttons["Activate page-only recovery marker"]
        for _ in 0..<5 {
            if markerButton.isHittable { break }
            app.webViews.firstMatch.swipeUp()
        }
        XCTAssertTrue(waitForHittable(markerButton, timeout: 8))
        markerButton.tap()
        XCTAssertTrue(app.staticTexts["Page-only marker active."].waitForExistence(timeout: 3))
        let originalAddress = try XCTUnwrap(address.value as? String)
        let count = try XCTUnwrap(app.buttons["browser.tabs"].value as? String)

        openMediaHandoff(in: app)
        let alert = app.alerts.firstMatch
        XCTAssertTrue(alert.waitForExistence(timeout: 5))
        XCTAssertTrue(alert.staticTexts.matching(NSPredicate(
            format: "label CONTAINS %@ OR label CONTAINS %@",
            "separate Safari session", "separaten Safari-Sitzung"
        )).firstMatch.exists)
        let safari = app.descendants(matching: .any)["browser.media.safari"]
        XCTAssertFalse(safari.exists)
        let confirm = alert.buttons.matching(NSPredicate(
            format: "label IN %@", ["Open in Safari View", "In Safari-Ansicht öffnen"]
        )).firstMatch
        XCTAssertTrue(waitForHittable(confirm, timeout: 5))
        confirm.tap()
        XCTAssertTrue(alert.waitForNonExistence(timeout: 5))
        XCTAssertTrue(safari.waitForExistence(timeout: 8))
        XCTAssertTrue(safari.webViews.staticTexts["Redirect and popup controls"].waitForExistence(timeout: 15))
        attachScreenshot(named: "ios15-media-private-confirm-safari", of: app)
        tapSafariDone(in: safari, app: app, screenshotName: "ios15-media-private-scoped-close")
        XCTAssertTrue(safari.waitForNonExistence(timeout: 5))
        XCTAssertTrue(waitForHittable(app.buttons["browser.actions.done"], timeout: 5))
        app.buttons["browser.actions.done"].tap()
        XCTAssertTrue(address.waitForExistence(timeout: 5))
        XCTAssertEqual(address.value as? String, originalAddress)
        XCTAssertEqual(app.buttons["browser.tabs"].value as? String, count)
        XCTAssertTrue(app.staticTexts["Page-only marker active."].waitForExistence(timeout: 5))
        // The private address button intentionally exposes only the host.
        // Verify the full URL through the visible editor without navigating.
        openAddressEditor(in: app, isPrivate: true)
        XCTAssertTrue(waitForHittable(field, timeout: 5))
        XCTAssertEqual(field.value as? String, url.absoluteString)
        let cancel = app.buttons.matching(NSPredicate(format: "label IN %@", ["Cancel", "Abbrechen"])).firstMatch
        XCTAssertTrue(waitForHittable(cancel, timeout: 3))
        cancel.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts["Page-only marker active."].exists)
        attachScreenshot(named: "ios15-media-private-source-return", of: app)
    }

    @MainActor
    private func tapSafariDone(in safari: XCUIElement, app: XCUIApplication, screenshotName: String) {
        let matches = safari.buttons.matching(NSPredicate(
            format: "label IN %@ AND identifier != %@", ["Done", "Fertig"], "browser.actions.done"
        ))
        XCTAssertTrue(matches.element(boundBy: 0).waitForExistence(timeout: 5))
        XCTAssertEqual(matches.count, 1, "Only the active Safari subtree may supply the native close button.")
        let done = matches.element(boundBy: 0)
        XCTAssertTrue(waitForHittable(done, timeout: 5))
        let frame = done.frame
        XCTAssertTrue([frame.minX, frame.minY, frame.width, frame.height].allSatisfy { $0.isFinite })
        XCTAssertFalse(frame.isNull)
        XCTAssertFalse(frame.isEmpty)
        XCTAssertTrue(safari.frame.contains(frame), "The close target must lie inside the active Safari view.")
        XCTAssertTrue(app.frame.contains(frame), "The close target must lie on screen.")
        attachScreenshot(named: screenshotName, of: app)
        done.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).tap()
    }

    @MainActor
    private func attachScreenshot(named name: String, of app: XCUIApplication) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    @MainActor
    private func openMediaHandoff(in app: XCUIApplication) {
        app.buttons["browser.more"].tap()
        let action = app.buttons["browser.actions.media-handoff"]
        XCTAssertTrue(action.waitForExistence(timeout: 5))
        for _ in 0..<5 {
            if action.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(action.isEnabled)
        XCTAssertTrue(action.isHittable)
        action.tap()
    }
}
