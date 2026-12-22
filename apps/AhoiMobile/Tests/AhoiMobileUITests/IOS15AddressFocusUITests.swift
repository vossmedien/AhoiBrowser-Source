import XCTest

/// Focused regression for the shared address editor: Command-L must present
/// the editor with keyboard focus in the field. The iPad hardware journey
/// checked `hasFocus`, which is UIFocusSystem focus and stays false for a
/// first responder text field; it failed there even though the field was
/// focused. No fixture or iPad-only layout is required.
final class IOS15AddressFocusUITests: MobileBrowserUITestCase {
    @MainActor
    func testSyncedTemporaryRowBecomesALocalTabOnlyWhenOpened() {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestStructureSeed", "-AhoiUITestUnopened"])
        defer { app.terminate() }
        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitUntil(timeout: 8) { tabs.exists && tabs.value as? String == "1" })
        tabs.tap()
        let synced = app.descendants(matching: .any)["browser.tabs.synced"].firstMatch
        XCTAssertTrue(synced.waitForExistence(timeout: 5))
        let page = app.buttons["browser.tabs.synced.5eed0000-0000-4000-8000-000000000011"]
        XCTAssertFalse(page.exists)
        attachScreenshot(named: "synced-closed", of: app)
        synced.tap()
        XCTAssertTrue(page.waitForExistence(timeout: 5))
        attachScreenshot(named: "synced-open", of: app)
        page.tap()
        XCTAssertTrue(waitUntil(timeout: 8) { tabs.exists && tabs.value as? String == "2" })
        attachScreenshot(named: "synced-active", of: app)
    }

    @MainActor
    func testCompactPaletteKeepsDraftAndFocusWhenMaximized() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestColdTabs"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        app.buttons["browser.more"].tap()
        let blocker = app.switches["browser.actions.content-blocker"].firstMatch
        XCTAssertTrue(waitUntil(timeout: 12) { blocker.exists && blocker.isEnabled })
        attachScreenshot(named: "page-actions", of: app)
        let share = app.buttons["browser.actions.share"]
        let reader = app.buttons["browser.actions.reader"]
        XCTAssertEqual(share.frame.width, reader.frame.width, accuracy: 2)
        XCTAssertLessThan(abs(app.windows.firstMatch.frame.midX - (share.frame.minX + reader.frame.maxX) / 2), 8)
        app.buttons["browser.actions.new-tab"].tap()
        let field = app.textFields["browser.address.field"]
        let card = app.descendants(matching: .any)["browser.address.overlay"]
        let resize = app.buttons["browser.address.resize"]
        XCTAssertTrue(field.waitForExistence(timeout: 4))
        XCTAssertTrue(waitUntil(timeout: 4) { hasKeyboardFocus(field) })
        field.typeText("fixt")
        let small = card.frame.height
        let center = card.frame.midY
        let keyboard = app.keyboards.firstMatch
        if keyboard.exists {
            XCTAssertGreaterThan(keyboard.frame.minY - card.frame.maxY, 35)
        } else {
            XCTAssertEqual(center, app.windows.firstMatch.frame.midY, accuracy: 36)
        }
        let tab = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.command.tab.'")).firstMatch
        XCTAssertTrue(tab.label.contains("fixture.ahoibrowser.test"))
        attachScreenshot(named: "palette-compact", of: app)
        resize.tap()
        XCTAssertTrue(waitUntil(timeout: 4) { card.frame.height > small + 20 })
        XCTAssertEqual(field.value as? String, "fixt")
        XCTAssertTrue(hasKeyboardFocus(field))
        XCTAssertEqual(card.frame.midY, center, accuracy: 8)
        XCTAssertTrue(app.buttons["browser.address.scan-qr"].exists)
        attachScreenshot(named: "palette-expanded", of: app)
        clearAddressEditor(field, in: app)
        field.typeText("scale 419")
        XCTAssertTrue(waitUntil(timeout: 4) { tab.exists && tab.label.contains("Ahoi Scale 419") })
        attachScreenshot(named: "palette-large-library", of: app)
        clearAddressEditor(field, in: app)
        field.typeText("fixture.ahoibrowser.test/seite?q=123")
        resize.tap()
        XCTAssertTrue(waitUntil(timeout: 3) { abs(card.frame.height - small) < 2 })
        XCTAssertTrue(hasKeyboardFocus(field))
        XCTAssertEqual(field.value as? String, "fixture.ahoibrowser.test/seite?q=123")
        app.buttons["browser.address.cancel"].tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 3))
    }

    @MainActor
    func testCalculatorBangAndDocumentHaveExplicitLocalPreviews() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        openAddressEditor(in: app)
        let field = app.textFields["browser.address.field"]
        let primary = app.buttons["browser.search.navigate"]
        for (input, expected, name) in [("!w Ostsee", "Wikipedia", "bang"), ("docs.new", "Google", "document"),
                                         ("3 m in cm", "300 cm", "conversion"), ("(8+6)*3", "42", "calculator")] {
            clearAddressEditor(field, in: app)
            field.typeText(input)
            XCTAssertTrue(waitUntil(timeout: 4) { primary.exists && primary.label.contains(expected) })
            attachScreenshot(named: "command-" + name, of: app)
        }
        primary.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 6))
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].exists)
    }

    @MainActor
    func testCommandLSelectsDraftWithoutChangingPrivateDestination() {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        app.buttons["browser.more"].tap()
        app.buttons["browser.new-private-tab"].tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 6))
        field.typeText("private-draft")
        XCTAssertFalse(app.buttons["browser.command.filter.library"].exists)
        app.typeKey("l", modifierFlags: .command)
        XCTAssertTrue(waitUntil(timeout: 4) {
            field.exists && field.value as? String == "private-draft" && hasKeyboardFocus(field)
        })
        field.typeText("fixt")
        XCTAssertEqual(field.value as? String, "fixt")
        XCTAssertFalse(app.buttons["browser.command.filter.library"].exists)
        XCTAssertFalse(app.buttons["browser.search.navigate"].label.contains("fixture.ahoibrowser.test"))
        attachScreenshot(named: "command-private-reselected", of: app)
    }

    @MainActor
    func testPrivateCommandWindowDoesNotOfferNormalMatches() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.more"].waitForExistence(timeout: 10))
        app.buttons["browser.more"].tap()
        XCTAssertTrue(app.buttons["browser.new-private-tab"].waitForExistence(timeout: 5))
        app.buttons["browser.new-private-tab"].tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 6))
        XCTAssertFalse(app.buttons["browser.address.clear"].exists)
        field.typeText("fixt")
        XCTAssertTrue(app.buttons["browser.search.navigate"].waitForExistence(timeout: 3))
        XCTAssertFalse(app.buttons["browser.command.filter.library"].exists)
        XCTAssertFalse(app.buttons["browser.command.search"].exists)
        XCTAssertFalse(app.buttons["browser.search.navigate"].label.contains("fixture.ahoibrowser.test"))
        XCTAssertFalse(app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.command.tab.'")).firstMatch.exists)
        attachScreenshot(named: "command-private", of: app)
        XCUIDevice.shared.press(.home)
        app.activate()
        XCTAssertTrue(field.waitForExistence(timeout: 6))
        XCTAssertEqual(field.value as? String, "fixt")
        XCTAssertFalse(app.buttons["browser.command.filter.library"].exists)
        attachScreenshot(named: "command-private-resumed", of: app)
        field.tap()
        clearAddressEditor(field, in: app)
        field.typeText("2+2")
        let result = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitUntil(timeout: 4) { result.exists && result.label.contains("4") })
        field.typeText("\n")
        XCTAssertTrue(field.waitForNonExistence(timeout: 6))
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 4))
        XCTAssertFalse(app.buttons["browser.address.private"].exists)
    }

    @MainActor
    func testNewTabPaletteFindsHomeAndPresentsSettings() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestNormalTabCount", "3"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        openAddressEditor(in: app)
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        clearAddressEditor(field, in: app)
        field.typeText("fixt")
        let home = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitUntil(timeout: 5) { home.label.contains("fixture.ahoibrowser.test") })
        XCTAssertTrue(app.buttons["browser.command.search"].exists)
        attachScreenshot(named: "command-home", of: app)
        app.buttons["browser.command.filter.tabs"].tap()
        XCTAssertFalse(home.exists)
        let tab = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.command.tab.'")).firstMatch
        XCTAssertTrue(tab.waitForExistence(timeout: 3))
        attachScreenshot(named: "command-tabs", of: app)
        clearAddressEditor(field, in: app)
        app.buttons["browser.command.filter.actions"].tap()
        field.typeText("Sett")
        let settings = app.buttons["browser.command.settings"]
        XCTAssertTrue(settings.waitForExistence(timeout: 4))
        attachScreenshot(named: "command-actions", of: app)
        settings.tap()
        XCTAssertTrue(app.buttons["settings.done"].waitForExistence(timeout: 6))
        app.buttons["settings.done"].tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 3))
    }

    @MainActor
    func testHardwareNewTabOpensFocusedPalette() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        app.typeKey("t", modifierFlags: .command)
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        XCTAssertTrue(waitUntil(timeout: 4) { hasKeyboardFocus(field) })
        XCTAssertFalse(app.buttons["browser.address.clear"].exists)
        attachScreenshot(named: "command-new", of: app)
        // Keep the entire sequence on a hardware keyboard. typeText switches
        // back to the software keyboard between Command-T and Tab.
        for key in "fixt" { app.typeKey(String(key), modifierFlags: []) }
        XCTAssertEqual(field.value as? String, "fixt")
        let tab = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.command.tab.'")).firstMatch
        XCTAssertTrue(tab.waitForExistence(timeout: 3))
        app.typeKey(XCUIKeyboardKey.tab.rawValue, modifierFlags: [])
        XCTAssertTrue(waitUntil(timeout: 3) { tab.isSelected })
        attachScreenshot(named: "command-selected", of: app)
        XCTAssertTrue(hasKeyboardFocus(field))
        // On iOS the text input system commits LF. The XCTest Return
        // constant synthesizes CR without a submit on the simulator.
        app.typeKey("\n", modifierFlags: [])
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
        attachScreenshot(named: "command-after-return", of: app)
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 6))
    }

    @MainActor
    func testFieldSubmissionUsesHighlightedTab() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        app.typeKey("t", modifierFlags: .command)
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        XCTAssertTrue(waitUntil(timeout: 4) { hasKeyboardFocus(field) })
        field.typeText("fixt")
        let tab = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.command.tab.'")).firstMatch
        XCTAssertTrue(tab.waitForExistence(timeout: 3))
        app.typeKey(XCUIKeyboardKey.tab.rawValue, modifierFlags: [])
        XCTAssertTrue(waitUntil(timeout: 3) { tab.isSelected })
        field.typeText("\n")
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 6))
    }

    @MainActor
    func testCommandLOpensFocusedAddressEditorAfterAnEarlierNavigation() throws {
        let app = launchExactCandidate(arguments: [])
        openAddressEditor(in: app)
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 3))
        XCTAssertTrue(
            waitUntil(timeout: 3) { hasKeyboardFocus(field) },
            "Opening the address editor must place keyboard focus in the field."
        )
        clearAddressEditor(field, in: app)
        enterExactAddress("https://example.com/", into: field, in: app)
        let navigate = app.buttons["browser.search.navigate"]
        XCTAssertTrue(navigate.waitForExistence(timeout: 3))
        navigate.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))

        app.typeKey("l", modifierFlags: .command)
        XCTAssertTrue(
            field.waitForExistence(timeout: 3),
            "Command-L must present the address editor."
        )
        XCTAssertTrue(
            waitUntil(timeout: 3) { hasKeyboardFocus(field) },
            "Command-L must place keyboard focus in the address field."
        )
    }

    /// iPad (regular width): the address editor is the app's own card, not a
    /// UIKit form sheet (#51 K1). The journey waits for the app's completion
    /// marker instead of XCTest's animation idle detection, and covers focus,
    /// Escape, a tap outside the card and a suggestion. Screenshots: light and
    /// dark, portrait and landscape.
    @MainActor
    func testIPadAddressOverlayReportsItsTransitionAndKeepsFocusAndEscape() throws {
        let device = XCUIDevice.shared
        let originalOrientation = device.orientation
        addTeardownBlock {
            device.orientation = originalOrientation.isValidInterfaceOrientation ? originalOrientation : .portrait
        }
        device.orientation = .portrait
        let app = launchExactCandidate(arguments: [])
        guard app.windows.firstMatch.horizontalSizeClass == .regular else {
            throw XCTSkip("This journey checks the regular-width iPad layout.")
        }
        let field = app.textFields["browser.address.field"]
        let card = app.descendants(matching: .any)["browser.address.overlay"]
        let phase = app.descendants(matching: .any)["browser.address.overlay.phase"]

        openAddressEditor(in: app)
        XCTAssertTrue(card.waitForExistence(timeout: 3), "iPad shows the address editor as the overlay card.")
        XCTAssertTrue(waitForPhase("shown", of: phase), "The app reports the end of its own entering transition.")
        XCTAssertTrue(waitUntil(timeout: 3) { hasKeyboardFocus(field) }, "The card's field takes keyboard focus.")
        XCTAssertTrue(
            app.buttons["browser.address.cancel"].isHittable,
            "The card carries its own Cancel button."
        )

        // XCUI's literal Escape never reaches UIKit on the iOS 27 simulator;
        // Command-Period is the same cancel key command (see
        // MobileBrowserAccessibilityAppearanceUITests.sendCancelKey).
        app.typeKey(XCUIKeyboardKey.escape.rawValue, modifierFlags: [])
        if !field.waitForNonExistence(timeout: 1.5) {
            app.typeKey(".", modifierFlags: .command)
        }
        XCTAssertTrue(field.waitForNonExistence(timeout: 3), "Escape closes the card.")
        XCTAssertTrue(waitForPhase("hidden", of: phase), "The app reports the end of its own leaving transition.")

        app.typeKey("l", modifierFlags: .command)
        XCTAssertTrue(waitForPhase("shown", of: phase), "Command-L presents the card again.")
        XCTAssertTrue(waitUntil(timeout: 3) { hasKeyboardFocus(field) })
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.04)).tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 3), "A tap outside the card cancels it.")
        XCTAssertTrue(waitForPhase("hidden", of: phase))

        openAddressEditor(in: app)
        XCTAssertTrue(waitForPhase("shown", of: phase))
        clearAddressEditor(field, in: app)
        enterExactAddress("https://example.com/", into: field, in: app)
        let navigate = app.buttons["browser.search.navigate"]
        XCTAssertTrue(navigate.waitForExistence(timeout: 3))
        navigate.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5), "A suggestion opens the page and closes the card.")
        XCTAssertTrue(waitForPhase("hidden", of: phase))

        // `XCUIDevice.appearance` does not reach the app on the iOS 27
        // simulator (the appearance journey's dark screenshot stays light);
        // the app takes the color scheme from a DEBUG launch argument.
        app.terminate()
        for name in ["light", "dark"] {
            device.orientation = .portrait
            let shown = launchExactCandidate(arguments: ["-AhoiUITestColorScheme", name])
            let shownPhase = shown.descendants(matching: .any)["browser.address.overlay.phase"]
            for (orientation, layout) in [(UIDeviceOrientation.portrait, "portrait"), (.landscapeLeft, "landscape")] {
                device.orientation = orientation
                openAddressEditor(in: shown)
                XCTAssertTrue(waitForPhase("shown", of: shownPhase))
                attachScreenshot(named: "address-overlay-\(name)-\(layout)", of: shown)
                shown.buttons["browser.address.cancel"].tap()
                XCTAssertTrue(waitForPhase("hidden", of: shownPhase))
            }
            shown.terminate()
        }
    }

    /// XCUI still reads the marker next to the modal card (hafen-ipad-3).
    @MainActor
    private func waitForPhase(_ expected: String, of marker: XCUIElement) -> Bool {
        waitUntil(timeout: 3) { marker.exists && (marker.value as? String) == expected }
    }

    @MainActor
    private func attachScreenshot(named name: String, of app: XCUIApplication) {
        // The window's screenshot follows its orientation; the app's is
        // always taken in the portrait frame.
        let attachment = XCTAttachment(screenshot: app.windows.firstMatch.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    /// `hasFocus` is UIFocusSystem focus and stays false for a first responder
    /// text field on iPhone; the keyboard focus attribute is the real check.
    @MainActor
    private func hasKeyboardFocus(_ element: XCUIElement) -> Bool {
        element.hasFocus || (element.value(forKey: "hasKeyboardFocus") as? Bool ?? false)
    }

    @MainActor
    private func waitUntil(timeout: TimeInterval, _ condition: () -> Bool) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            if condition() { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        } while Date() < deadline
        return condition()
    }
}

extension MobileBrowserUITestCase {
    /// These journeys explicitly exercise the address button after creating
    /// a blank tab. Close the automatically focused palette first.
    @MainActor
    func dismissNewTabPalette(in app: XCUIApplication) {
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["browser.address.clear"].exists)
        app.buttons["browser.address.cancel"].tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
    }
}
