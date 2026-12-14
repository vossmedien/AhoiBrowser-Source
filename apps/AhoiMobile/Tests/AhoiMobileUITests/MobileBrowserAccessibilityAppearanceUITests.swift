import XCTest

final class MobileBrowserAccessibilityAppearanceUITests: MobileBrowserUITestCase {
    @MainActor
    func testMaximumSystemTextSizeKeepsNormalAndPrivateHarborDeckReachableAcrossRotation() throws {
        try requireSimulator(
            reason: "The maximum text-size journey is simulator-only."
        )
        let device = XCUIDevice.shared
        let originalOrientation = device.orientation
        device.orientation = .portrait

        // Reference at the platform default size, same candidate and state:
        // the launch argument below is only a maximum-size journey when the
        // deck title measurably grows against it.
        let reference = launchExactCandidate(arguments: [])
        openFreshNormalTab(in: reference)
        assertExpandedHarborGeometry(in: reference)
        let defaultTitleHeight = workspaceTitleHeight(in: reference)
        reference.terminate()

        // The maximum accessibility content size is applied to the app under
        // test through its launch arguments. Driving Settings > Larger Text
        // leaked the maximum size into every later journey whenever its
        // teardown could not navigate back, which failed unrelated tests.
        let app = launchExactCandidate(arguments: [
            "-UIPreferredContentSizeCategoryName",
            "UICTContentSizeCategoryAccessibilityXXXL",
        ])
        defer {
            app.terminate()
            restore(originalOrientation, on: device)
        }

        openFreshNormalTab(in: app)
        assertNormalSemantics(in: app)
        assertExpandedHarborGeometry(in: app)
        XCTAssertGreaterThan(
            workspaceTitleHeight(in: app),
            defaultTitleHeight + 4,
            "The maximum text size must reach the app: the deck title is no taller than at the default size."
        )
        attachScreenshot(named: "Maximum text size - normal portrait", of: app)

        device.orientation = .landscapeLeft
        XCTAssertTrue(waitForLandscape(app, timeout: 5))
        assertNormalSemantics(in: app)
        assertExpandedHarborGeometry(in: app)
        attachScreenshot(named: "Maximum text size - normal landscape", of: app)

        device.orientation = .portrait
        XCTAssertTrue(waitForPortrait(app, timeout: 5))
        createPrivateTab(in: app)
        assertPrivateSemantics(in: app)
        assertExpandedHarborGeometry(in: app, privateBrowsing: true)
        attachScreenshot(named: "Maximum text size - private portrait", of: app)

        device.orientation = .landscapeRight
        XCTAssertTrue(waitForLandscape(app, timeout: 5))
        assertPrivateSemantics(in: app)
        assertExpandedHarborGeometry(in: app, privateBrowsing: true)
        attachScreenshot(named: "Maximum text size - private landscape", of: app)
    }

    @MainActor
    func testSystemLightAndDarkAppearancesRenderNormalAndPrivateSemanticSurfaces() throws {
        try requireSimulator(
            reason: "The appearance journey switches the system appearance and is simulator-only."
        )
        // `XCUIDevice.appearance` is the public, restorable system-appearance
        // control; driving Settings > Display & Brightness was brittle (row not
        // XCUI-visible) and could leak a changed appearance into later journeys.
        let device = XCUIDevice.shared
        let originalAppearance = device.appearance
        addTeardownBlock { device.appearance = originalAppearance }

        for (style, name) in [(XCUIDevice.Appearance.light, "Light"), (.dark, "Dark")] {
            device.appearance = style

            let app = launchExactCandidate(arguments: [])
            openFreshNormalTab(in: app)
            assertNormalSemantics(in: app)
            assertExpandedHarborGeometry(in: app)
            attachScreenshot(named: "System \(name) - normal", of: app)

            createPrivateTab(in: app)
            assertPrivateSemantics(in: app)
            assertExpandedHarborGeometry(in: app, privateBrowsing: true)
            attachScreenshot(named: "System \(name) - private", of: app)
            app.terminate()
        }
    }

