import UIKit
import XCTest

// Face ID shield of private sessions: leaving and returning, cancelled and
// failed authentication, retained content after unlock (split from
// AhoiMobileUITests.swift, source line budget).
extension AhoiMobileUITests {
    @MainActor
    func testPrivateSessionIsShieldedAfterLeavingAndReturning() throws {
        guard ProcessInfo.processInfo.environment["AHOI_PRIVATE_LOCK_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the device-authentication UI journey.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))

        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        // The settings form is lazy: the private-lock section can sit below the
        // fold, especially on iPad. The shared helper scrolls until the switch
        // exists and is reachable, and fails the journey when it never appears.
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )
        guard XCTWaiter.wait(for: [enabled], timeout: 4) == .completed else {
            attachScreenshot(named: "private-lock-device-auth-unavailable", of: app)
            XCTFail("The real device-authentication setting did not enable on this device.")
            return
        }
        app.buttons["settings.done"].tap()

        // "New private tab" opens an address draft first; start with a real tab.
        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 8))
        attachScreenshot(named: "private-lock-before-background", of: app)

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(
            unlock.waitForExistence(timeout: 8),
            "Returning to a retained private session must show the native lock shield."
        )
        XCTAssertFalse(
            app.buttons["browser.address.private"].exists,
            "The shield must not expose private browser controls to accessibility."
        )
        attachScreenshot(named: "private-lock-after-return", of: app)
    }

    /// A private address that is still being typed has no tab yet. It needs the
    /// same lock. AHOI_PRIVATE_LOCK_MATCH=1 says the caller answers Face ID.
    @MainActor
    func testPrivateAddressDraftIsShieldedBeforeItsFirstTab() throws {
        let environment = ProcessInfo.processInfo.environment
        guard environment["AHOI_PRIVATE_LOCK_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the device-authentication UI journey.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )
        XCTAssertEqual(XCTWaiter.wait(for: [enabled], timeout: 4), .completed)
        app.buttons["settings.done"].tap()

        app.buttons["browser.more"].tap()
        let privateTab = app.buttons["browser.new-private-tab"]
        XCTAssertTrue(privateTab.waitForExistence(timeout: 3))
        privateTab.tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        field.tap()
        field.typeText("geheimer entwurf")
        attachScreenshot(named: "private-draft-before-background", of: app)

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8), "The first private draft must be locked.")
        XCTAssertFalse(field.exists, "The shield must not expose the typed address.")
        attachScreenshot(named: "private-draft-after-return", of: app)
        guard environment["AHOI_PRIVATE_LOCK_MATCH"] == "1" else { return }
        unlock.tap()
        XCTAssertTrue(field.waitForExistence(timeout: 12))
        XCTAssertEqual(field.value as? String, "geheimer entwurf")
        attachScreenshot(named: "private-draft-unlocked", of: app)
    }

    @MainActor
    func testPrivateSessionRemainsShieldedWhenAuthenticationIsCancelled() throws {
        guard ProcessInfo.processInfo.environment["AHOI_PRIVATE_LOCK_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the device-authentication UI journey.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))

        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        // The settings form is lazy: the private-lock section can sit below the
        // fold, especially on iPad. The shared helper scrolls until the switch
        // exists and is reachable, and fails the journey when it never appears.
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )
        guard XCTWaiter.wait(for: [enabled], timeout: 4) == .completed else {
            attachScreenshot(named: "private-lock-cancel-device-auth-unavailable", of: app)
            XCTFail("The real device-authentication setting did not enable on this device.")
            return
        }
        app.buttons["settings.done"].tap()

        // "New private tab" opens an address draft first; start with a real tab.
        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 8))
        XCUIDevice.shared.press(.home)
        app.activate()

        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        unlock.tap()
        let springboard = XCUIApplication(bundleIdentifier: "com.apple.springboard")
        let authenticationUI = springboard.otherElements["authentication_ui"]
        guard authenticationUI.waitForExistence(timeout: 8) else {
            attachScreenshot(named: "private-lock-cancel-auth-prompt-missing", of: app)
            XCTFail("The real device-authentication screen must be presented.")
            return
        }
        attachScreenshot(named: "private-lock-authentication-prompt", of: app)
        let cancel = springboard.buttons["Cancel"]
        XCTAssertTrue(cancel.waitForExistence(timeout: 3))
        cancel.tap()

        XCTAssertTrue(unlock.waitForExistence(timeout: 5))
        XCTAssertFalse(
            app.buttons["browser.address.private"].exists,
            "Cancelling device authentication must never expose the private tab."
        )
        attachScreenshot(named: "private-lock-after-authentication-cancel", of: app)
    }

    @MainActor
    func testLoadedPrivatePageStaysShieldedAfterCancelAndSecondBackground() throws {
        guard ProcessInfo.processInfo.environment["AHOI_PRIVATE_LOCK_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the device-authentication UI journey.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))

        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        // The settings form is lazy: the private-lock section can sit below the
        // fold, especially on iPad. The shared helper scrolls until the switch
        // exists and is reachable, and fails the journey when it never appears.
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )
        guard XCTWaiter.wait(for: [enabled], timeout: 4) == .completed else {
            attachScreenshot(named: "private-loaded-page-device-auth-unavailable", of: app)
            XCTFail("The real device-authentication setting did not enable on this device.")
            return
        }
        app.buttons["settings.done"].tap()

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        let privateAddress = app.buttons["browser.address.private"]
        XCTAssertTrue(privateAddress.waitForExistence(timeout: 8))
        let privatePage = app.webViews.staticTexts["Scale tab"]
        XCTAssertTrue(privatePage.waitForExistence(timeout: 8))
        attachScreenshot(named: "private-loaded-page-before-background", of: app)

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        unlock.tap()
        let springboard = XCUIApplication(bundleIdentifier: "com.apple.springboard")
        XCTAssertTrue(springboard.otherElements["authentication_ui"].waitForExistence(timeout: 8))
        let cancel = springboard.buttons["Cancel"]
        XCTAssertTrue(cancel.waitForExistence(timeout: 3))
        cancel.tap()
        XCTAssertTrue(unlock.waitForExistence(timeout: 5))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        attachScreenshot(named: "private-loaded-page-after-cancel", of: app)

        XCUIDevice.shared.press(.home)
        app.activate()
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        XCTAssertTrue(unlock.isHittable)
        NSLog("AHOI_PRIVATE_LOCK_SECOND_RETURN_READY")
        // Keep the actual foreground scene observable for a separately captured
        // Simulator screenshot; XCTest's repeated screenshot API can return an
        // empty frame even while the external compositor still shows the shield.
        if ProcessInfo.processInfo.environment["AHOI_PRIVATE_LOCK_CAPTURE_HOLD"] == "1" {
            Thread.sleep(forTimeInterval: 8)
        }

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.launch()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        XCTAssertFalse(privateAddress.exists)
        XCTAssertFalse(privatePage.exists)
    }

    /// Requires a Simulator whose Face ID enrollment the host enabled beforehand
    /// (`notifyutil -s com.apple.BiometricKit.enrollmentChanged 1`); the match is
    /// the Simulator's own biometric event, not an app-side bypass.
    @MainActor
    func testLoadedPrivatePageUnlocksWithRetainedContentAndRelocks() throws {
        let environment = ProcessInfo.processInfo.environment
        guard environment["AHOI_PRIVATE_LOCK_E2E"] == "1",
              environment["AHOI_PRIVATE_LOCK_SIMULATED_FACE_ID"] == "1" else {
            throw XCTSkip("Explicitly opt in with an enrolled Simulator Face ID.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))

        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        // The settings form is lazy: the private-lock section can sit below the
        // fold, especially on iPad. The shared helper scrolls until the switch
        // exists and is reachable, and fails the journey when it never appears.
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )
        guard XCTWaiter.wait(for: [enabled], timeout: 4) == .completed else {
            attachScreenshot(named: "private-unlock-device-auth-unavailable", of: app)
            XCTFail("The real device-authentication setting did not enable on this device.")
            return
        }
        app.buttons["settings.done"].tap()

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        let privateAddress = app.buttons["browser.address.private"]
        XCTAssertTrue(privateAddress.waitForExistence(timeout: 8))
        let privatePage = app.webViews.staticTexts["Scale tab"]
        XCTAssertTrue(privatePage.waitForExistence(timeout: 8))

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        unlock.tap()
        // Let the system biometric sheet appear before the Simulator match event.
        Thread.sleep(forTimeInterval: 2)
        attachScreenshot(named: "private-unlock-face-id-prompt", of: app)
        let systemUI = XCTAttachment(
            string: XCUIApplication(bundleIdentifier: "com.apple.springboard").debugDescription
        )
        systemUI.name = "private-unlock-system-auth-hierarchy"
        systemUI.lifetime = .keepAlways
        add(systemUI)
        // The host may also deliver the same Simulator match event while this waits.
        NSLog("AHOI_PRIVATE_UNLOCK_AWAITING_MATCH")
        CFNotificationCenterPostNotification(
            CFNotificationCenterGetDarwinNotifyCenter(),
            CFNotificationName("com.apple.BiometricKit_Sim.pearl.match" as CFString),
            nil, nil, true
        )

        XCTAssertTrue(privateAddress.waitForExistence(timeout: 20))
        XCTAssertTrue(privatePage.waitForExistence(timeout: 5))
        XCTAssertFalse(unlock.exists)
        attachScreenshot(named: "private-unlock-retained-page", of: app)

        XCUIDevice.shared.press(.home)
        app.activate()
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        attachScreenshot(named: "private-unlock-relocked", of: app)

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.launch()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        XCTAssertFalse(privateAddress.exists)
        XCTAssertFalse(privatePage.exists)
    }

    /// Same Simulator Face ID opt-in as the unlock journey; the host delivers a
    /// non-matching face (`com.apple.BiometricKit_Sim.pearl.nomatch`).
    @MainActor
    func testFailedFaceIDKeepsLoadedPrivatePageShielded() throws {
        let environment = ProcessInfo.processInfo.environment
        guard environment["AHOI_PRIVATE_LOCK_E2E"] == "1",
              environment["AHOI_PRIVATE_LOCK_SIMULATED_FACE_ID_NOMATCH"] == "1" else {
            throw XCTSkip("Explicitly opt in with an enrolled Simulator Face ID.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        // The settings form is lazy: the private-lock section can sit below the
        // fold, especially on iPad. The shared helper scrolls until the switch
        // exists and is reachable, and fails the journey when it never appears.
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        XCTAssertTrue(XCTWaiter.wait(for: [XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )], timeout: 4) == .completed)
        app.buttons["settings.done"].tap()

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        let privateAddress = app.buttons["browser.address.private"]
        let privatePage = app.webViews.staticTexts["Scale tab"]
        XCTAssertTrue(privatePage.waitForExistence(timeout: 8))

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        unlock.tap()
        NSLog("AHOI_PRIVATE_UNLOCK_AWAITING_NOMATCH")
        // The host sends non-matching faces; the system eventually offers a
        // retry/passcode sheet, which the test cancels.
        Thread.sleep(forTimeInterval: 6)
        XCTAssertFalse(privatePage.exists, "A failed face must never reveal the private page.")
        XCTAssertFalse(privateAddress.exists)
        attachScreenshot(named: "private-nomatch-shielded", of: app)
        let springboard = XCUIApplication(bundleIdentifier: "com.apple.springboard")
        let cancel = springboard.buttons.matching(
            NSPredicate(format: "label IN %@", ["Cancel", "Abbrechen"])
        ).firstMatch
        if cancel.waitForExistence(timeout: 8) { cancel.tap() }
        XCTAssertTrue(unlock.waitForExistence(timeout: 8))
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        attachScreenshot(named: "private-nomatch-after-cancel", of: app)
    }

    /// The native shield over a loaded private page must pass Xcode's
    /// accessibility audit and must not leave private content in the
    /// accessibility tree. Needs no biometric event: it audits the locked state.
    @MainActor
    func testPrivateLockShieldPassesAccessibilityAudit() throws {
        guard ProcessInfo.processInfo.environment["AHOI_PRIVATE_LOCK_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the device-authentication UI journey.")
        }
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        defer { app.terminate() }
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        XCTAssertTrue(XCTWaiter.wait(for: [XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", "1"), object: toggle
        )], timeout: 5) == .completed)
        app.buttons["settings.done"].tap()

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments([
            "-AhoiUITestFixture", "-AhoiUITestPrivateTabCount", "1", "-AhoiUITestSelectPrivate",
        ])
        app.launch()
        let privateAddress = app.buttons["browser.address.private"]
        let privatePage = app.webViews.staticTexts["Scale tab"]
        XCTAssertTrue(privatePage.waitForExistence(timeout: 10))

        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 10))
        XCTAssertTrue(unlock.isEnabled)
        XCTAssertFalse(privatePage.exists)
        XCTAssertFalse(privateAddress.exists)
        XCTAssertEqual(
            app.webViews.count, 0,
            "No web content may remain reachable by assistive technology behind the shield."
        )
        attachScreenshot(named: "private-lock-audit-shield", of: app)
        let tree = XCTAttachment(string: app.debugDescription)
        tree.name = "private-lock-audit-accessibility-tree"
        tree.lifetime = .keepAlways
        add(tree)

        var findings: [String] = []
        var coveredSceneNotes: [String] = []
        try app.performAccessibilityAudit { issue in
            let line = "\(issue.auditType) \(issue.compactDescription) — "
                + "\(issue.element?.debugDescription ?? "no element") — "
                + issue.detailedDescription
            // The shield is UIKit only (two labels and one button) and replaces
            // the window's accessibility elements. The audit still walks the
            // SwiftUI scene underneath and reports its text as possibly clipped;
            // XCUITest cannot resolve those nodes to an element because the
            // shield hides them (ziel-ipad-2, 12 Nov 2026: three such notes).
            //
            // The same covered scene yields a Dynamic Type note ("partially
            // unsupported", no element), measured on the iPhone, that is not a
            // property of the product state: 96 audits of the unchanged locked state
            // reported it 49 times and not 47 times, mostly alternating from
            // one audit to the next, with and without the pinned content size
            // and whether or not the SwiftUI cover or its symbol is exposed to
            // accessibility; the unlocked private page reported nothing
            // (diag-iphone-2/3/4, 14 Nov 2026). Setting it aside is a deliberate
            // loosening, decided by the user on 14 Nov 2026.
            //
            // Only these two kinds of element-less notes on a covered SwiftUI
            // node are set aside, on either device and whatever their wording.
            // Any other issue, and any issue that names an element, is a
            // finding and fails the journey.
            if issue.element == nil,
               issue.auditType == .textClipped || issue.auditType == .dynamicType,
               issue.detailedDescription.contains("SwiftUI.AccessibilityNode") {
                coveredSceneNotes.append(line)
            } else {
                findings.append(line)
            }
            return true // collected below and asserted with the full report
        }
        let report = XCTAttachment(
            string: (findings + coveredSceneNotes).isEmpty
                ? "no issues"
                : (findings + coveredSceneNotes).joined(separator: "\n")
        )
        report.name = "private-lock-audit-issues"
        report.lifetime = .keepAlways
        add(report)
        XCTAssertTrue(findings.isEmpty, findings.joined(separator: "\n"))
        // The shield's only operable control must stay fully on screen.
        XCTAssertTrue(
            app.windows.firstMatch.frame.contains(unlock.frame),
            "The unlock control must be fully visible on screen."
        )
        // The audit must not reveal the page either.
        XCTAssertTrue(unlock.exists)
        XCTAssertFalse(privatePage.exists)
    }
}
