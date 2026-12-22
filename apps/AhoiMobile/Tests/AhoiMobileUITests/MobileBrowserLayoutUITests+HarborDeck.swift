import XCTest

// Harbor Deck collapse and restore: page and nested scrolling, programmatic
// scrolling, jitter and interactive web presentations (split from
// MobileBrowserLayoutUITests.swift, source line budget).
extension MobileBrowserLayoutUITests {
    @MainActor
    func dragPageUpKeepingFixtureActionsVisible(_ webView: XCUIElement) {
        // A full XCUI swipe scales with the destination and can move the
        // dialog/file controls outside WebKit's physical-device accessibility
        // projection. This bounded drag still exceeds the 28-point chrome
        // threshold while retaining the controls as visible tap targets.
        let start = webView.coordinate(
            withNormalizedOffset: CGVector(dx: 0.5, dy: 0.68)
        )
        let end = webView.coordinate(
            withNormalizedOffset: CGVector(dx: 0.5, dy: 0.54)
        )
        start.press(forDuration: 0.05, thenDragTo: end)
    }

    @MainActor
    func drag(
        _ element: XCUIElement,
        fromY: CGFloat,
        toY: CGFloat
    ) {
        // The jitter journey passes the fixture's non-interactive nested
        // scroller, so its center remains a stable scroll target throughout.
        let start = element.coordinate(
            withNormalizedOffset: CGVector(dx: 0.5, dy: fromY)
        )
        let end = element.coordinate(
            withNormalizedOffset: CGVector(dx: 0.5, dy: toY)
        )
        start.press(forDuration: 0.08, thenDragTo: end)
    }

    /// Drags a fixed number of points instead of a fraction of the element
    /// height. `MobileChromeVisibilityPolicy.expandTravel` is a 14 pt constant,
    /// so a deliberately sub-threshold correction expressed as a fraction of a
    /// taller element silently crosses it: 0.012 of the iPhone's web view is
    /// about 8 pt, the same fraction of the iPad's is about 14.5 pt.
    @MainActor
    func drag(
        _ element: XCUIElement,
        fromY: CGFloat,
        byPoints dy: CGFloat
    ) {
        let start = element.coordinate(
            withNormalizedOffset: CGVector(dx: 0.5, dy: fromY)
        )
        let end = start.withOffset(CGVector(dx: 0, dy: dy))
        start.press(forDuration: 0.08, thenDragTo: end)
    }

