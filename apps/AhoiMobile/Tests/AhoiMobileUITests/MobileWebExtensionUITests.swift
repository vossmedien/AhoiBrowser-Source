import XCTest

/// ADR 0012 section 4, v1 (MOB-EXT-02/03): a person installs a test
/// extension from Files, allows it on one site, sees and uses it, switches it
/// off and removes it.
///
/// The runner first copies `Tests/Fixtures/TestExtension` as
/// `ahoi-test-flag.zip` into the app's Documents folder of an owned simulator
/// and sets `TEST_RUNNER_AHOI_EXTENSION_FIXTURE=1`.
final class MobileWebExtensionUITests: MobileBrowserUITestCase {
    private let extensionName = "Ahoi Test Flag"

    @MainActor
    func testInstallAllowUseDisableRemove() throws {
        guard ProcessInfo.processInfo.environment["AHOI_EXTENSION_FIXTURE"] == "1" else {
            throw XCTSkip("Needs the fixture archive in the app's Documents folder.")
        }
        // A public HTTPS page, as the other mobile journeys use: the app's HTTPS
        // policy does not load a plain-HTTP loopback server.
        let url = try XCTUnwrap(URL(string: "https://example.com/"))
        ensureVoiceOverOff()
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }

        // Already on the site: installing reloads it and asks about exactly it.
        open(url, in: app)
        XCTAssertTrue(app.webViews.links["Learn more"].waitForExistence(timeout: 10))
        install(in: app)

        // The per-site question; nothing ran before the answer.
        let allow = app.alerts.buttons.matching(labelled("Allow on This Site", "Auf dieser Website erlauben"))
            .firstMatch
        XCTAssertTrue(allow.waitForExistence(timeout: 10))
        XCTAssertFalse(flag(in: app).exists)
        attachEvidence(app, "03-site-question")
        allow.tap()
        XCTAssertTrue(flag(in: app).waitForExistence(timeout: 10))
        attachEvidence(app, "04-effect-on-page")

        openPageMenu(app)
        let action = app.buttons["browser.actions.extension.\(extensionName)"]
        reveal(action, in: app)
        attachEvidence(app, "05-page-menu")
        action.tap()
        let done = app.buttons["extensions.popup.done"]
        XCTAssertTrue(done.waitForExistence(timeout: 10))
        XCTAssertTrue(app.webViews.staticTexts["Opened 1 time(s)"].waitForExistence(timeout: 8))
        attachEvidence(app, "06-action-popup")
        done.tap()
        XCTAssertTrue(done.waitForNonExistence(timeout: 5))

        // Private browsing stays without the extension.
        app.buttons["browser.more"].tap()
        let privateTab = app.buttons["browser.new-private-tab"]
        reveal(privateTab, in: app)
        privateTab.tap()
        open(url, in: app)
        XCTAssertTrue(app.webViews.links["Learn more"].waitForExistence(timeout: 10))
        XCTAssertFalse(flag(in: app).waitForExistence(timeout: 3))
        XCTAssertFalse(allow.exists)
        attachEvidence(app, "07-private-without-extension")
        openPageMenu(app)
        XCTAssertFalse(action.exists)
        app.buttons["browser.actions.done"].tap()
        showTabSwitcher(app)
        let close = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", "browser.tab-close."))
            .firstMatch
        XCTAssertTrue(waitForHittable(close, timeout: 5))
        close.tap()
        XCTAssertTrue(app.descendants(matching: .any)["browser.tabs.list"].waitForNonExistence(timeout: 5))
        XCTAssertTrue(flag(in: app).waitForExistence(timeout: 10), "The normal tab keeps its grant.")

        openExtensionDetail(app)
        attachEvidence(app, "08-detail")
        let enabled = app.switches["extensions.detail.enabled"]
        XCTAssertEqual(enabled.value as? String, "1")
        enabled.switches.firstMatch.tap()
        XCTAssertTrue(wait(for: enabled, value: "0"))
        attachEvidence(app, "09-disabled")
        closeSettings(app)
        XCTAssertTrue(flag(in: app).waitForNonExistence(timeout: 10))
        attachEvidence(app, "10-page-without-disabled-extension")

