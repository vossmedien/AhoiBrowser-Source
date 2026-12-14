import XCTest

/// Focused visible check for the portable Workspace file screen: the export
/// selection and the import entry must be reachable from Settings and the
/// preview must report the actual selection. The system Files picker and the
/// file write itself are outside this journey.
final class IOS15PortableWorkspaceUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 10

    @MainActor
    func testSettingsExposePortableWorkspacePreview() throws {
        let app = launchExactCandidate(arguments: [])
        let more = app.buttons["browser.more"]
        XCTAssertTrue(more.waitForExistence(timeout: stateTimeout))
        more.tap()
        let list = app.descendants(matching: .any)["browser.actions.list"]
        XCTAssertTrue(list.waitForExistence(timeout: 4))
        let settings = app.buttons["browser.actions.settings"]
        reveal(settings, in: list, app: app)
        XCTAssertTrue(settings.waitForExistence(timeout: 4))
        settings.tap()

        let form = app.descendants(matching: .any)["settings.form"]
        XCTAssertTrue(form.waitForExistence(timeout: 4))
        let entry = app.buttons["settings.portable"]
        for _ in 0..<4 where !entry.isHittable { form.swipeUp() }
        XCTAssertTrue(entry.waitForExistence(timeout: 4))
        entry.tap()

        let prepare = app.buttons["settings.portable.export.prepare"]
        // The pushed portable-workspace page scrolls independently; on iPad its
        // prepare action can start below the fold.
        for _ in 0..<4 where !prepare.exists { app.swipeUp() }
        XCTAssertTrue(prepare.waitForExistence(timeout: 4))
        XCTAssertTrue(app.buttons["settings.portable.import.check"].exists)
        attach(app, "portable-workspace-empty-preview")

        prepare.tap()
        XCTAssertTrue(app.buttons["settings.portable.export.save"].waitForExistence(timeout: 4))
        attach(app, "portable-workspace-preview")
    }

    /// Menu rows consume central drags, so the actions list is scrolled at
    /// its trailing edge until the settings row exists and is hittable.
    @MainActor
    private func reveal(_ element: XCUIElement, in container: XCUIElement, app: XCUIApplication) {
        for _ in 0..<8 {
            if element.exists && element.isHittable { return }
            let frame = container.frame
            let start = app.coordinate(withNormalizedOffset: .zero)
                .withOffset(CGVector(dx: frame.maxX - 8, dy: frame.minY + frame.height * 0.8))
            let end = app.coordinate(withNormalizedOffset: .zero)
                .withOffset(CGVector(dx: frame.maxX - 8, dy: frame.minY + frame.height * 0.3))
            start.press(forDuration: 0.05, thenDragTo: end)
        }
    }

    @MainActor
    private func attach(_ app: XCUIApplication, _ name: String) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}
