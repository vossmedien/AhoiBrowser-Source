import Foundation
import XCTest

/// System-integration journeys (#69, #76) on a fresh simulator: Safari's
/// share sheet, a locked private session, the favorites widget on the home
/// screen, the "Search in Ahoi" shortcut and Spotlight. They drive Safari,
/// SpringBoard and Shortcuts, so they run only on explicit opt-in
/// (`TEST_RUNNER_AHOI_SYSTEM_INTEGRATION_E2E=1`), in German or English.
extension AhoiMobileUITests {
    private static let systemSeed = ["-AhoiUITestSystemSeed"]
    private static let favoriteURL = "https://example.org/?ahoi-favorite"
    private static let bookmarkURL = "https://example.com/?ahoi-bookmark"

    private func requireSystemJourneyOptIn() throws {
        guard ProcessInfo.processInfo.environment["AHOI_SYSTEM_INTEGRATION_E2E"] == "1" else {
            throw XCTSkip("Explicitly opt in to the system-integration journeys.")
        }
    }

    // MARK: #76 Share extension

    @MainActor
    func testSafariShareSheetHandsTheLinkToAhoiAsANewNormalTab() throws {
        try requireSystemJourneyOptIn()
        let app = launchSystemSeededApp()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        let tabsBefore = tabCount(in: app)
        settleAndBackground(app)

        let shared = "https://example.com/?ahoi-share=\(UUID().uuidString.prefix(8).lowercased())"
        shareFromSafari(shared, screenshotPrefix: "share")

        app.activate()
        let address = app.buttons["browser.address"]
        XCTAssertTrue(waitForValue(shared, of: address, timeout: 10), "the shared link opens as the selected tab")
        if let tabsBefore {
            XCTAssertEqual(tabCount(in: app), tabsBefore + 1, "exactly one new tab")
        }
        attachScreen("share-4-new-tab-in-ahoi")
    }