        openExtensionDetail(app)
        let remove = app.buttons["extensions.detail.remove"]
        reveal(remove, in: app)
        remove.tap()
        _ = app.alerts.firstMatch.waitForExistence(timeout: 1) // let the confirmation settle
        attachEvidence(app, "11-remove-confirmation")
        let confirm = app.buttons.matching(NSPredicate(
            format: "label IN %@ AND identifier != %@",
            ["Remove Extension", "Erweiterung entfernen"], "extensions.detail.remove"
        )).firstMatch
        XCTAssertTrue(waitForHittable(confirm, timeout: 5))
        confirm.tap()
        XCTAssertTrue(app.staticTexts["extensions.empty"].waitForExistence(timeout: 8))
        attachEvidence(app, "12-removed")
    }

    @MainActor
    private func install(in app: XCUIApplication) {
        openExtensionList(app)
        XCTAssertTrue(app.staticTexts["extensions.empty"].waitForExistence(timeout: 5))
        attachEvidence(app, "01-settings-empty")
        app.buttons["extensions.install"].tap()
        let file = app.cells.matching(NSPredicate(format: "label BEGINSWITH %@", "ahoi-test-flag")).firstMatch
        if !file.waitForExistence(timeout: 6) {
            attachTree(app, "picker-tree")
            let local = app.descendants(matching: .any).matching(NSPredicate(
                format: "label IN %@",
                ["On My iPhone", "Auf meinem iPhone", "On My iPad", "Auf meinem iPad"])).firstMatch
            if !local.waitForExistence(timeout: 1) {
                // The picker's own tab bar, not a button behind the sheet.
                let browse = app.tabBars["DOC.browsingModeTabBar"].buttons
                    .matching(labelled("Browse", "Durchsuchen")).firstMatch
                XCTAssertTrue(waitForHittable(browse, timeout: 5))
                browse.tap()
                if !local.waitForExistence(timeout: 3) { browse.tap() }
            }
            attachTree(app, "picker-browse-tree")
            XCTAssertTrue(waitForHittable(local, timeout: 5))
            local.tap()
            let folder = app.cells.matching(NSPredicate(format: "label BEGINSWITH %@", "AhoiBrowser")).firstMatch
            if !file.waitForExistence(timeout: 3), folder.exists { folder.tap() }
        }
        XCTAssertTrue(waitForHittable(file, timeout: 8))
        file.tap()
        let confirm = app.buttons["extensions.review.install"]
        if !confirm.waitForExistence(timeout: 6) {
            let open = app.buttons.matching(labelled("Open", "Öffnen")).firstMatch
            if open.exists { open.tap() }
        }
        XCTAssertTrue(confirm.waitForExistence(timeout: 10))
        XCTAssertTrue(app.descendants(matching: .any)["extensions.access.unsupported"].exists,
                      "The unsupported tabs permission is reported.")
        attachEvidence(app, "02-install-review")
        confirm.tap()
        XCTAssertTrue(app.buttons["extensions.row.\(extensionName)"].waitForExistence(timeout: 10))
        closeSettings(app)
    }

    /// The owned simulator may run in English or German.
    private func labelled(_ english: String, _ german: String) -> NSPredicate {
        NSPredicate(format: "label IN %@", [english, german])
    }

    @MainActor
    private func openPageMenu(_ app: XCUIApplication) {
        app.buttons["browser.more"].tap()
        XCTAssertTrue(app.buttons["browser.actions.done"].waitForExistence(timeout: 5))
    }

    @MainActor
    private func openExtensionList(_ app: XCUIApplication) {
        openPageMenu(app)
        app.buttons["browser.actions.settings"].tap()
        let link = app.buttons["settings.extensions.link"]
        reveal(link, in: app)
        link.tap()
        XCTAssertTrue(app.buttons["extensions.install"].waitForExistence(timeout: 5))
    }

    @MainActor
    private func openExtensionDetail(_ app: XCUIApplication) {
        openExtensionList(app)
        app.buttons["extensions.row.\(extensionName)"].tap()
        XCTAssertTrue(app.switches["extensions.detail.enabled"].waitForExistence(timeout: 5))
    }

    @MainActor
    private func closeSettings(_ app: XCUIApplication) {
        // Back to the settings root, whose Done closes the sheet.
        for _ in 0..<3 where !app.buttons["settings.done"].exists {
            app.navigationBars.buttons.element(boundBy: 0).tap()
        }
        let done = app.buttons["settings.done"]
        XCTAssertTrue(waitForHittable(done, timeout: 5))
        done.tap()
        XCTAssertTrue(done.waitForNonExistence(timeout: 5))
    }

    @MainActor
    private func open(_ url: URL, in app: XCUIApplication) {
        let field = app.textFields["browser.address.field"]
        // A new tab opens its address editor by itself.
        if !field.waitForExistence(timeout: 2) {
            let address = addressControl(in: app)
            XCTAssertTrue(address.waitForExistence(timeout: 8))
            address.tap()
        }
        XCTAssertTrue(waitForHittable(field, timeout: 8))
        clearAddressEditor(field, in: app)
        field.typeText(url.absoluteString)
        XCTAssertEqual(field.value as? String, url.absoluteString)
        app.buttons["browser.search.navigate"].tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 8))
    }

    @MainActor
    private func flag(in app: XCUIApplication) -> XCUIElement {
        app.webViews.staticTexts["Ahoi test flag is on"].firstMatch
    }

    @MainActor
    private func wait(for element: XCUIElement, value: String) -> Bool {
        let expectation = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", value), object: element)
        return XCTWaiter.wait(for: [expectation], timeout: 8) == .completed
    }

    @MainActor
    private func reveal(_ element: XCUIElement, in app: XCUIApplication) {
        for _ in 0..<8 where !(element.exists && element.isHittable) { app.swipeUp() }
        XCTAssertTrue(waitForHittable(element, timeout: 3))
    }
}