    @MainActor
    func assertReachableHitTarget(
        _ element: XCUIElement,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        XCTAssertTrue(element.waitForExistence(timeout: stateTimeout), file: file, line: line)
        let hittable = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "hittable == true"),
            object: element
        )
        XCTAssertEqual(
            XCTWaiter.wait(for: [hittable], timeout: stateTimeout),
            .completed,
            "Collapsed Harbor Deck controls must remain tappable.",
            file: file,
            line: line
        )
        XCTAssertGreaterThanOrEqual(element.frame.width, 44, file: file, line: line)
        XCTAssertGreaterThanOrEqual(element.frame.height, 44, file: file, line: line)
    }

    @MainActor
    func testHarborDeckCollapsesOnPageScrollAndRestoresOnReverseScroll() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        let reload = app.buttons["browser.reload-stop"]
        let webView = app.webViews.firstMatch
        XCTAssertTrue(reload.waitForExistence(timeout: 8))
        XCTAssertTrue(webView.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(
            webView.staticTexts["Ahoi fixture page"].waitForExistence(timeout: stateTimeout),
            "Scroll assertions start only after the deterministic document is ready."
        )
        let expandedWebFrame = webView.frame

        webView.swipeUp()
        assertScrolledChrome(in: app)
        XCTAssertEqual(webView.frame.width, expandedWebFrame.width, accuracy: 1)
        XCTAssertEqual(
            webView.frame.height,
            expandedWebFrame.height,
            accuracy: 1,
            "Chrome motion must not resize the live WebView viewport."
        )
        assertReachableHitTarget(app.buttons["browser.address"])
        assertReachableHitTarget(app.buttons["browser.tabs"])
        assertReachableHitTarget(app.buttons["browser.more"])

        let heading = webView.staticTexts["Ahoi fixture page"]
        webView.swipeUp()
        // Evaluate only once the bounce has settled: the page no longer moves.
        XCTAssertTrue(
            waitForStableFrame(of: heading, timeout: stateTimeout),
            "The page must come to rest after the bottom bounce."
        )
        assertScrolledChrome(in: app, settled: true)

        webView.swipeDown()
        XCTAssertTrue(reload.waitForExistence(timeout: stateTimeout))
    }

    @MainActor
    func testProgrammaticPageScrollDoesNotCollapseHarborDeck() throws {
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture",
            "-AhoiPerformanceWorkload", "scroll",
            "-AhoiPerformanceEvidenceScenario", "scroll-motion-standard",
            "-AhoiPerformanceEvidenceNonce", "layout-scroll-is-not-user-intent",
            "-AhoiPerformanceEvidenceMarker", "ahoi-performance-scroll-motion-standard.json",
            "-AhoiPerformanceReduceMotionOverride", "false",
        ])

        let reload = app.buttons["browser.reload-stop"]
        let page = app.webViews.firstMatch.staticTexts["Ahoi fixture page"]
        XCTAssertTrue(reload.waitForExistence(timeout: 8))
        // Gate on the committed fixture load first. The page renders promptly,
        // but WebKit's remote accessibility tree can stay unreachable
        // (kAXErrorServerNotFound) for a few seconds after launch while the
        // scripted scroll workload runs; the ~20 s workload outlasts this wait.
        let loadedAddress = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value CONTAINS %@", "fixture.ahoibrowser.test"),
            object: app.buttons["browser.address"]
        )
        XCTAssertEqual(XCTWaiter.wait(for: [loadedAddress], timeout: 8), .completed)
        XCTAssertTrue(page.waitForExistence(timeout: 8))
        // Wait for the workload's scripted travel itself instead of a fixed
        // delay: the workload may already be mid-cycle, so require the heading
        // to jump by more than 100 pt in both directions (one scrollTo down and
        // one up) while the deck is present at every sample.
        var previousY = page.frame.minY
        var travelledDown = false
        var travelledUp = false
        var deckAlwaysPresent = true
        var samples: [CGFloat] = [previousY]
        _ = waitUntil(timeout: 20) {
            deckAlwaysPresent = deckAlwaysPresent && reload.exists
            let y = page.frame.minY
            samples.append(y)
            if y < previousY - 100 { travelledDown = true }
            if y > previousY + 100 { travelledUp = true }
            previousY = y
            return (travelledDown && travelledUp) || !deckAlwaysPresent
        }
        let trace = XCTAttachment(string: "samples=\(samples)")
        trace.name = "scripted-scroll-heading-minY"
        trace.lifetime = .keepAlways
        add(trace)
        XCTAssertTrue(travelledDown, "The scripted workload must scroll the page down.")
        XCTAssertTrue(travelledUp, "The scripted workload must scroll the page back up.")
        XCTAssertTrue(
            deckAlwaysPresent && reload.exists,
            "Scripted scrollTo travel must not masquerade as a finger gesture."
        )
        // With the full deck over a loaded page `isHittable` is a false
        // signal for the address (79828c0); prove input instead.
        assertBrowserAcceptsAddressInput(in: app)
    }

    @MainActor
    func testHarborDeckTracksNestedScrollerAndRestoresOnReverseScroll() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        let reload = app.buttons["browser.reload-stop"]
        let webView = app.webViews.firstMatch
        XCTAssertTrue(reload.waitForExistence(timeout: 8))
        XCTAssertTrue(webView.waitForExistence(timeout: stateTimeout))

        let activate = webView.buttons["Activate nested scroll fixture"]
        XCTAssertTrue(activate.waitForExistence(timeout: stateTimeout))
        // The fixture page is longer than an iPad viewport, and XCUI cannot
        // scroll a web-view element into view on its own.
        for _ in 0..<4 where !activate.isHittable { webView.swipeUp() }
        XCTAssertTrue(waitForHittable(activate, timeout: stateTimeout))
        activate.tap()

        let nestedScroller = webView.descendants(matching: .any).matching(NSPredicate(
            format: "label BEGINSWITH %@",
            "Nested scroll fixture"
        )).firstMatch
        let startMarker = webView.staticTexts["Nested scroll starts here"]
        XCTAssertTrue(nestedScroller.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(startMarker.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(
            reload.exists,
            "The deck must still be expanded, or the collapse below proves nothing."
        )
        let initialMarkerY = startMarker.frame.minY

        nestedScroller.swipeUp()
        XCTAssertTrue(
            waitUntil(timeout: stateTimeout) { startMarker.frame.minY < initialMarkerY - 24 },
            "The gesture must move the nested page region before chrome is evaluated."
        )
        assertScrolledChrome(in: app)

        nestedScroller.swipeDown()
        XCTAssertTrue(
            reload.waitForExistence(timeout: stateTimeout),
            "Reverse travel inside the nested scroller must restore the full Harbor Deck."
        )
    }

    @MainActor
    func testHarborDeckIgnoresJitterAndExpandsOnIntentionalReverseTravel() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        let reload = app.buttons["browser.reload-stop"]
        let webView = app.webViews.firstMatch
        XCTAssertTrue(reload.waitForExistence(timeout: 8))
        XCTAssertTrue(webView.waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(webView.staticTexts["Ahoi fixture page"].waitForExistence(timeout: stateTimeout))

        // The nested fixture is an interactive-control-free production scroll path.
        let activate = webView.buttons["Activate nested scroll fixture"]
        XCTAssertTrue(activate.waitForExistence(timeout: stateTimeout))
        activate.tap()
        let scrollSurface = webView.descendants(matching: .any).matching(NSPredicate(
            format: "label BEGINSWITH %@",
            "Nested scroll fixture"
        )).firstMatch
        XCTAssertTrue(scrollSurface.waitForExistence(timeout: stateTimeout))

        drag(scrollSurface, fromY: 0.72, toY: 0.52)
        assertScrolledChrome(in: app)

        // Three deliberately bounded opposite-direction corrections model a
        // settling finger without depending on WebKit's pixel projection.
        // They are expressed in points and stay below the product's 14 pt
        // expansion travel; a fraction of the element height would exceed it
        // on the taller iPad web view. The values are the travel the former
        // fractions (0.012 to 0.016) produced on the iPhone web view. None may
        // flicker the deck open.
        for dy in [8, 9, 11] as [CGFloat] {
            drag(scrollSurface, fromY: 0.52, byPoints: dy)
        }
        XCTAssertTrue(
            waitForStableFrame(
                of: webView.staticTexts["Nested scroll starts here"],
                timeout: stateTimeout
            ),
            "The nested scroller must come to rest before the deck is evaluated."
        )
        assertScrolledChrome(in: app, settled: true)

        drag(scrollSurface, fromY: 0.48, toY: 0.62)
        XCTAssertTrue(
            reload.waitForExistence(timeout: stateTimeout),
            "A deliberate reverse gesture must restore the complete deck."
        )
        XCTAssertEqual(app.buttons.matching(identifier: "browser.address").count, 1)
    }

    @MainActor
    func testInteractiveWebPresentationsExpandCollapsedHarborDeck() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        let reload = app.buttons["browser.reload-stop"]
        let webView = app.webViews.firstMatch
        XCTAssertTrue(reload.waitForExistence(timeout: 8))
        XCTAssertTrue(
            webView.staticTexts["Ahoi fixture page"].waitForExistence(timeout: stateTimeout)
        )

        dragPageUpKeepingFixtureActionsVisible(webView)
        assertScrolledChrome(in: app)
        let alertButton = webView.buttons["Show JavaScript alert"]
        XCTAssertTrue(waitForHittable(alertButton, timeout: stateTimeout))
        alertButton.tap()

        let alert = app.alerts.firstMatch
        XCTAssertTrue(alert.waitForExistence(timeout: stateTimeout))
        let accept = alert.buttons["browser.dialog.accept"].firstMatch
        XCTAssertTrue(waitForHittable(accept, timeout: stateTimeout))
        accept.tap()
        XCTAssertTrue(alert.waitForNonExistence(timeout: stateTimeout))
        XCTAssertTrue(reload.waitForExistence(timeout: stateTimeout),
                      "A JavaScript dialog must leave the full Harbor Deck open.")

        dragPageUpKeepingFixtureActionsVisible(webView)
        assertScrolledChrome(in: app)
        let fileInput = webView.buttons["Choose a fixture file"]
        XCTAssertTrue(waitForHittable(fileInput, timeout: stateTimeout))
        fileInput.tap()

        let fileInputCancel = app.buttons["browser.file_input.cancel"].firstMatch
        XCTAssertTrue(waitForHittable(fileInputCancel, timeout: stateTimeout))
        fileInputCancel.tap()
        XCTAssertTrue(reload.waitForExistence(timeout: stateTimeout),
                      "A file-input request must leave the full Harbor Deck open.")
        // With the full deck over a loaded page `isHittable` is a false
        // signal for the address (79828c0); prove input instead.
        assertBrowserAcceptsAddressInput(in: app)
    }

    @MainActor
    func assertScrolledChrome(
        in app: XCUIApplication, settled: Bool = false,
        file: StaticString = #filePath, line: UInt = #line
    ) {
        let reload = app.buttons["browser.reload-stop"]
        if app.buttons["browser.ipad.toolbar.sidebar"].exists {
            XCTAssertTrue(reload.exists, file: file, line: line)
            XCTAssertLessThan(reload.frame.midY, app.frame.midY, file: file, line: line)
            for id in ["browser.back", "browser.forward", "browser.address", "browser.reload-stop",
                       "browser.tabs", "browser.more"] {
                let match = app.buttons.matching(identifier: id)
                XCTAssertEqual(match.count, 1, file: file, line: line)
                XCTAssertLessThan(match.firstMatch.frame.midY, app.frame.midY, file: file, line: line)
            }
        } else {
            if !settled {
                XCTAssertTrue(reload.waitForNonExistence(timeout: stateTimeout), file: file, line: line)
            }
            assertCompactHarborDeckSemantics(app, file: file, line: line)
        }
    }

    @MainActor
    private func assertCompactHarborDeckSemantics(
        _ app: XCUIApplication,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        XCTAssertEqual(
            app.descendants(matching: .any)
                .matching(identifier: "browser.harbor-deck.workspace").count,
            0,
            "Compact chrome must remove the workspace rail from accessibility.",
            file: file,
            line: line
        )
        XCTAssertEqual(
            app.buttons.matching(identifier: "browser.forward").count,
            0,
            "Compact chrome must not project its hidden forward control.",
            file: file,
            line: line
        )
        XCTAssertEqual(
            app.buttons.matching(identifier: "browser.reload-stop").count,
            0,
            "Compact chrome must not project its hidden reload control.",
            file: file,
            line: line
        )
        for identifier in ["browser.back", "browser.address", "browser.tabs", "browser.more"] {
            XCTAssertEqual(
                app.buttons.matching(identifier: identifier).count,
                1,
                "Compact chrome must retain one stable \(identifier) control.",
                file: file,
                line: line
            )
        }
    }

    /// True once two consecutive samples 0.3 s apart report the same frame,
    /// i.e. scrolling and deck animation have come to rest.
    @MainActor
    func waitForStableFrame(of element: XCUIElement, timeout: TimeInterval) -> Bool {
        var previous = element.frame
        return waitUntil(timeout: timeout) {
            RunLoop.current.run(until: Date().addingTimeInterval(0.3))
            let current = element.frame
            defer { previous = current }
            return current == previous && !current.isEmpty
        }
    }
}