    @MainActor
    func testSharedLinkOpensANormalTabWhileThePrivateSessionIsLocked() throws {
        try requireSystemJourneyOptIn()
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments([])
        app.terminate()
        app.launch()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        openSettings(in: app)
        let toggle = app.switches["settings.private.lock"]
        revealSyncToggle(toggle, in: app)
        if (toggle.value as? String) != "1" {
            toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        }
        let enabled = XCTNSPredicateExpectation(predicate: NSPredicate(format: "value == %@", "1"), object: toggle)
        guard XCTWaiter.wait(for: [enabled], timeout: 4) == .completed else {
            attachScreenshot(named: "private-share-device-auth-unavailable", of: app)
            XCTFail("Device authentication must be enrolled on the simulator for the private lock.")
            return
        }
        app.buttons["settings.done"].tap()

        app.terminate()
        app.launchArguments = Self.journeyLaunchArguments(Self.systemSeed + ["-AhoiUITestSystemSeedPrivate"])
        app.launch()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 8))
        XCUIDevice.shared.press(.home)
        app.activate()
        let unlock = app.buttons["browser.private.lock.unlock"]
        XCTAssertTrue(unlock.waitForExistence(timeout: 8), "the private session is locked")
        attachScreen("private-1-locked-before-share")
        XCUIDevice.shared.press(.home)

        let shared = "https://example.com/?ahoi-private-share=\(UUID().uuidString.prefix(8).lowercased())"
        shareFromSafari(shared, screenshotPrefix: "private-share")

        app.activate()
        let address = app.buttons["browser.address"]
        XCTAssertTrue(waitForValue(shared, of: address, timeout: 10), "a normal tab shows the shared link")
        XCTAssertFalse(app.buttons["browser.address.private"].exists, "no private control is exposed")
        XCTAssertFalse(app.webViews.staticTexts["Ahoi Geheimtipp"].exists, "the private page stays hidden")
        attachScreen("private-2-normal-tab-after-share")
    }

    // MARK: #69 K1 widget

    @MainActor
    func testFavoritesWidgetOnTheHomeScreenOpensTheFavorite() throws {
        try requireSystemJourneyOptIn()
        let app = launchSystemSeededApp()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        settleAndBackground(app)
        let springboard = Self.springboard
        XCUIDevice.shared.press(.home)

        springboard.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.62)).press(forDuration: 1.6)
        let edit = firstExisting(springboard.buttons, labels: ["Edit", "Bearbeiten"], timeout: 4)
        edit?.tap()
        guard let add = firstExisting(springboard.buttons, labels: ["Add Widget", "Widget hinzufügen"], timeout: 6)
        else { return failWithTree(springboard, "widget-add-menu-missing") }
        add.tap()
        let search = springboard.searchFields.firstMatch
        if search.waitForExistence(timeout: 6) {
            search.tap()
            search.typeText("Ahoi")
        }
        let gallery = springboard.cells.matching(NSPredicate(format: "label BEGINSWITH 'Ahoi'")).firstMatch
        guard gallery.waitForExistence(timeout: 8) else { return failWithTree(springboard, "widget-gallery-missing") }
        gallery.tap()
        attachScreen("widget-1-gallery")
        // The gallery's button label starts with a glyph (" Widget hinzufügen").
        let addWidget = springboard.buttons.matching(NSPredicate(
            format: "label ENDSWITH 'Add Widget' OR label ENDSWITH 'Widget hinzufügen'"
        )).firstMatch
        guard addWidget.waitForExistence(timeout: 8) else { return failWithTree(springboard, "widget-add-button-missing") }
        addWidget.tap()
        firstExisting(springboard.buttons, labels: ["Done", "Fertig"], timeout: 4)?.tap()

        let widget = springboard.descendants(matching: .any)
            .matching(NSPredicate(format: "label CONTAINS 'Ahoi Leuchtturm'")).firstMatch
        guard widget.waitForExistence(timeout: 15) else { return failWithTree(springboard, "widget-favorite-missing") }
        attachScreen("widget-2-home-screen")
        widget.tap()
        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 10))
        XCTAssertTrue(
            waitForValue(Self.favoriteURL, of: app.buttons["browser.address"], timeout: 10),
            "the widget opens the favorite"
        )
        attachScreen("widget-3-favorite-open")
    }

    // MARK: #69 K2 shortcut

    @MainActor
    func testSearchInAhoiShortcutOpensTheSearchInANormalTab() throws {
        try requireSystemJourneyOptIn()
        let app = launchSystemSeededApp()
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 8))
        settleAndBackground(app)

        let shortcuts = XCUIApplication(bundleIdentifier: "com.apple.shortcuts")
        shortcuts.launch()
        firstExisting(shortcuts.buttons, labels: ["Continue", "Fortfahren", "Weiter"], timeout: 3)?.tap()
        let tile = shortcuts.descendants(matching: .any)
            .matching(NSPredicate(format: "label == 'Search in Ahoi' OR label == 'In Ahoi suchen'")).firstMatch
        if !tile.waitForExistence(timeout: 4) {
            let allShortcuts = shortcuts.navigationBars.matching(NSPredicate(
                format: "identifier IN %@", ["All Shortcuts", "Alle Kurzbefehle"]
            )).firstMatch
            if allShortcuts.waitForExistence(timeout: 3) { allShortcuts.buttons["BackButton"].tap() }
            let appEntry = shortcuts.descendants(matching: .any)
                .matching(NSPredicate(format: "label == 'Ahoi' OR label BEGINSWITH 'AhoiBrowser'")).firstMatch
            for _ in 0..<4 where !appEntry.exists || !appEntry.isHittable {
                shortcuts.swipeUp()
            }
            if appEntry.waitForExistence(timeout: 4) { appEntry.tap() }
        }
        guard tile.waitForExistence(timeout: 8) else { return failWithTree(shortcuts, "shortcut-tile-missing") }
        attachScreen("shortcut-1-app-shortcuts")
        let field = shortcuts.descendants(matching: .any).matching(
            NSPredicate(format: "elementType == %d OR elementType == %d",
                        XCUIElement.ElementType.textField.rawValue, XCUIElement.ElementType.textView.rawValue)
        ).firstMatch
        let prompt = Self.springboard.textFields.firstMatch
        // The tile's run button, not its label container; on a freshly erased
        // device the first tap can land while the page still settles.
        let run = tile.buttons.firstMatch.exists ? tile.buttons.firstMatch : tile
        var input: XCUIElement?
        for _ in 0..<2 where input == nil {
            run.tap()
            if field.waitForExistence(timeout: 6) { input = field } else if prompt.waitForExistence(timeout: 2) { input = prompt }
        }
        guard let input else { return failWithTree(shortcuts, "shortcut-prompt-missing") }
        input.typeText("Leuchtturm Kurzbefehl")
        attachScreen("shortcut-2-query")
        let done = firstExisting(shortcuts.buttons, labels: ["Done", "Fertig"], timeout: 2)
            ?? firstExisting(Self.springboard.buttons, labels: ["Done", "Fertig"], timeout: 2)
        if let done { done.tap() } else { input.typeText("\n") }

        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 12), "the shortcut opens Ahoi")
        let address = app.buttons["browser.address"]
        XCTAssertTrue(waitForValue(containing: "Kurzbefehl", of: address, timeout: 10), "the search result tab opens")
        XCTAssertFalse(app.buttons["browser.address.private"].exists)
        attachScreen("shortcut-3-search-tab")
    }

    // MARK: #69 K3 Spotlight

    @MainActor
    func testSpotlightFindsTheBookmarkAndNeverAPrivateTab() throws {
        try requireSystemJourneyOptIn()
        let app = launchSystemSeededApp(extra: ["-AhoiUITestSystemSeedPrivate"])
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 8))
        settleAndBackground(app)
        let springboard = Self.springboard
        XCUIDevice.shared.press(.home)

        let (spotlight, field) = openSpotlight(springboard)
        guard field.exists else { return failWithTree(spotlight, "spotlight-field-missing") }
        field.typeText("Kompass")
        let bookmark = spotlight.descendants(matching: .any)
            .matching(NSPredicate(format: "label CONTAINS 'Ahoi Kompass Lesezeichen'")).firstMatch
        guard bookmark.waitForExistence(timeout: 30) else { return failWithTree(spotlight, "spotlight-bookmark-missing") }
        attachScreen("spotlight-1-bookmark")

        clear(field)
        field.typeText("Hafenkante")
        let normalTab = spotlight.descendants(matching: .any)
            .matching(NSPredicate(format: "label CONTAINS 'Ahoi Hafenkante'")).firstMatch
        XCTAssertTrue(normalTab.waitForExistence(timeout: 20), "an open normal tab is indexed")

        clear(field)
        field.typeText("Geheimtipp")
        // An indexed tab shows its title ("Ahoi Hafenkante" above); Spotlight's
        // own rows echo only the typed query, so the private tab's full title
        // is the leak to look for. The tree is kept as evidence either way.
        let secret = spotlight.descendants(matching: .any)
            .matching(NSPredicate(
                format: "(label CONTAINS[c] 'Ahoi Geheimtipp' OR label CONTAINS[c] 'ahoibrowser.test/geheim') "
                    + "AND NOT (elementType == %d)",
                XCUIElement.ElementType.textField.rawValue
            )).firstMatch
        Thread.sleep(forTimeInterval: 6)
        attachScreen("spotlight-2-no-private-tab")
        let tree = XCTAttachment(string: spotlight.debugDescription)
        tree.name = "spotlight-2-no-private-tab-tree"
        tree.lifetime = .keepAlways
        add(tree)
        if secret.exists { return failWithTree(spotlight, "spotlight-private-tab-indexed") }

        clear(field)
        field.typeText("Kompass")
        XCTAssertTrue(bookmark.waitForExistence(timeout: 20))
        bookmark.tap()
        XCTAssertTrue(app.wait(for: .runningForeground, timeout: 10))
        XCTAssertTrue(
            waitForValue(Self.bookmarkURL, of: app.buttons["browser.address"], timeout: 10),
            "the Spotlight result opens the bookmark in a normal tab"
        )
        attachScreen("spotlight-3-bookmark-open")
    }

    // MARK: Helpers

    private static var springboard: XCUIApplication {
        XCUIApplication(bundleIdentifier: "com.apple.springboard")
    }

    @MainActor
    private func launchSystemSeededApp(extra: [String] = []) -> XCUIApplication {
        let app = XCUIApplication()
        app.launchArguments = Self.journeyLaunchArguments(Self.systemSeed + extra)
        app.terminate()
        app.launch()
        return app
    }

    /// Lets the debounced publisher write the excerpt and Spotlight index,
    /// then backgrounds the app, which publishes again without delay.
    @MainActor
    private func settleAndBackground(_ app: XCUIApplication) {
        Thread.sleep(forTimeInterval: 3)
        XCUIDevice.shared.press(.home)
        Thread.sleep(forTimeInterval: 3)
    }

    @MainActor
    private func shareFromSafari(_ link: String, screenshotPrefix: String) {
        let safari = XCUIApplication(bundleIdentifier: "com.apple.mobilesafari")
        safari.open(URL(string: link)!)
        XCTAssertTrue(safari.wait(for: .runningForeground, timeout: 10))
        firstExisting(safari.buttons, labels: ["Continue", "Fortfahren", "Weiter"], timeout: 2)?.tap()
        Thread.sleep(forTimeInterval: 2)
        guard openShareSheet(in: safari) else { return failWithTree(safari, "\(screenshotPrefix)-share-button-missing") }
        let ahoi = safari.cells.matching(NSPredicate(
            format: "identifier == 'shareCell' AND (label == 'Ahoi' OR label == 'AhoiBrowser')"
        )).firstMatch
        guard ahoi.waitForExistence(timeout: 8) else { return failWithTree(safari, "\(screenshotPrefix)-ahoi-missing") }
        attachScreen("\(screenshotPrefix)-1-share-sheet")
        ahoi.tap()
        let handOver = element("share.handover", in: [safari, Self.springboard], timeout: 10)
        guard let handOver else { return failWithTree(safari, "\(screenshotPrefix)-extension-missing") }
        attachScreen("\(screenshotPrefix)-2-extension")
        handOver.tap()
        guard let done = element("share.done", in: [safari, Self.springboard], timeout: 8) else {
            return failWithTree(safari, "\(screenshotPrefix)-confirmation-missing")
        }
        attachScreen("\(screenshotPrefix)-3-handed-over")
        done.tap()
        Thread.sleep(forTimeInterval: 1)
    }

    @MainActor
    private func openShareSheet(in safari: XCUIApplication) -> Bool {
        let share = NSPredicate(format: "identifier == 'ShareButton' OR label == 'Share' OR label == 'Teilen'")
        let direct = safari.buttons.matching(share).firstMatch
        if direct.waitForExistence(timeout: 4), direct.isHittable {
            direct.tap()
            return true
        }
        let more = safari.buttons.matching(NSPredicate(
            format: "identifier CONTAINS 'More' OR identifier CONTAINS 'PageMenu' OR label == 'More' OR label == 'Mehr'"
        )).firstMatch
        guard more.waitForExistence(timeout: 4) else { return false }
        more.tap()
        let item = safari.descendants(matching: .any).matching(share).firstMatch
        guard item.waitForExistence(timeout: 4) else { return false }
        item.tap()
        return true
    }

    /// Spotlight's field and results live in its own process
    /// (`com.apple.Spotlight`); older systems keep them in SpringBoard.
    @MainActor
    private func openSpotlight(_ springboard: XCUIApplication) -> (XCUIApplication, XCUIElement) {
        let pill = springboard.descendants(matching: .any).matching(NSPredicate(
            format: "identifier == 'spotlight-pill' OR (elementType == %d AND (label == 'Search' OR label == 'Suchen'))",
            XCUIElement.ElementType.button.rawValue
        )).firstMatch
        if pill.waitForExistence(timeout: 3), pill.isHittable {
            pill.tap()
        } else {
            springboard.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.35))
                .press(forDuration: 0.05, thenDragTo: springboard.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.7)))
        }
        let spotlight = XCUIApplication(bundleIdentifier: "com.apple.Spotlight")
        let deadline = Date().addingTimeInterval(8)
        repeat {
            for app in [spotlight, springboard] {
                let field = app.textFields["SpotlightSearchField"].exists
                    ? app.textFields["SpotlightSearchField"] : app.searchFields.firstMatch
                if field.exists { return (app, field) }
            }
            Thread.sleep(forTimeInterval: 0.3)
        } while Date() < deadline
        return (spotlight, spotlight.searchFields.firstMatch)
    }

    @MainActor
    private func clear(_ field: XCUIElement) {
        // Spotlight's field also holds a dictation button; only "clear" empties it.
        let clearButton = field.buttons.matching(NSPredicate(
            format: "label IN %@", ["Clear text", "Text löschen"]
        )).firstMatch
        if clearButton.exists { clearButton.tap() } else {
            field.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: 30))
        }
    }

    @MainActor
    private func element(_ identifier: String, in apps: [XCUIApplication], timeout: TimeInterval) -> XCUIElement? {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            for app in apps {
                let candidate = app.descendants(matching: .any)[identifier]
                if candidate.exists { return candidate }
            }
            Thread.sleep(forTimeInterval: 0.3)
        } while Date() < deadline
        return nil
    }

    @MainActor
    @discardableResult
    private func firstExisting(_ query: XCUIElementQuery, labels: [String], timeout: TimeInterval) -> XCUIElement? {
        let match = query.matching(NSPredicate(format: "label IN %@", labels)).firstMatch
        return match.waitForExistence(timeout: timeout) ? match : nil
    }

    @MainActor
    private func waitForValue(_ expected: String, of element: XCUIElement, timeout: TimeInterval) -> Bool {
        let predicate = NSPredicate(format: "value == %@", expected)
        return XCTWaiter.wait(for: [XCTNSPredicateExpectation(predicate: predicate, object: element)], timeout: timeout)
            == .completed
    }

    @MainActor
    private func waitForValue(containing text: String, of element: XCUIElement, timeout: TimeInterval) -> Bool {
        let predicate = NSPredicate(format: "value CONTAINS %@", text)
        return XCTWaiter.wait(for: [XCTNSPredicateExpectation(predicate: predicate, object: element)], timeout: timeout)
            == .completed
    }

    @MainActor
    private func tabCount(in app: XCUIApplication) -> Int? {
        let label = app.buttons["browser.tabs"].label
        return label.split(whereSeparator: { !$0.isNumber }).compactMap { Int($0) }.first
    }

    @MainActor
    private func attachScreen(_ name: String) {
        let attachment = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    @MainActor
    private func failWithTree(_ app: XCUIApplication, _ name: String) {
        attachScreen(name)
        let tree = XCTAttachment(string: app.debugDescription)
        tree.name = "\(name)-tree"
        tree.lifetime = .keepAlways
        add(tree)
        XCTFail("System journey step failed: \(name)")
    }
}