    @MainActor
    func testHighContrastAndReduceTransparencyKeepNormalAndPrivateChromeOperable() throws {
        try requireSimulator(
            reason: "The contrast/transparency journey changes Settings and is simulator-only."
        )
        let display = try SystemAccessibilityDisplayController.openControls()
        addTeardownBlock { display.restore() }
        try display.enableIncreasedContrastAndReducedTransparency()
        attachScreenshot(
            named: "System increased contrast and reduced transparency enabled",
            of: display.application
        )

        let app = launchExactCandidate(arguments: [])
        defer { app.terminate() }

        openFreshNormalTab(in: app)
        assertNormalSemantics(in: app)
        assertExpandedHarborGeometry(in: app)
        assertPrimaryChromeIsOperable(in: app)
        attachScreenshot(
            named: "Increased contrast and reduced transparency - normal",
            of: app
        )

        createPrivateTab(in: app)
        assertPrivateSemantics(in: app)
        assertExpandedHarborGeometry(in: app, privateBrowsing: true)
        assertPrimaryChromeIsOperable(in: app, privateBrowsing: true)
        attachScreenshot(
            named: "Increased contrast and reduced transparency - private",
            of: app
        )
    }

    @MainActor
    func testHardwareEscapeDismissesFocusedAddressPresentationWhenXCUIDeliversIt() throws {
        let app = coldLaunchApplication()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))

        app.buttons["browser.address"].tap()
        let addressField = app.textFields["browser.address.field"]
        XCTAssertTrue(
            addressField.waitForExistence(timeout: 3),
            "The visible address action must present the native address sheet."
        )
        XCTAssertTrue(
            waitForFocus(addressField, timeout: 3),
            "The Escape journey must exercise the focused UIKit-backed address field."
        )
        XCTAssertTrue(
            sendCancelKey(to: app) { !addressField.exists },
            "The cancel key must dismiss the address presentation on the selected candidate."
        )
        XCTAssertEqual(app.state, .runningForeground)
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 3))
        XCTAssertTrue(app.buttons["browser.tabs"].isHittable)
        assertExactCandidateBinding(in: app)
    }

    @MainActor
    func testHardwareEscapeDismissesTabPresentationWhenXCUIDeliversIt() throws {
        let app = coldLaunchApplication()
        defer { app.terminate() }

        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: 4))
        tabs.tap()
        let mode = app.descendants(matching: .any)["browser.tabs.mode"]
        XCTAssertTrue(mode.waitForExistence(timeout: 3))
        XCTAssertTrue(
            sendCancelKey(to: app) { !mode.exists },
            "The cancel key must dismiss the native tab presentation on the selected candidate."
        )
        XCTAssertEqual(app.state, .runningForeground)
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 3))
        XCTAssertTrue(app.buttons["browser.tabs"].isHittable)
        assertExactCandidateBinding(in: app)
    }

    /// XCUI's literal Escape (HID 0x29) never reaches UIKit on the iOS 27 simulator
    /// (press logging saw 'x', Command and '.' but no Escape). Command-Period is
    /// the system's second spelling of the same cancel key command, so it is
    /// sent when the literal key did not arrive; both presentations must answer
    /// one of the two.
    @MainActor
    private func sendCancelKey(to app: XCUIApplication, until dismissed: () -> Bool) -> Bool {
        app.typeKey(XCUIKeyboardKey.escape.rawValue, modifierFlags: [])
        if waitUntil(timeout: 1.5, condition: dismissed) { return true }
        app.typeKey(".", modifierFlags: .command)
        return waitUntil(timeout: 3, condition: dismissed)
    }

    @MainActor
    private func waitForFocus(_ element: XCUIElement, timeout: TimeInterval) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            if isFocused(element) { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.05))
        } while Date() < deadline
        return isFocused(element)
    }

    /// `hasFocus` is UIFocusSystem focus (iPhone fields get it only under
    /// hardware-keyboard navigation); the first responder the hierarchy shows
    /// as "Keyboard Focused" is `hasKeyboardFocus`. Either proves the field.
    @MainActor
    private func isFocused(_ element: XCUIElement) -> Bool {
        element.hasFocus || (element.value(forKey: "hasKeyboardFocus") as? Bool ?? false)
    }

    @MainActor
    private func assertPrimaryChromeIsOperable(
        in app: XCUIApplication,
        privateBrowsing: Bool = false,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        let addressID = privateBrowsing ? "browser.address.private" : "browser.address"
        for identifier in [addressID, "browser.tabs", "browser.more"] {
            let control = app.buttons[identifier]
            XCTAssertTrue(
                control.waitForExistence(timeout: 4),
                "Accessibility appearance must retain the visible \(identifier) control.",
                file: file,
                line: line
            )
            XCTAssertTrue(
                control.isHittable,
                "Accessibility appearance must retain an operable \(identifier) control.",
                file: file,
                line: line
            )
        }
    }

    @MainActor
    private func assertNormalSemantics(
        in app: XCUIApplication,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.focus-voyage.header"]
                .waitForExistence(timeout: 8),
            file: file,
            line: line
        )
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 3))
        XCTAssertEqual(app.buttons.matching(identifier: "browser.address.private").count, 0)
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.harbor-deck.workspace"]
                .waitForExistence(timeout: 3),
            file: file,
            line: line
        )
    }

    @MainActor
    private func assertPrivateSemantics(
        in app: XCUIApplication,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.focus-voyage.private"]
                .waitForExistence(timeout: 5),
            file: file,
            line: line
        )
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.focus-voyage.private-explanation"].exists,
            file: file,
            line: line
        )
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 3))
        XCTAssertEqual(app.buttons.matching(identifier: "browser.address").count, 0)
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.harbor-deck.workspace"]
                .waitForExistence(timeout: 3),
            file: file,
            line: line
        )
    }

    @MainActor
    private func assertExpandedHarborGeometry(
        in app: XCUIApplication,
        privateBrowsing: Bool = false,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        let addressID = privateBrowsing ? "browser.address.private" : "browser.address"
        let identifiers = [
            "browser.back",
            "browser.forward",
            addressID,
            "browser.reload-stop",
            "browser.tabs",
            "browser.more",
        ]
        let controls = identifiers.map { app.buttons[$0] }
        let geometryTolerance = 0.5
        // The deck animates after launch/new tab; wait for settled geometry.
        _ = waitUntil(timeout: 4) {
            controls.allSatisfy {
                $0.exists && $0.frame.width + geometryTolerance >= 44
                    && $0.frame.height + geometryTolerance >= 44
            }
        }
        for control in controls {
            XCTAssertTrue(control.waitForExistence(timeout: 5), file: file, line: line)
            XCTAssertGreaterThanOrEqual(
                control.frame.width + geometryTolerance,
                44,
                "\(control.identifier) width",
                file: file,
                line: line
            )
            XCTAssertGreaterThanOrEqual(
                control.frame.height + geometryTolerance,
                44,
                "\(control.identifier) height",
                file: file,
                line: line
            )
        }

        for control in controls.filter({ $0.identifier != "browser.back" &&
            $0.identifier != "browser.forward" &&
            $0.identifier != "browser.reload-stop"
        }) {
            XCTAssertTrue(control.isHittable, file: file, line: line)
        }
        for leftIndex in controls.indices {
            for rightIndex in controls.indices where rightIndex > leftIndex {
                XCTAssertTrue(
                    controls[leftIndex].frame.intersection(controls[rightIndex].frame).isNull,
                    "\(controls[leftIndex].identifier) overlaps \(controls[rightIndex].identifier).",
                    file: file,
                    line: line
                )
            }
        }

        let workspace = app.descendants(matching: .any)["browser.harbor-deck.workspace"]
        XCTAssertTrue(workspace.exists, file: file, line: line)
        // The rail row carries the Workspace swipe and its context menu, so it
        // keeps the 44 pt target height and stays clear of the controls.
        XCTAssertGreaterThanOrEqual(
            workspace.frame.height + geometryTolerance,
            44,
            file: file,
            line: line
        )
        for control in controls {
            XCTAssertTrue(
                workspace.frame.intersection(control.frame).isNull,
                "harbor-deck.workspace overlaps \(control.identifier).",
                file: file,
                line: line
            )
        }
    }

    /// Height of the deck's Workspace title row: it grows with the content
    /// size, which is what the maximum text-size journey compares.
    @MainActor
    private func workspaceTitleHeight(in app: XCUIApplication) -> CGFloat {
        let workspace = app.descendants(matching: .any)["browser.harbor-deck.workspace"]
        XCTAssertTrue(workspace.waitForExistence(timeout: 8))
        return workspace.frame.height
    }

    /// A relaunch restores the persisted normal tab, so the "normal semantics"
    /// of an appearance journey have to be proven on a fresh empty tab instead
    /// of whatever page an earlier journey left behind.
    @MainActor
    private func openFreshNormalTab(in app: XCUIApplication) {
        let header = app.descendants(matching: .any)["browser.focus-voyage.header"]
        if header.exists { return }
        let more = app.buttons["browser.more"]
        XCTAssertTrue(more.waitForExistence(timeout: 8))
        more.tap()
        let newTab = app.buttons["browser.actions.new-tab"]
        XCTAssertTrue(newTab.waitForExistence(timeout: 5))
        newTab.tap()
        XCTAssertTrue(
            header.waitForExistence(timeout: 8),
            "The fresh normal tab must present the focus voyage header."
        )
    }

    @MainActor
    private func createPrivateTab(in app: XCUIApplication) {
        let more = app.buttons["browser.more"]
        XCTAssertTrue(more.waitForExistence(timeout: 5))
        more.tap()
        let newPrivateTab = app.buttons["browser.new-private-tab"]
        XCTAssertTrue(newPrivateTab.waitForExistence(timeout: 3))
        newPrivateTab.tap()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 4))
    }

    @MainActor
    private func attachScreenshot(named name: String, of app: XCUIApplication) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    private func requireSimulator(reason: String) throws {
        guard ProcessInfo.processInfo.environment["SIMULATOR_UDID"] != nil else {
            throw XCTSkip(reason)
        }
    }

    @MainActor
    private func waitForLandscape(
        _ app: XCUIApplication,
        timeout: TimeInterval
    ) -> Bool {
        waitUntil(timeout: timeout) { app.frame.width > app.frame.height }
    }

    @MainActor
    private func waitForPortrait(
        _ app: XCUIApplication,
        timeout: TimeInterval
    ) -> Bool {
        waitUntil(timeout: timeout) { app.frame.height > app.frame.width }
    }

    private func restore(_ orientation: UIDeviceOrientation, on device: XCUIDevice) {
        switch orientation {
        case .portrait, .portraitUpsideDown, .landscapeLeft, .landscapeRight:
            device.orientation = orientation
        default:
            device.orientation = .portrait
        }
    }
}

