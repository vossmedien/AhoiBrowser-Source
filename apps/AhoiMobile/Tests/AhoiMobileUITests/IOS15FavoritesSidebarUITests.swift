import UIKit
import XCTest

/// IOS15-02/04: explicit Workspace favorites mounted in the regular-width
/// sidebar. Visible journey on iPad: two Workspace-specific scopes, explicit
/// Add/Open/reorder/Remove, independent favorite and bookmark visibility,
/// relaunch persistence and no normal favorites while private browsing.
/// Uses public `https://example.com/?…` pages with a per-run token.
final class IOS15FavoritesSidebarUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 10
    private let networkTimeout: TimeInterval = 20

    @MainActor
    func testSidebarFavoritesAreExplicitWorkspaceScopedAndSurviveRelaunch() throws {
        let device = XCUIDevice.shared
        device.orientation = .portrait
        defer { device.orientation = .portrait }
        let app = launchExactCandidate(arguments: [])
        try requireRegularWidth(app)
        let token = String(UUID().uuidString.lowercased().prefix(8))
        let first = "Fav Harbor \(token)-A", second = "Fav Harbor \(token)-B"
        defer {
            deleteWorkspaces(named: [first, second], in: app)
            app.terminate()
        }

        openLibrary(in: app)
        deleteWorkspaces(named: staleFixtureNames(in: app), in: app)
        openLibrary(in: app)
        createWorkspace(named: first, in: app)
        createWorkspace(named: second, in: app)
        closeLibrary(in: app)
        assertLibraryClosed(in: app, timeout: 4)
        selectSidebarWorkspace(first, in: app)

        let pageA = try XCTUnwrap(URL(string: "https://example.com/?ahoi-fav-a=\(token)"))
        let pageB = try XCTUnwrap(URL(string: "https://example.com/?ahoi-fav-b=\(token)"))
        openPage(pageA, in: app)
        saveSelectedPage(to: first, in: app)
        // A saved tab stays bound to its page; the second page needs its own tab.
        let newTab = app.buttons["browser.sidebar.new-tab"]
        XCTAssertTrue(waitForHittable(newTab, timeout: stateTimeout))
        newTab.tap()
        dismissNewTabPalette(in: app)
        openPage(pageB, in: app)
        saveSelectedPage(to: first, in: app)

        // Saved is not membership: two saved pages, zero favorites.
        let savedRows = app.descendants(matching: .any).matching(identifierPrefix: "browser.sidebar.saved-page.")
        XCTAssertTrue(waitUntil { savedRows.count == 2 }, "Both pages must be saved in \(first).")
        let options = app.buttons["browser.favorites.options"]
        XCTAssertTrue(options.waitForExistence(timeout: stateTimeout))
        let tiles = app.buttons.matching(identifierPrefix: "browser.favorites.node.")
        XCTAssertEqual(tiles.count, 0, "Saving a page must not make it a favorite.")
        attach(app, "favorites-empty-with-two-saved")

        addFavorite(in: app)
        XCTAssertTrue(waitUntil { tiles.count == 1 })
        addFavorite(in: app)
        XCTAssertTrue(waitUntil { tiles.count == 2 })
        let addButton = app.buttons["browser.favorites.add"]
        XCTAssertTrue(waitUntil { !addButton.isEnabled }, "Add stays adjacent but disabled when all pages are favorites.")
        let initialOrder = orderedTileIDs(in: app)
        XCTAssertEqual(initialOrder.count, 2)
        attach(app, "favorites-two-tiles")

        // Reorder through the tile's native context menu.
        app.buttons[initialOrder[0]].press(forDuration: 1.2)
        tapMenuItem(["Nach unten", "Move down"], in: app)
        XCTAssertTrue(waitUntil { self.orderedTileIDs(in: app) == initialOrder.reversed() },
                      "Move down must swap the two visible favorites.")
        attach(app, "favorites-reordered")

        // Open re-resolves the exact node and loads its URL. No third tab: a
        // Workspace tab is published as a page of that Workspace. Two tiles
        // must reach two different saved pages, and the first one again after.
        let reordered = orderedTileIDs(in: app)
        let openedID = reordered[0]
        let markers = ["ahoi-fav-a=\(token)", "ahoi-fav-b=\(token)"]
        // Waits for a saved page other than `previous`, so a tap that leaves
        // the current page in place can never count as an open.
        func openedMarker(_ tile: String, after previous: String?) -> String? {
            app.buttons[tile].tap()
            var marker: String?
            _ = waitUntil(timeout: networkTimeout) {
                let value = self.addressValue(in: app)
                marker = markers.first { value.contains($0) && $0 != previous }
                return marker != nil
            }
            return marker
        }
        let firstMarker = openedMarker(openedID, after: nil)
        XCTAssertNotNil(firstMarker, "Opening a favorite must show a saved page.")
        let secondMarker = openedMarker(reordered[1], after: firstMarker)
        XCTAssertNotNil(secondMarker, "Each favorite must open its own saved page.")
        XCTAssertEqual(openedMarker(openedID, after: secondMarker), firstMarker,
                       "Reopening the first favorite must reach its page again.")
        attach(app, "favorites-opened")

        // Independent visibility: bookmarks off keeps favorites, favorites off keeps header.
        setVisibility(["Lesezeichen anzeigen", "Show bookmarks"], in: app)
        XCTAssertTrue(waitUntil { savedRows.count == 0 }, "Hiding bookmarks hides the saved-page rows.")
        XCTAssertEqual(tiles.count, 2, "Bookmark visibility must not change favorites.")
        attach(app, "favorites-bookmarks-hidden")
        setVisibility(["Favoriten anzeigen", "Show favorites"], in: app)
        XCTAssertTrue(waitUntil { tiles.count == 0 })
        XCTAssertTrue(app.buttons["browser.favorites.options"].exists,
                      "The options menu remains to show favorites again.")
        attach(app, "favorites-and-bookmarks-hidden")

        // Relaunch: membership, order and both visibility values persist.
        relaunchExactCandidate(app)
        try requireRegularWidth(app)
        selectSidebarWorkspace(first, in: app)
        XCTAssertTrue(app.buttons["browser.favorites.options"].waitForExistence(timeout: stateTimeout))
        XCTAssertEqual(tiles.count, 0)
        XCTAssertEqual(savedRows.count, 0)
        attach(app, "favorites-hidden-after-relaunch")
        setVisibility(["Favoriten anzeigen", "Show favorites"], in: app)
        attach(app, "favorites-shown-after-relaunch")
        setVisibility(["Lesezeichen anzeigen", "Show bookmarks"], in: app)
        let restored = waitUntil { tiles.count == 2 && savedRows.count == 2 }
        if !restored {
            attach(app, "favorites-not-restored")
            add(XCTAttachment(string: app.debugDescription))
        }
        XCTAssertTrue(restored, "tiles=\(tiles.count) saved=\(savedRows.count) after showing both again.")
        XCTAssertEqual(orderedTileIDs(in: app), reordered, "Order must survive relaunch.")
        attach(app, "favorites-restored-after-relaunch")

        // A different Workspace has its own empty scope; returning keeps data.
        selectSidebarWorkspace(second, in: app)
        XCTAssertTrue(waitUntil { tiles.count == 0 && savedRows.count == 0 })
        XCTAssertTrue(app.buttons["browser.favorites.add"].waitForExistence(timeout: stateTimeout))
        XCTAssertFalse(app.buttons["browser.favorites.add"].isEnabled)
        attach(app, "favorites-second-workspace-empty")
        selectSidebarWorkspace(first, in: app)
        XCTAssertTrue(waitUntil { tiles.count == 2 })

        // Private browsing builds no normal favorites, bookmarks or controls.
        let normalTabCount = visibleTabCount(in: app)
        XCTAssertNotNil(normalTabCount)
        typeHardwareKeyCommand("n", modifierFlags: [.command, .shift], in: app)
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(waitUntil { !app.buttons["browser.favorites.options"].exists })
        XCTAssertEqual(tiles.count, 0)
        XCTAssertFalse(app.buttons["browser.favorites.add"].exists)
        XCTAssertEqual(savedRows.count, 0)
        attach(app, "favorites-private-absent")
        typeHardwareKeyCommand("w", modifierFlags: .command, in: app)
        let returned = app.buttons["browser.address"].waitForExistence(timeout: stateTimeout)
        if !returned {
            attach(app, "private-close-not-returned")
            add(XCTAttachment(string: app.debugDescription))
        }
        XCTAssertTrue(returned, "Closing the only private tab must return to normal browsing.")
        XCTAssertFalse(
            waitUntil(timeout: 3) { visibleTabCount(in: app) != normalTabCount },
            "Command-W must close only the private tab, not a normal one as well."
        )
        selectSidebarWorkspace(first, in: app)
        XCTAssertTrue(waitUntil { tiles.count == 2 }, "Returning to normal must not lose favorites.")

        // Remove changes membership only; the saved page stays.
        app.buttons[openedID].press(forDuration: 1.2)
        tapMenuItem(["Aus Favoriten entfernen", "Remove from favorites"], in: app)
        XCTAssertTrue(waitUntil { tiles.count == 1 })
        XCTAssertEqual(savedRows.count, 2, "Removing a favorite must not delete the saved page.")
        attach(app, "favorites-removed-one")
    }

    // MARK: - Helpers

    @MainActor
    private func requireRegularWidth(_ app: XCUIApplication) throws {
        guard UIDevice.current.userInterfaceIdiom == .pad else {
            throw XCTSkip("The sidebar favorites journey requires a regular-width iPad sidebar.")
        }
        XCTAssertTrue(app.buttons["browser.sidebar.command"].waitForExistence(timeout: stateTimeout),
                      "The iPad must show the regular-width sidebar.")
    }

    @MainActor
    private func element(_ identifier: String, in app: XCUIApplication) -> XCUIElement {
        app.descendants(matching: .any)[identifier]
    }

    @MainActor
    private func selectSidebarWorkspace(_ name: String, in app: XCUIApplication) {
        let row = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS %@",
            "browser.sidebar.workspace.", name
        )).firstMatch
        let target = row.waitForExistence(timeout: stateTimeout) ? row : app.staticTexts[name]
        XCTAssertTrue(target.waitForExistence(timeout: stateTimeout), "Sidebar must list \(name).")
        target.tap()
        let deck = element("browser.harbor-deck.workspace", in: app)
        XCTAssertTrue(waitUntil { !deck.exists || deck.label.contains(name) })
    }

    @MainActor
    private func addFavorite(in app: XCUIApplication) {
        let add = app.buttons["browser.favorites.add"]
        XCTAssertTrue(waitForHittable(add, timeout: stateTimeout))
        XCTAssertTrue(add.isEnabled, "An eligible saved page must be offered.")
        add.tap()
        let item = app.buttons.matching(identifierPrefix: "browser.favorites.add.").firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: stateTimeout), "The Add menu must list a saved page.")
        attach(app, "favorites-add-popover")
        item.tap()
        XCTAssertTrue(item.waitForNonExistence(timeout: stateTimeout))
    }

    @MainActor
    private func setVisibility(_ labels: [String], in app: XCUIApplication) {
        let options = app.buttons["browser.favorites.options"]
        XCTAssertTrue(waitForHittable(options, timeout: stateTimeout))
        options.tap()
        tapMenuItem(labels, in: app)
    }

    @MainActor
    private func tapMenuItem(_ labels: [String], in app: XCUIApplication) {
        let item = app.buttons.matching(NSPredicate(format: "label IN %@", labels)).firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: 4), "Menu must offer one of \(labels).")
        item.tap()
        XCTAssertTrue(item.waitForNonExistence(timeout: stateTimeout))
    }

    @MainActor
    private func orderedTileIDs(in app: XCUIApplication) -> [String] {
        app.buttons.matching(identifierPrefix: "browser.favorites.node.").allElementsBoundByIndex
            .filter(\.exists)
            .sorted { ($0.frame.minY, $0.frame.minX) < ($1.frame.minY, $1.frame.minX) }
            .map(\.identifier)
    }

    @MainActor
    private func addressValue(in app: XCUIApplication) -> String {
        app.buttons["browser.address"].value as? String ?? ""
    }

    @MainActor
    private func openPage(_ url: URL, in app: XCUIApplication) {
        let address = app.buttons["browser.address"]
        XCTAssertTrue(address.waitForExistence(timeout: stateTimeout))
        address.tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(waitForHittable(field, timeout: stateTimeout))
        clearAddressEditor(field, in: app)
        enterExactAddress(url.absoluteString, into: field, in: app)
        let go = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitForHittable(go, timeout: stateTimeout))
        go.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: stateTimeout))
        assertAddress(url, containsOrigin: "example.com", in: app)
        XCTAssertTrue(exampleDomainPage(in: app).waitForExistence(timeout: networkTimeout),
                      "The public example.com page must load.")
    }

    @MainActor
    private func saveSelectedPage(to workspace: String, in app: XCUIApplication) {
        let save = app.buttons["browser.actions.save-to-workspace"]
        let destination = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label == %@",
            "browser.actions.save-to-workspace.", workspace
        )).firstMatch
        XCTAssertTrue(openActions(revealing: save, in: app))
        XCTAssertTrue(waitForStableFrame(of: save))
        // One plain tap on the row's centre, the user's path: the Menu row
        // must hit-test its whole width (menuRowHitArea), no retry or press.
        save.tap()
        let opened = destination.waitForExistence(timeout: stateTimeout)
        if !opened { attach(app, "save-menu-not-opened") }
        XCTAssertTrue(opened, "The Save to Workspace menu must offer '\(workspace)' on a plain tap.")
        XCTAssertTrue(waitForStableFrame(of: destination))
        // The row must answer hit testing before the single tap. It does not
        // when this class is the first to type in a simulator boot session:
        // XCTest's first `typeText` turns off the software keyboard's
        // automatic minimization while the hardware keyboard stays attached,
        // UIKit's type select then requests a keyboard for the open menu, and
        // that keyboard covers the row (lldb at the open menu, diag-ipad-15,
        // 13 Nov 2026). The suite order is unaffected: after the Command-L of
        // IOS15AddressFocusUITests the keyboard stays minimized (diag-ipad-12).
        XCTAssertTrue(waitForHittable(destination, timeout: stateTimeout),
                      "'\(workspace)' must be hittable in the Save to Workspace menu; "
                          + "a software keyboard over it is XCTest's unminimized keyboard.")
        destination.tap()
        XCTAssertTrue(destination.waitForNonExistence(timeout: stateTimeout))
        closeActions(in: app)
    }

    @MainActor
    private func openActions(revealing element: XCUIElement, in app: XCUIApplication) -> Bool {
        for _ in 0..<4 {
            closeActions(in: app)
            let more = app.buttons["browser.more"]
            XCTAssertTrue(waitForHittable(more, timeout: stateTimeout))
            more.tap()
            XCTAssertTrue(app.buttons["browser.actions.done"].waitForExistence(timeout: stateTimeout))
            if element.waitForExistence(timeout: 2), element.isHittable { return true }
            let list = app.collectionViews["browser.actions.list"]
            guard list.waitForExistence(timeout: stateTimeout) else { continue }
            let frame = list.frame
            let origin = app.coordinate(withNormalizedOffset: .zero)
            for _ in 0..<6 {
                let x = frame.maxX - 8
                let start = origin.withOffset(CGVector(dx: x, dy: frame.minY + frame.height * 0.8))
                let end = origin.withOffset(CGVector(dx: x, dy: frame.minY + frame.height * 0.3))
                start.press(forDuration: 0.05, thenDragTo: end)
                if element.waitForExistence(timeout: 1), element.isHittable { return true }
            }
        }
        return false
    }

    @MainActor
    private func closeActions(in app: XCUIApplication) {
        let done = app.buttons["browser.actions.done"]
        guard done.waitForExistence(timeout: 1) else { return }
        if waitForHittable(done, timeout: stateTimeout) { done.tap() }
        XCTAssertTrue(done.waitForNonExistence(timeout: stateTimeout))
    }

    @MainActor
    private func waitForStableFrame(of element: XCUIElement) -> Bool {
        var previous = element.frame
        let deadline = Date().addingTimeInterval(stateTimeout)
        while Date() < deadline {
            RunLoop.current.run(until: Date().addingTimeInterval(0.3))
            let current = element.frame
            if current == previous, !current.isEmpty { return true }
            previous = current
        }
        return false
    }

    @MainActor
    private func openLibrary(in app: XCUIApplication) {
        if element("browser.library.root", in: app).exists { return }
        let more = app.buttons["browser.more"]
        XCTAssertTrue(more.waitForExistence(timeout: 5))
        more.tap()
        let workspaces = app.buttons["browser.actions.workspaces"]
        XCTAssertTrue(workspaces.waitForExistence(timeout: 3))
        workspaces.tap()
        XCTAssertTrue(element("browser.library.root", in: app).waitForExistence(timeout: 5))
    }

    @MainActor
    private func createWorkspace(named name: String, in app: XCUIApplication) {
        let manage = app.buttons["browser.library.manage"]
        XCTAssertTrue(manage.waitForExistence(timeout: 4))
        manage.tap()
        let create = app.buttons["browser.library.create.workspace"]
        XCTAssertTrue(create.waitForExistence(timeout: 3))
        create.tap()
        let identified = app.textFields["browser.library.create.name"]
        let fallback = app.alerts.firstMatch.textFields.firstMatch
        let field = identified.waitForExistence(timeout: 1) ? identified : fallback
        XCTAssertTrue(field.waitForExistence(timeout: 3))
        field.tap()
        field.typeText(name)
        let confirm = app.buttons["browser.library.create.confirm"].firstMatch
        XCTAssertTrue(confirm.waitForExistence(timeout: 3))
        confirm.tap()
        XCTAssertTrue(app.staticTexts[name].waitForExistence(timeout: 5))
    }

    @MainActor
    private func deleteWorkspaces(named names: [String], in app: XCUIApplication) {
        if app.state != .runningForeground { app.activate() }
        let privateAddress = app.buttons["browser.address.private"]
        if privateAddress.exists { typeHardwareKeyCommand("w", modifierFlags: .command, in: app) }
        openLibrary(in: app)
        for name in names {
            // Prefer the library's own row over the sidebar label behind the sheet.
            let scoped = element("browser.library.root", in: app).staticTexts[name]
            let workspace = scoped.waitForExistence(timeout: 3) ? scoped : app.staticTexts[name]
            guard workspace.waitForExistence(timeout: 1) else { continue }
            workspace.press(forDuration: 1.1)
            let delete = app.buttons.matching(identifierPrefix: "browser.library.workspace.delete.").firstMatch
            guard delete.waitForExistence(timeout: 3) else { continue }
            delete.tap()
            let confirm = app.sheets.firstMatch
                .buttons["browser.library.workspace.delete.confirm"].firstMatch
            guard confirm.waitForExistence(timeout: 3) else { continue }
            confirm.tap()
            XCTAssertTrue(workspace.waitForNonExistence(timeout: 5),
                          "The favorites journey must remove its own \(name) fixture.")
        }
        closeLibrary(in: app)
    }

    /// Earlier interrupted runs of this journey may leave their own fixtures.
    @MainActor
    private func staleFixtureNames(in app: XCUIApplication) -> [String] {
        let rows = element("browser.library.root", in: app).staticTexts.matching(NSPredicate(format: "label BEGINSWITH %@", "Fav Harbor "))
        return Array(Set(rows.allElementsBoundByIndex.map(\.label)))
    }

    /// The regular-width library toolbar can move Done into its overflow menu.
    @MainActor
    private func closeLibrary(in app: XCUIApplication) {
        guard element("browser.library.root", in: app).exists else { return }
        let done = app.buttons["browser.library.done"]
        if !done.exists {
            let overflow = app.buttons["OverflowBarButtonItem"].firstMatch
            if overflow.waitForExistence(timeout: 2) { overflow.tap() }
        }
        let item = done.exists ? done
            : app.buttons.matching(NSPredicate(format: "label IN %@", ["Fertig", "Done"])).firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: 3), "Library must offer Done.")
        item.tap()
    }

    @MainActor
    private func waitUntil(timeout: TimeInterval? = nil, _ condition: () -> Bool) -> Bool {
        let deadline = Date().addingTimeInterval(timeout ?? stateTimeout)
        repeat {
            if condition() { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        } while Date() < deadline
        return condition()
    }

    @MainActor
    private func attach(_ app: XCUIApplication, _ name: String) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}

private extension XCUIElementQuery {
    func matching(identifierPrefix prefix: String) -> XCUIElementQuery {
        matching(NSPredicate(format: "identifier BEGINSWITH %@", prefix))
    }
}
