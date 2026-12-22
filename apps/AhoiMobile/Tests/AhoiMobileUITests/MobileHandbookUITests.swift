import XCTest

final class MobileHandbookUITests: MobileBrowserUITestCase {
    @MainActor
    func testReopenAndSearchAcrossChapters() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        try openMenu(app)
        try tap("browser.actions.settings", in: app)
        try tap("settings.guide", in: app)
        let entry = app.descendants(matching: .any)["guide.entry.address"].firstMatch
        XCTAssertTrue(entry.waitForExistence(timeout: 6))
        capture(app, "guide-start")
        let search = app.searchFields.firstMatch
        XCTAssertTrue(search.waitForExistence(timeout: 5))
        search.tap()
        search.typeText("⌘T")
        let key = app.descendants(matching: .any)["guide.entry.new"].firstMatch
        XCTAssertTrue(key.waitForExistence(timeout: 5))
        XCTAssertFalse(entry.exists)
        capture(app, "guide-search")
    }

    @MainActor
    func testOfflineCaptureAndOpen() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        try openMenu(app)
        try tap("browser.tools.capture", in: app)
        try tap("browser.offline.save", in: app)
        let row = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.offline.row.'")).firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: 12))
        capture(app, "offline-saved")
        row.tap()
        XCTAssertTrue(app.otherElements["browser.offline.pdf"].waitForExistence(timeout: 5))
        capture(app, "offline-open")
    }

    @MainActor
    func testSaveAndReopenProject() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 12))
        try tap("browser.tabs", in: app)
        let rows = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.tab-row.'"))
        try tap("browser.sessions.save", in: app)
        let save = app.alerts.buttons.matching(NSPredicate(format: "label IN %@", ["Sichern", "Save"])).firstMatch
        XCTAssertTrue(save.waitForExistence(timeout: 4))
        save.tap()
        let session = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.sessions.open.'")).firstMatch
        XCTAssertTrue(session.waitForExistence(timeout: 5))
        capture(app, "project-saved")
        let count = rows.count
        session.tap()
        XCTAssertTrue(rows.element(boundBy: count).waitForExistence(timeout: 5))
        capture(app, "project-opened")
    }

    @MainActor
    func testEditVisibleScreenshot() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        try openMenu(app)
        try tap("browser.tools.capture", in: app)
        try tap("browser.capture.viewport", in: app)
        let crop = app.sliders.firstMatch
        XCTAssertTrue(crop.waitForExistence(timeout: 10))
        crop.adjust(toNormalizedSliderPosition: 0.4)
        capture(app, "screenshot-cropped")
    }

    @MainActor
    func testOlderMacOnlyOffersLinkDelivery() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestDeviceRevocation"])
        defer { app.terminate() }
        try openMenu(app)
        // The device fixture is published when Settings loads.
        try tap("browser.actions.settings", in: app)
        try tap("settings.done", in: app)
        try openMenu(app)
        try tap("browser.actions.send-to-mac", in: app)
        XCTAssertTrue(app.descendants(matching: .any)["browser.send.device"].firstMatch.waitForExistence(timeout: 5))
        XCTAssertFalse(app.descendants(matching: .any)["browser.send.mode"].firstMatch.exists)
        capture(app, "legacy-mac-link")
    }

    @MainActor
    private func openMenu(_ app: XCUIApplication) throws {
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 12))
        try tap("browser.more", in: app)
    }

    @MainActor
    private func tap(_ id: String, in app: XCUIApplication) throws {
        let item = app.descendants(matching: .any)[id].firstMatch
        _ = item.waitForExistence(timeout: 3)
        for _ in 0..<5 where !item.isHittable { app.swipeUp() }
        guard item.isHittable else {
            capture(app, "missing-" + id)
            XCTFail("Unreachable \(id)")
            throw CocoaError(.fileReadUnknown)
        }
        item.tap()
    }

    @MainActor
    private func capture(_ app: XCUIApplication, _ name: String) {
        let image = XCTAttachment(screenshot: app.screenshot())
        image.name = name
        image.lifetime = .keepAlways
        add(image)
    }
}

/// Run by itself on a freshly installed simulator, before the fixture journeys.
final class MobileWelcomeUITests: MobileBrowserUITestCase {
    @MainActor
    func testFreshInstallationCanSkipAndRelaunch() throws {
        try XCTSkipUnless(ProcessInfo.processInfo.environment["AHOI_FRESH_INSTALL"] == "1",
                          "Requires a fresh simulator app installation.")
        let app = exactCandidateApplication(arguments: [])
        app.launchArguments.removeAll { $0 == "-AhoiSkipFirstRun" }
        defer { app.terminate() }
        app.launch()
        let skip = app.buttons["firstrun.skip"]
        XCTAssertTrue(skip.waitForExistence(timeout: 12))
        XCTAssertTrue(app.descendants(matching: .any)["firstrun.guide"].firstMatch.exists)
        let image = XCTAttachment(screenshot: app.screenshot())
        image.name = "welcome"
        image.lifetime = .keepAlways
        add(image)
        skip.tap()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 6))
        assertExactCandidateBinding(in: app)
        app.terminate()
        app.launch()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 10))
        XCTAssertFalse(skip.waitForExistence(timeout: 2))
        assertExactCandidateBinding(in: app)
    }
}