@MainActor
private final class SystemAccessibilityDisplayController {
    let application: XCUIApplication
    private let increaseContrast: XCUIElement
    private let reduceTransparency: XCUIElement
    private let originalIncreaseContrastEnabled: Bool
    private let originalReduceTransparencyEnabled: Bool

    private init(
        application: XCUIApplication,
        increaseContrast: XCUIElement,
        reduceTransparency: XCUIElement
    ) throws {
        self.application = application
        self.increaseContrast = increaseContrast
        self.reduceTransparency = reduceTransparency
        guard let increaseContrastEnabled =
                MobileUIAcceptanceContract.switchIsOn(increaseContrast),
              let reduceTransparencyEnabled =
                MobileUIAcceptanceContract.switchIsOn(reduceTransparency) else {
            throw XCTSkip(
                "Settings does not expose stable contrast/transparency switch values through XCUI."
            )
        }
        originalIncreaseContrastEnabled = increaseContrastEnabled
        originalReduceTransparencyEnabled = reduceTransparencyEnabled
    }

    static func openControls() throws -> SystemAccessibilityDisplayController {
        let settings = XCUIApplication(bundleIdentifier: "com.apple.Preferences")
        settings.launch()
        try openSettingsRoot(in: settings)
        try tapLocalizedRow(
            labels: ["Accessibility", "Bedienungshilfen"],
            in: settings
        )
        try tapLocalizedRow(
            labels: ["Display & Text Size", "Anzeige & Textgröße"],
            in: settings
        )

        let increaseContrast = try visibleSwitch(
            labels: ["Increase Contrast", "Kontrast erhöhen"],
            in: settings
        )
        let reduceTransparency = try visibleSwitch(
            labels: ["Reduce Transparency", "Transparenz reduzieren"],
            in: settings
        )
        return try SystemAccessibilityDisplayController(
            application: settings,
            increaseContrast: increaseContrast,
            reduceTransparency: reduceTransparency
        )
    }

