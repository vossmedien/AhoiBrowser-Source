import XCTest

/// Shared steps for the ADR 0012 journeys (recent-tab flick, Workspace
/// merge, Web Extension spike). They run against the DEBUG candidate with
/// the deterministic `-AhoiUITestFixture` population and public
/// `https://example.com/?…` pages, not the local HTTPS fixture server.
extension MobileBrowserUITestCase {
    static let adr0012StateTimeout: TimeInterval = 10
    static let adr0012NetworkTimeout: TimeInterval = 20

    /// A VoiceOver journey that failed half-way must not leave VoiceOver
    /// on: every tap would then only move its cursor.
    @MainActor
    func ensureVoiceOverOff() {
        guard #available(iOS 27.0, *) else { return }
        let voiceOver = XCUIDevice.shared.voiceOverService
        for _ in 0..<3 where voiceOver.isEnabled {
            try? voiceOver.disable()
            RunLoop.current.run(until: Date().addingTimeInterval(1))
        }
        XCTAssertFalse(voiceOver.isEnabled, "VoiceOver must be off.")
    }

    @MainActor
    func addressControl(in app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(
            format: "identifier IN %@", ["browser.address", "browser.address.private"]
        )).firstMatch
    }

    /// The address control's value is the selected tab's full URL.
    @MainActor
    func waitForAddressValue(
        containing text: String,
        in app: XCUIApplication,
        timeout: TimeInterval = adr0012StateTimeout
    ) -> Bool {
        let expectation = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value CONTAINS %@", text),
            object: addressControl(in: app)
        )
        return XCTWaiter.wait(for: [expectation], timeout: timeout)
            == .completed
    }

    @MainActor
    func currentAddress(in app: XCUIApplication) -> String {
        addressControl(in: app).value as? String ?? ""
    }

    @MainActor
    func visibleTabCount(in app: XCUIApplication) -> Int? {
        let tabs = app.buttons["browser.tabs"]
        if let value = tabs.value as? String,
           let count = Int(value.trimmingCharacters(in: .whitespaces)) {
            return count
        }
        return Int(tabs.label.prefix { $0.isNumber })
    }

    /// One-finger horizontal drags across the Harbor Deck's address
    /// control, one per direction. XCUI calls the control unhittable (the
    /// web view's frame reaches under the deck), so the drags use its
    /// visible frame.
    ///
    /// Several directions are one flick sequence: the control is resolved
    /// once and the drags follow each other directly. Resolving it again
    /// before every drag costs XCTest about a second, which put two
    /// "consecutive" flicks 2.13 s apart on a loaded host, beyond the 2 s in
    /// which a flick continues a sequence (voll-ipad-1, 12 Nov 2026).
    @MainActor
    func flickAddress(
        _ directions: Int...,
        in app: XCUIApplication,
        distance: CGFloat = 170,
        hold: TimeInterval = 0
    ) {
        let address = addressControl(in: app)
        XCTAssertTrue(address.waitForExistence(timeout: 5))
        let frame = address.frame
        let origin = app.coordinate(
            withNormalizedOffset: CGVector(dx: 0, dy: 0)
        )
        for direction in directions {
            let startX = direction > 0
                ? frame.minX + 24
                : frame.maxX - 24
            let endX = direction > 0
                ? min(frame.maxX, startX + distance)
                : max(frame.minX, startX - distance)
            let start = origin.withOffset(CGVector(dx: startX, dy: frame.midY))
            let end = origin.withOffset(CGVector(dx: endX, dy: frame.midY))
            start.press(
                forDuration: 0.05,
                thenDragTo: end,
                withVelocity: .default,
                thenHoldForDuration: hold
            )
        }
    }

    /// Opens `url` through the address editor and waits for the public
    /// example.com page. `isHittable` is a false signal for the address
    /// over a loaded page (79828c0); the editor field proves the tap.
    @MainActor
    func openExamplePage(_ url: URL, in app: XCUIApplication) {
        let address = addressControl(in: app)
        XCTAssertTrue(
            address.waitForExistence(timeout: Self.adr0012StateTimeout)
        )
        // A blank tab exposes a localized address prompt, not an empty value.
        let startsBlank = URL(string: address.value as? String ?? "")?.host == nil
        let needsKeystrokes = address.identifier == "browser.address.private" || startsBlank
        address.tap()
        let field = app.textFields["browser.address.field"]
        if !field.waitForExistence(timeout: 2) {
            // A tap immediately after switcher dismissal can hit its outgoing
            // presentation. Retap the current real control once, then prove it.
            addressControl(in: app).tap()
        }
        XCTAssertTrue(waitForHittable(field, timeout: Self.adr0012StateTimeout))
        clearAddressEditor(field, in: app)
        if needsKeystrokes {
            // SDK27 XCUI dropped even the two-character chunk "ht" on the
            // private/new blank sheet. Verify each native keystroke prefix.
            field.tap()
            var prefix = ""
            for character in url.absoluteString {
                field.typeText(String(character))
                prefix.append(character)
                let entered = XCTNSPredicateExpectation(
                    predicate: NSPredicate(format: "value == %@", prefix), object: field)
                // The deadline only bounds a slow host: on a loaded simulator
                // the first value query started 1.3 s after the keystroke
                // and took 0.8 s, past the former 2 s. A dropped keystroke
                // never reaches the exact prefix and still fails here.
                XCTAssertEqual(
                    XCTWaiter.wait(for: [entered], timeout: Self.adr0012StateTimeout),
                    .completed
                )
            }
            XCTAssertEqual(field.value as? String, url.absoluteString)
        } else {
            enterExactAddress(url.absoluteString, into: field, in: app)
        }
        let go = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitForHittable(go, timeout: Self.adr0012StateTimeout))
        let tappedAt = Date()
        go.tap()
        if Date().timeIntervalSince(tappedAt) > 30 {
            // A tap normally returns within seconds. One that takes more than
            // 30 s was held up by XCUITest's idle wait (60 s when the app never
            // reports idle, seen on iPad only, e.g. voll-ipad-6). Keep the
            // element tree so the animating element can be named afterwards.
            // Diagnostic only; remove once the cause is known.
            attachTree(app, "idle-hang-after-navigate")
        }
        XCTAssertTrue(
            field.waitForNonExistence(timeout: Self.adr0012StateTimeout)
        )
        let displayedAddress = addressControl(in: app)
        XCTAssertTrue(displayedAddress.waitForExistence(timeout: 5))
        if displayedAddress.identifier == "browser.address.private" {
            // Private chrome exposes only the origin. The editor above proved
            // the full input; the caller's PageProbe proves the loaded query.
            XCTAssertTrue(waitForAddressValue(containing: url.host ?? "example.com", in: app))
            XCTAssertFalse(currentAddress(in: app).contains(url.absoluteString))
        } else {
            let exactAddress = XCTNSPredicateExpectation(
                predicate: NSPredicate(format: "value == %@", url.absoluteString), object: displayedAddress)
            XCTAssertEqual(XCTWaiter.wait(for: [exactAddress], timeout: 8), .completed,
                           "Expected \(url.absoluteString), got \(currentAddress(in: app)).")
        }
        XCTAssertTrue(
            exampleDomainPage(in: app).waitForExistence(
                timeout: Self.adr0012NetworkTimeout
            ),
            "The public example.com page must load."
        )
    }

    @MainActor
    func showTabSwitcher(_ app: XCUIApplication) {
        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: 5))
        tabs.tap()
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.tabs.list"]
                .waitForExistence(timeout: Self.adr0012StateTimeout)
        )
    }

    @MainActor
    func switcherRow(
        containing text: String,
        in app: XCUIApplication
    ) -> XCUIElement {
        app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS[c] %@",
            "browser.tab-row.",
            text
        )).firstMatch
    }

    /// Selects a tab through the switcher, which refreshes its
    /// most-recent-use time exactly like a person picking it.
    @MainActor
    func selectTabInSwitcher(
        rowContaining text: String,
        expectAddress address: String,
        in app: XCUIApplication
    ) {
        showTabSwitcher(app)
        let row = switcherRow(containing: text, in: app)
        XCTAssertTrue(
            waitForHittable(row, timeout: Self.adr0012StateTimeout),
            "The switcher must list a tab containing '\(text)'."
        )
        row.tap()
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.tabs.list"]
                .waitForNonExistence(timeout: Self.adr0012StateTimeout)
        )
        XCTAssertTrue(
            waitForAddressValue(containing: address, in: app),
            "Selecting '\(text)' must show \(address); "
                + "got \(currentAddress(in: app))."
        )
    }

    @MainActor
    func attachEvidence(_ app: XCUIApplication, _ name: String) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    @MainActor
    func attachTree(_ app: XCUIApplication, _ name: String) {
        let attachment = XCTAttachment(string: app.debugDescription)
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    /// Sends a hardware-keyboard chord that must reach the app.
    ///
    /// XCTest's first `typeText` in a simulator boot session detaches the
    /// simulated hardware keyboard (`-[UIKeyboardImpl detachHardwareKeyboard]`).
    /// From then on no UIKit process registers its key commands with
    /// backboardd, and a chord that SpringBoard registered before, such as
    /// Command-W ("Close Window"), goes to SpringBoard instead of the app
    /// (ziel-ipad-1, 12 Nov 2026: `KCMD: match` in SpringBoard, no key press
    /// in the app). Reattaching the keyboard restores what a person with a
    /// hardware keyboard has: the app registers again and receives the chord
    /// (ziel-ipad-2, 12 Nov 2026).
    @MainActor
    func typeHardwareKeyCommand(
        _ key: String,
        modifierFlags: XCUIElement.KeyModifierFlags,
        in app: XCUIApplication,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        XCTAssertTrue(
            reattachSimulatorHardwareKeyboard(),
            "The simulator's hardware keyboard must be attached for key commands.",
            file: file,
            line: line
        )
        app.typeKey(key, modifierFlags: modifierFlags)
    }

    /// Test-runner only: GraphicsServices has no public counterpart, and the
    /// headless simulator has no "Connect Hardware Keyboard" menu to use.
    @MainActor
    private func reattachSimulatorHardwareKeyboard() -> Bool {
        #if targetEnvironment(simulator)
        typealias SetAttached = @convention(c) (Bool, UInt8) -> Void
        let path = "/System/Library/PrivateFrameworks/GraphicsServices.framework/GraphicsServices"
        guard let handle = dlopen(path, RTLD_NOW),
              let symbol = dlsym(handle, "GSEventSetHardwareKeyboardAttached")
        else { return false }
        unsafeBitCast(symbol, to: SetAttached.self)(true, 0)
        // UIKit processes register their key commands on the attach
        // notification; give the app one beat before the chord is sent.
        RunLoop.current.run(until: Date().addingTimeInterval(0.5))
        return true
        #else
        return true
        #endif
    }
}
