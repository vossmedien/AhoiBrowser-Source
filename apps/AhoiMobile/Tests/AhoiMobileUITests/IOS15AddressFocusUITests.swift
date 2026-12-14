import XCTest

/// Focused regression for the shared address editor: Command-L must present
/// the editor with keyboard focus in the field. The iPad hardware journey
/// checked `hasFocus`, which is UIFocusSystem focus and stays false for a
/// first responder text field; it failed there even though the field was
/// focused. No fixture or iPad-only layout is required.
final class IOS15AddressFocusUITests: MobileBrowserUITestCase {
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
            throw XCTSkip("The address overlay is the regular-width iPad path; compact width keeps the sheet.")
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