    func enableIncreasedContrastAndReducedTransparency() throws {
        for (control, name) in controls {
            guard update(control, enabled: true) else {
                throw XCTSkip("XCUI could not enable \(name).")
            }
        }
    }

    func restore() {
        application.activate()
        if !increaseContrast.exists || !reduceTransparency.exists {
            // iOS can reclaim the backgrounded Settings app between the
            // journey and its teardown. It then relaunches at its root and the
            // stored queries no longer resolve, so the original value would
            // leak into every later journey of the same simulator run.
            Self.reopenDisplayPane(application)
        }
        let originals = [
            originalIncreaseContrastEnabled,
            originalReduceTransparencyEnabled,
        ]
        for ((control, name), original) in zip(controls, originals) {
            XCTAssertTrue(
                update(control, enabled: original),
                "The E2E journey must restore the original \(name) setting."
            )
        }
    }

    /// Re-establishes the exact Settings pane after a relaunch without
    /// asserting: the caller still proves the restored value afterwards.
    private static func reopenDisplayPane(_ settings: XCUIApplication) {
        guard (try? openSettingsRoot(in: settings)) != nil else { return }
        _ = try? tapLocalizedRow(
            labels: ["Accessibility", "Bedienungshilfen"],
            in: settings
        )
        _ = try? tapLocalizedRow(
            labels: ["Display & Text Size", "Anzeige & Textgröße"],
            in: settings
        )
    }

    private var controls: [(XCUIElement, String)] {
        [
            (increaseContrast, "Increase Contrast"),
            (reduceTransparency, "Reduce Transparency"),
        ]
    }

    private func update(_ control: XCUIElement, enabled: Bool) -> Bool {
        application.activate()
        guard Self.reveal(control, in: application) else { return false }
        if MobileUIAcceptanceContract.switchIsOn(control) != enabled {
            control.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        return MobileUIAcceptanceContract.waitForSwitch(
            control,
            toEqual: enabled,
            timeout: 4
        )
    }

    private static func visibleSwitch(
        labels: [String],
        in settings: XCUIApplication
    ) throws -> XCUIElement {
        let control = settings.switches.matching(NSPredicate(
            format: "label IN %@",
            labels
        )).firstMatch
        guard reveal(control, in: settings) else {
            throw XCTSkip(
                "Settings switch \(labels.joined(separator: "/")) is not XCUI-visible."
            )
        }
        return control
    }

    private static func reveal(
        _ control: XCUIElement,
        in application: XCUIApplication
    ) -> Bool {
        if control.exists, control.isHittable { return true }
        for _ in 0..<6 {
            application.swipeUp()
            if control.exists, control.isHittable { return true }
        }
        for _ in 0..<6 {
            application.swipeDown()
            if control.exists, control.isHittable { return true }
        }
        return control.exists && control.isHittable
    }
}

@MainActor
private func openSettingsRoot(in settings: XCUIApplication) throws {
    for _ in 0..<7 {
        let accessibility = settings.staticTexts.matching(NSPredicate(
            format: "label IN %@",
            ["Accessibility", "Bedienungshilfen"]
        )).firstMatch
        let display = settings.staticTexts.matching(NSPredicate(
            format: "label IN %@",
            ["Display & Brightness", "Anzeige & Helligkeit"]
        )).firstMatch
        if accessibility.exists || display.exists { return }
        let back = settings.navigationBars.buttons.firstMatch
        guard back.exists else { break }
        back.tap()
    }
    let rootRow = settings.staticTexts.matching(NSPredicate(
        format: "label IN %@",
        [
            "Accessibility", "Bedienungshilfen",
            "Display & Brightness", "Anzeige & Helligkeit",
        ]
    )).firstMatch
    guard rootRow.waitForExistence(timeout: 4) else {
        throw XCTSkip("Settings could not be returned to its visible root through XCUI.")
    }
}

@MainActor
private func tapLocalizedRow(
    labels: [String],
    in settings: XCUIApplication
) throws {
    let row = settings.staticTexts.matching(NSPredicate(
        format: "label IN %@",
        labels
    )).firstMatch
    for _ in 0..<8 where !row.exists || !row.isHittable {
        settings.swipeUp()
    }
    guard row.waitForExistence(timeout: 4), row.isHittable else {
        throw XCTSkip("Settings row \(labels.joined(separator: "/")) is not XCUI-visible.")
    }
    row.tap()
}

@MainActor
private func waitUntil(
    timeout: TimeInterval,
    condition: () -> Bool
) -> Bool {
    let deadline = Date().addingTimeInterval(timeout)
    repeat {
        if condition() { return true }
        RunLoop.current.run(until: Date().addingTimeInterval(0.05))
    } while Date() < deadline
    return condition()
}
