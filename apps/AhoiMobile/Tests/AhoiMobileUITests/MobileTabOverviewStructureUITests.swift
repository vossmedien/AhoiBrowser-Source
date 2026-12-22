import UIKit
import XCTest

/// V5 iOS parity in the tab overview (#34, #35, #78 K6) through the real UI.
/// Workspace structure comes from the DEBUG seed `-AhoiUITestStructureSeed`
/// (a Workspace with the 12 h archive rule, one temporary page and a split of
/// two pages, as the Mac would sync them); no real profile or sync zone.
final class MobileTabOverviewStructureUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 10
    /// The seeded title of the archived page and the title of the page it loads.
    private static let archiveTabTitles = ["Archivtest", "Example Domain"]
    private static let tabEntryPattern = "browser\\.tab-(card|row)\\..*"
    private static var tabEntry: NSPredicate { NSPredicate(format: "identifier MATCHES %@", tabEntryPattern) }

    @MainActor
    func testVerticalTabsFilterSwitchAndCreate() throws {
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture", "-AhoiUITestNormalTabCount", "4", "-AhoiUITestPrivateTabCount", "1"
        ])
        defer { app.terminate() }
        func tap(_ id: String) {
            let item = app.buttons[id]
            XCTAssertTrue(waitForHittable(item, timeout: stateTimeout), id)
            item.tap()
        }
        let rows = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.tab-row.'"))
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 10))
        attach(app, "browser")
        openOverview(in: app)
        XCTAssertTrue(waitUntil { rows.count == 4 })
        attach(app, "vertical-tabs")
        tap("browser.tabs.search")
        let field = app.textFields["browser.tabs.search.field"]
        XCTAssertTrue(field.waitForExistence(timeout: stateTimeout))
        field.tap()
        field.typeText("scale-")
        XCTAssertTrue(waitUntil { rows.count == 3 })
        attach(app, "filtered-tabs")
        tap("browser.tabs.search.cancel")
        XCTAssertTrue(waitUntil { rows.count == 4 })
        let mode = app.segmentedControls["browser.tabs.mode"]
        XCTAssertTrue(mode.waitForExistence(timeout: stateTimeout))
        mode.buttons.element(boundBy: 1).tap()
        XCTAssertTrue(waitUntil { rows.count == 1 })
        XCTAssertFalse(app.buttons["browser.tabs.history"].exists)
        XCTAssertFalse(app.buttons["browser.tabs.library"].exists)
        XCTAssertFalse(app.textFields["browser.tabs.search.field"].exists)
        attach(app, "private-list")
        mode.buttons.element(boundBy: 0).tap()
        XCTAssertTrue(waitUntil { rows.count == 4 })
        tap("browser.tabs.layout")
        XCTAssertTrue(app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.tab-card.'"))
            .firstMatch.waitForExistence(timeout: stateTimeout))
        tap("browser.tabs.layout")
        XCTAssertTrue(waitUntil { rows.count == 4 })
        rows.element(boundBy: 1).tap()
        XCTAssertTrue(app.webViews.staticTexts["Scale tab"].firstMatch.waitForExistence(timeout: stateTimeout))
        openOverview(in: app)
        tap("browser.tabs.new")
        XCTAssertTrue(app.textFields["browser.address.field"].waitForExistence(timeout: stateTimeout))
        attach(app, "address")
        tap("browser.address.cancel")
        XCTAssertTrue(app.webViews.staticTexts["Scale tab"].firstMatch.waitForExistence(timeout: stateTimeout))
        attach(app, "cancel-preserves-tab")
        openOverview(in: app)
        XCTAssertTrue(waitUntil { rows.count == 4 }, "Cancelling the draft must not create an empty tab.")
        tap("browser.tabs.library")
        XCTAssertTrue(app.descendants(matching: .any)["browser.library.root"].waitForExistence(timeout: stateTimeout))
        attach(app, "library")
        tap("browser.library.history")
        XCTAssertTrue(app.buttons["browser.history.done"].waitForExistence(timeout: stateTimeout))
        attach(app, "history")
    }

    /// #35: an unused temporary tab moves into the archive by its Workspace's
    /// rule (shortened to 4 s for the test) and "Restore" brings it back.
    @MainActor
    func testUnusedTemporaryTabMovesToArchiveAndRestores() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture", "-AhoiUITestStructureSeed", "-AhoiUITestArchiveAgeSeconds", "4",
        ])
        openOverview(in: app)
        let restore = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@", "browser.archive.restore.")).firstMatch
        // The foreground pass runs every 2 s with the 4 s test age.
        // The archive lies below the cards; the list builds it lazily.
        XCTAssertTrue(scrollUntilExists(restore, in: app, timeout: 20), "The unused temporary tab is archived.")
        XCTAssertTrue(revealInList(restore, in: app), "The archive lists the unused temporary tab.")
        // A card shows the title and host; a loaded page replaces the seeded title.
        XCTAssertEqual(tabRows(containingAny: Self.archiveTabTitles, in: app).count, 0,
                       "An archived tab leaves the open tabs.")
        XCTAssertGreaterThan(tabRows(containing: "Split links", in: app).count, 0,
                             "A split member stays open; the rule never archives a live split.")
        attach(app, "archive-list")

        restore.tap()
        XCTAssertTrue(waitUntil { !app.descendants(matching: .any)["browser.tabs.mode"].exists },
                      "Restore opens the tab and closes the overview.")
        attach(app, "archive-restored-page")
        openOverview(in: app)
        let restored = tabRows(containingAny: Self.archiveTabTitles, in: app).firstMatch
        XCTAssertTrue(revealInList(restored, in: app), "The restored tab is open again.")
        XCTAssertFalse(app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@", "browser.archive.restore.")).firstMatch.exists,
                       "The restored entry leaves the archive list.")
        attach(app, "archive-restored-overview")
    }

    /// #78 K6: "Close All" asks first, closes the temporary tabs and offers
    /// "Reopen N tabs", which brings them back.
    @MainActor
    func testCloseAllAsksClosesTemporaryTabsAndReopens() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestNormalTabCount", "3"])
        openOverview(in: app)
        let rows = app.buttons.matching(Self.tabEntry)
        XCTAssertTrue(waitUntil { rows.count == 3 }, "Three fixture tabs: \(rows.count)")
        let closeAll = app.buttons["browser.tabs.close-all"]
        XCTAssertTrue(waitForHittable(closeAll, timeout: stateTimeout))
        attach(app, "close-all-bar")
        closeAll.tap()
        // A confirmation dialog is a popover on the iPad; its buttons do not
        // carry SwiftUI identifiers there, so the label identifies it as well.
        let confirm = app.buttons.matching(NSPredicate(
            format: "identifier == %@ OR label IN %@",
            "browser.tabs.close-all.confirm", ["3 Tabs schließen", "Close 3 tabs"])).firstMatch
        XCTAssertTrue(waitForHittable(confirm, timeout: stateTimeout), "Close All asks first.")
        attach(app, "close-all-confirmation")
        confirm.tap()
        // The iPad's sidebar offers it too; take the overview's own row.
        let reopen = UIDevice.current.userInterfaceIdiom == .pad
            ? app.descendants(matching: .any)["browser.tabs.list"]
                .buttons.matching(identifier: "browser.sitegroup.reopen").firstMatch
            : app.buttons["browser.sitegroup.reopen"]
        let ready = waitForHittable(reopen, timeout: stateTimeout)
        if !ready {
            attach(app, "missing-reopen")
            let tree = XCTAttachment(string: app.debugDescription)
            tree.name = "undo-hierarchy"
            tree.lifetime = .keepAlways
            add(tree)
        }
        XCTAssertTrue(ready, "Reopen is offered after Close All.")
        XCTAssertFalse(app.buttons["browser.tabs.undo-close"].exists,
                       "Close All offers one way back, not also the last single tab.")
        XCTAssertTrue(reopen.label.contains("3"), reopen.label)
        XCTAssertTrue(waitUntil { rows.count <= 1 }, "The temporary tabs are closed: \(rows.count)")
        attach(app, "close-all-done")
        reopen.tap()
        openOverview(in: app)
        XCTAssertTrue(waitUntil { rows.count >= 3 }, "Reopen brings the three tabs back: \(rows.count)")
        // The footer counts the open tabs: the three reopened ones and the
        // blank tab Close All left, which lies in its own section below the fold.
        let expectedTabs = 4
        let footer = app.descendants(matching: .any)["browser.tabs.close-all-bar"].staticTexts.firstMatch
        XCTAssertTrue(footer.waitForExistence(timeout: stateTimeout), "The overview shows its footer.")
        let counted = waitUntil { footer.label.hasPrefix("\(expectedTabs) ") }
        if !counted {
            let record = XCTAttachment(string: "footer: \(footer.label)\n\(app.debugDescription)")
            record.name = "close-all-reopened-hierarchy"
            record.lifetime = .keepAlways
            add(record)
        }
        XCTAssertTrue(counted, "The footer counts \(expectedTabs) open tabs: \(footer.label)")
        attach(app, "close-all-reopened")
    }

    /// #78 K6: muting a tab mutes its page's media, shows the muted speaker in
    /// the row, and the speaker turns the sound back on. A video the page
    /// muted itself stays muted.
    @MainActor
    func testMuteSilencesThePageAndTheRowIndicatorTurnsSoundOn() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestMediaFixture"])
        let state = mediaState(in: app)
        XCTAssertTrue(waitUntil { state.label.contains("media-state: sound") }, state.label)
        // #64 K5 record: what this WebPage offers the page for Picture in Picture.
        let pip = app.webViews.descendants(matching: .any).matching(NSPredicate(
            format: "label BEGINSWITH %@", "pip-state:")).firstMatch
        if pip.waitForExistence(timeout: 3) {
            let record = XCTAttachment(string: pip.label)
            record.name = "pip-state"
            record.lifetime = .keepAlways
            add(record)
        }
        openOverview(in: app)
        let row = app.buttons.matching(Self.tabEntry).firstMatch
        XCTAssertTrue(waitForHittable(row, timeout: stateTimeout))
        let tabID = row.identifier.replacingOccurrences(
            of: "browser.tab-(card|row).", with: "", options: .regularExpression)
        row.press(forDuration: 1.2)
        let mute = app.buttons.matching(NSPredicate(
            format: "identifier == %@ OR label == %@ OR label == %@",
            "browser.tab-mute-toggle.\(tabID)", "Mute", "Stummschalten")).firstMatch
        XCTAssertTrue(waitForHittable(mute, timeout: stateTimeout), "The row menu offers Mute.")
        attach(app, "mute-menu")
        mute.tap()
        let indicator = app.buttons["browser.tab-mute.\(tabID)"]
        XCTAssertTrue(waitForHittable(indicator, timeout: stateTimeout), "A muted tab shows the muted speaker.")
        attach(app, "mute-row-indicator")
        closeOverview(in: app)
        XCTAssertTrue(waitUntil { state.label.contains("media-state: muted / own muted") }, state.label)
        attach(app, "mute-page-muted")

        openOverview(in: app)
        XCTAssertTrue(waitForHittable(indicator, timeout: stateTimeout))
        indicator.tap()
        XCTAssertTrue(waitUntil { !indicator.exists }, "The speaker turns the sound back on.")
        closeOverview(in: app)
        XCTAssertTrue(waitUntil { state.label.contains("media-state: sound / own muted") },
                      "Sound is back; the page's own muted video stays muted: \(state.label)")
        attach(app, "mute-page-sound")
    }

    /// #34: on the iPad a split synced from the Mac shows its pages side by
    /// side with the Mac's division; tapping a pane selects it, "Dissolve
    /// Split" removes it. On the iPhone the members stay tabs with a badge.
    @MainActor
    func testSyncedSplitShowsSideBySideOnIPadAndDissolves() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestStructureSeed"])
        openOverview(in: app)
        let left = tabRows(containing: "Split links", in: app).firstMatch
        XCTAssertTrue(revealInList(left, in: app))
        attach(app, "split-overview")
        left.tap()
        let split = app.descendants(matching: .any)["browser.split"]
        guard UIDevice.current.userInterfaceIdiom == .pad else {
            XCTAssertFalse(split.waitForExistence(timeout: 3), "The iPhone keeps split members as tabs.")
            let first = app.buttons["browser.split.member.1"]
            let second = app.buttons["browser.split.member.2"]
            XCTAssertTrue(first.waitForExistence(timeout: stateTimeout) && second.exists,
                          "Both split members remain directly switchable on iPhone.")
            second.tap()
            XCTAssertTrue(waitUntil {
                second.isSelected && !first.isSelected
            }, "Tapping an iPhone split member switches without creating a split surface.")
            attach(app, "split-iphone-member-tab")
            return
        }
        XCTAssertTrue(split.waitForExistence(timeout: stateTimeout), "The iPad shows the split.")
        let first = app.descendants(matching: .any)["browser.split.pane.0"]
        let second = app.descendants(matching: .any)["browser.split.pane.1"]
        XCTAssertTrue(first.waitForExistence(timeout: stateTimeout) && second.exists)
        XCTAssertLessThan(first.frame.maxX, second.frame.minX + 1, "Side by side, left to right.")
        XCTAssertEqual(first.frame.width, second.frame.width, accuracy: 4, "The Mac's 50:50 division.")
        sleep(3)
        attach(app, "split-ipad-side-by-side")

        second.tap()
        XCTAssertTrue(waitUntil { second.value as? String == "Selected" || second.value as? String == "Ausgewählt" },
                      "Tapping a pane selects it: \(String(describing: second.value))")
        attach(app, "split-ipad-second-focused")

        let dissolve = app.buttons["browser.split.dissolve"]
        XCTAssertTrue(waitForHittable(dissolve, timeout: stateTimeout))
        dissolve.tap()
        XCTAssertTrue(waitUntil { !split.exists }, "Dissolve removes the split view.")
        attach(app, "split-ipad-dissolved")
    }

    /// #117 K7: "Collapse all folders" in the iPad sidebar closes every
    /// folder of the Workspace, nested ones included, and hides their pages;
    /// the loose page and the open tabs stay. A folder opens again on tap.
    /// Seed `-AhoiUITestFolderSeed`: Workspace "Ordner 117" with two folders,
    /// one nested folder and a loose page, whose tab is selected.
    @MainActor
    func testCollapseAllFoldersClosesEveryFolderAndKeepsTabs() throws {
        let pad = UIDevice.current.userInterfaceIdiom == .pad
        XCUIDevice.shared.orientation = pad ? .landscapeLeft : .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestFolderSeed"])
        defer { app.terminate(); XCUIDevice.shared.orientation = .portrait }
        if !pad { openOverview(in: app) }
        let ids = (
            north: "5eed0117-0000-4000-8000-000000000011",
            inner: "5eed0117-0000-4000-8000-000000000012",
            south: "5eed0117-0000-4000-8000-000000000013"
        )
        let folders = [ids.north, ids.inner, ids.south].map {
            app.buttons["browser.sidebar.folder.\($0)"]
        }
        let folderPages = ["21", "22", "23"].map {
            app.buttons["browser.sidebar.saved-page.5eed0117-0000-4000-8000-0000000000\($0)"]
        }
        let loosePage = app.descendants(matching: .any)["browser.sidebar.saved-page.5eed0117-0000-4000-8000-000000000024"]
        XCTAssertTrue(folders[0].waitForExistence(timeout: stateTimeout),
                      "The sidebar lists the seeded Workspace's folders.")
        XCTAssertTrue(waitUntil { folders.allSatisfy(\.exists) && folderPages.allSatisfy(\.exists) },
                      "All folders start open with their pages.")
        attach(app, "k7-saved-position")
        let live = loosePage.descendants(matching: .button).matching(pad
            ? NSPredicate(format: "identifier BEGINSWITH 'browser.sidebar.local-tab.'") : Self.tabEntry)
        XCTAssertEqual(live.count, 1)
        let rowID = try XCTUnwrap(live.allElementsBoundByIndex.first?.identifier)
        XCTAssertEqual(app.buttons.matching(identifier: rowID).count, 1)
        if !pad {
            XCTAssertTrue(live.firstMatch.label.contains("ahoi-117-loose"))
            XCTAssertTrue(app.staticTexts["browser.sidebar.saved-root"].exists)
        }
        for hidden in [true, false] {
            app.buttons["browser.favorites.options"].tap()
            let toggle = app.buttons.matching(NSPredicate(format: "label IN %@",
                ["Lesezeichen anzeigen", "Show bookmarks"])).firstMatch
            XCTAssertTrue(toggle.waitForExistence(timeout: 4))
            toggle.tap()
            XCTAssertTrue(waitUntil { loosePage.exists != hidden && app.buttons.matching(identifier: rowID).count == 1 })
            if hidden { attach(app, "k7-hidden-bookmarks") }
        }
        // Counted in the tab overview: the sidebar may fold same-site tabs
        // into a site group, which says nothing about open tabs.
        let visibleRows = app.buttons.matching(Self.tabEntry)
        let list = app.descendants(matching: .any)["browser.tabs.list"]
        func countOpenTabs() -> Int {
            if pad { return overviewTabCount(in: app) }
            // List creates rows lazily. Compare the same part of the list in both states.
            list.swipeUp()
            XCTAssertTrue(waitForHittable(app.buttons["browser.tabs.close-all"], timeout: stateTimeout))
            let count = visibleRows.count
            list.swipeDown()
            return count
        }
        if !pad {
            let frame = list.frame
            XCTAssertLessThan(frame.minX, 5)
            XCTAssertLessThan(frame.maxX, app.frame.maxX - 30)
            XCTAssertGreaterThan(frame.height, app.frame.height * 0.6)
            XCTAssertFalse(app.buttons["browser.more"].isHittable)
        }
        attach(app, "k7-folders-open")
        let focusTabs = app.buttons["browser.sidebar.show-tabs"]
        let showFolders = app.buttons["browser.sidebar.show-folders"]
        XCTAssertTrue(waitForHittable(focusTabs, timeout: stateTimeout))
        focusTabs.tap()
        let prefix = pad ? "browser.sidebar.local-tab." : "browser.tab-row."
        let focusedTab = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", prefix)).firstMatch
        XCTAssertTrue(waitUntil { !folders[0].exists && focusedTab.isHittable })
        attach(app, "open-tabs-direct")
        showFolders.tap()
        XCTAssertTrue(waitUntil { folderPages.allSatisfy(\.exists) }, "Switching back preserves expanded folders.")
        let tabsBefore = countOpenTabs()
        XCTAssertGreaterThan(tabsBefore, 0, "The seed's tab is open.")

        let collapseAll = app.buttons["browser.sidebar.folders.collapse_all"]
        XCTAssertTrue(waitForHittable(collapseAll, timeout: stateTimeout))
        collapseAll.tap()
        XCTAssertTrue(waitUntil { folderPages.allSatisfy { !$0.exists } },
                      "No folder page stays visible after collapsing all.")
        XCTAssertTrue(folders[0].exists && folders[2].exists, "Top-level folders stay listed.")
        XCTAssertFalse(folders[1].exists, "The nested folder is hidden inside its closed parent.")
        XCTAssertTrue(loosePage.exists, "A page outside every folder stays visible.")
        XCTAssertFalse(collapseAll.isEnabled, "Nothing is left to collapse.")
        attach(app, "k7-folders-collapsed")
        XCTAssertEqual(countOpenTabs(), tabsBefore, "Collapsing folders keeps every tab.")

        folders[0].tap()
        XCTAssertTrue(waitUntil { folderPages[0].exists && folders[1].exists },
                      "Tapping a folder opens it again.")
        XCTAssertFalse(folderPages[1].exists, "The nested folder stays closed.")
        XCTAssertFalse(folderPages[2].exists, "The other folder stays closed.")
        attach(app, "k7-folder-reopened")
        if !pad {
            // A swipe within the bounds of a 44pt icon is shorter than a drawer swipe.
            let start = app.buttons["browser.tabs.search"].coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
            start.press(forDuration: 0.05, thenDragTo: start.withOffset(CGVector(dx: -145, dy: 0)))
            XCTAssertTrue(waitForHittable(app.buttons["browser.tabs"], timeout: stateTimeout))
            openOverview(in: app)
            attach(app, "drawer-reopened")
            XCTAssertFalse(folderPages[1].exists, "A nested folder stays collapsed across drawer presentations.")
            XCTAssertTrue(waitForHittable(folderPages[0], timeout: stateTimeout))
            folderPages[0].tap()
            XCTAssertTrue(waitForHittable(app.buttons["browser.tabs"], timeout: stateTimeout))
            attach(app, "folder-page")
        } else {
            let toggle = app.buttons["browser.ipad.toolbar.sidebar"]
            XCTAssertTrue(waitForHittable(toggle, timeout: stateTimeout))
            toggle.tap()
            XCTAssertTrue(waitForHittable(app.buttons["browser.ipad.toolbar.new-tab"], timeout: stateTimeout))
            for id in ["browser.back", "browser.forward", "browser.address", "browser.reload-stop",
                       "browser.tabs", "browser.more"] {
                let controls = app.buttons.matching(identifier: id)
                XCTAssertEqual(controls.count, 1, id)
                XCTAssertLessThan(controls.firstMatch.frame.midY, app.frame.midY)
            }
            attach(app, "ipad-toolbar")
            toggle.tap()
            XCTAssertTrue(waitForHittable(folders[0], timeout: stateTimeout))
        }
    }

    @MainActor
    func testActionsAndSettingsDestinations() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        func element(_ id: String) -> XCUIElement { app.descendants(matching: .any)[id].firstMatch }
        func reveal(_ id: String, in list: XCUIElement) throws -> XCUIElement {
            let item = element(id)
            for _ in 0..<6 where !item.isHittable { list.swipeUp() }
            XCTAssertTrue(waitForHittable(item, timeout: 3), id)
            return item
        }
        let more = app.buttons["browser.more"]
        XCTAssertTrue(waitForHittable(more, timeout: stateTimeout))
        more.tap()
        let actions = element("browser.actions.list")
        XCTAssertTrue(actions.waitForExistence(timeout: stateTimeout))
        attach(app, "actions")
        let settings = try reveal("browser.actions.settings", in: actions)
        attach(app, "actions-more")
        settings.tap()
        let form = element("settings.form")
        XCTAssertTrue(form.waitForExistence(timeout: stateTimeout))
        attach(app, "settings")
        func visit(_ entry: String, _ detail: String) throws {
            let button = try reveal("settings." + entry, in: form)
            button.tap()
            XCTAssertTrue(element("settings." + detail).waitForExistence(timeout: stateTimeout), detail)
            attach(app, "settings-" + entry)
            if entry == "advanced" || entry == "sync.link" {
                element("settings." + detail).swipeUp()
                attach(app, "settings-" + entry + "-lower")
            }
            let back = app.navigationBars.buttons.firstMatch
            XCTAssertTrue(waitForHittable(back, timeout: 4))
            back.tap()
            XCTAssertTrue(form.waitForExistence(timeout: 4))
        }
        if element("settings.content-blocker").exists {
            try visit("content-blocker", "content-blocker.exceptions")
        }
        try visit("sitegroups", "sitegroups.enabled")
        try visit("portable", "portable.export.prepare")
        try visit("sync.link", "sync.form")
        try visit("advanced", "advanced.form")
        attach(app, "settings-lower")
        app.buttons["settings.done"].tap()
        XCTAssertTrue(waitForHittable(more, timeout: stateTimeout))
    }

    @MainActor
    func testAddFirstFavoriteFromSidebar() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestFolderSeed"])
        defer { app.terminate() }
        if UIDevice.current.userInterfaceIdiom != .pad { openOverview(in: app) }
        let nodes = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.favorites.node.'"))
        XCTAssertEqual(nodes.count, 0)
        let addButton = app.buttons["browser.favorites.add"]
        XCTAssertTrue(waitForHittable(addButton, timeout: stateTimeout))
        addButton.tap()
        let choice = app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'browser.favorites.add.'")).firstMatch
        XCTAssertTrue(waitForHittable(choice, timeout: stateTimeout))
        let target = choice.identifier.replacingOccurrences(of: "favorites.add.", with: "favorites.node.")
        choice.tap()
        let favorite = app.buttons[target]
        XCTAssertTrue(waitForHittable(favorite, timeout: stateTimeout))
        attach(app, "first-favorite")
        favorite.press(forDuration: 1.2)
        let remove = app.buttons.matching(NSPredicate(
            format: "label IN %@", ["Remove from favorites", "Aus Favoriten entfernen"])).firstMatch
        XCTAssertTrue(waitForHittable(remove, timeout: stateTimeout))
        remove.tap()
        XCTAssertTrue(favorite.waitForNonExistence(timeout: stateTimeout))
    }

    @MainActor
    func testLibraryCanCreateFolderFromSidebarWithoutSelectingAnotherWorkspace() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestFolderSeed"])
        defer { app.terminate() }
        func tap(_ id: String) {
            let item = app.buttons[id].firstMatch
            XCTAssertTrue(waitForHittable(item, timeout: stateTimeout), id)
            item.tap()
        }
        let name = "Ahoi QA " + String(UUID().uuidString.prefix(5))
        openOverview(in: app)
        tap("browser.tabs.library")
        tap("browser.library.manage")
        tap("browser.library.create.folder")
        let field = app.textFields["browser.library.create.name"]
        XCTAssertTrue(waitForHittable(field, timeout: stateTimeout))
        field.tap()
        field.typeText(name)
        attach(app, "new-folder")
        tap("browser.library.create.confirm")
        tap("browser.library.done")
        let regular = app.buttons["browser.ipad.toolbar.sidebar"].waitForExistence(timeout: 1)
        if !regular { openOverview(in: app) }
        let created = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH 'browser.sidebar.folder.' AND label CONTAINS %@", name)).firstMatch
        if !created.isHittable {
            if regular { app.buttons["browser.sidebar.folders.collapse_all"].swipeUp() }
            else { app.descendants(matching: .any)["browser.tabs.list"].swipeUp() }
        }
        XCTAssertTrue(waitForHittable(created, timeout: stateTimeout))
        attach(app, "created-folder")
    }

    // MARK: Helpers

    /// Open tabs as rows of the tab overview, which is closed again after.
    @MainActor
    private func overviewTabCount(in app: XCUIApplication) -> Int {
        openOverview(in: app)
        let rows = app.buttons.matching(Self.tabEntry)
        _ = rows.firstMatch.waitForExistence(timeout: stateTimeout)
        let count = rows.count
        closeOverview(in: app)
        return count
    }

    @MainActor
    private func openOverview(in app: XCUIApplication) {
        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: stateTimeout))
        tabs.tap()
        XCTAssertTrue(app.descendants(matching: .any)["browser.tabs.mode"].waitForExistence(timeout: stateTimeout))
    }

    @MainActor
    private func closeOverview(in app: XCUIApplication) {
        let done = app.buttons["browser.tabs.done"]
        if done.waitForExistence(timeout: 2) { done.tap() }
        XCTAssertTrue(waitUntil { !app.descendants(matching: .any)["browser.tabs.mode"].exists })
    }

    @MainActor
    private func tabRows(containing title: String, in app: XCUIApplication) -> XCUIElementQuery {
        app.buttons.matching(NSPredicate(
            format: "identifier MATCHES %@ AND label CONTAINS %@", Self.tabEntryPattern, title))
    }

    @MainActor
    private func tabRows(containingAny titles: [String], in app: XCUIApplication) -> XCUIElementQuery {
        app.buttons.matching(NSPredicate(
            format: "identifier MATCHES %@ AND label CONTAINS[c] %@ OR identifier MATCHES %@ AND label CONTAINS[c] %@",
            Self.tabEntryPattern, titles[0], Self.tabEntryPattern, titles[1]))
    }

    /// Swipes the overview up until the element exists; the list is lazy.
    @MainActor
    private func scrollUntilExists(_ element: XCUIElement, in app: XCUIApplication, timeout: TimeInterval) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        let list = app.descendants(matching: .any)["browser.tabs.list"]
        while !element.exists && Date() < deadline {
            if !element.waitForExistence(timeout: 2) { list.swipeUp() }
        }
        return element.exists
    }

    @MainActor
    private func mediaState(in app: XCUIApplication) -> XCUIElement {
        app.webViews.descendants(matching: .any).matching(NSPredicate(
            format: "label BEGINSWITH %@", "media-state:")).firstMatch
    }

    /// The new-tab shelf stays fixed while Close All scrolls with the rows.
    @MainActor
    private func revealInList(_ element: XCUIElement, in app: XCUIApplication) -> Bool {
        guard element.waitForExistence(timeout: stateTimeout) else { return false }
        let bar = app.buttons["browser.tabs.new"]
        func covered() -> Bool { bar.exists && element.frame.maxY > bar.frame.minY }
        for _ in 0..<8 where !element.isHittable || covered() {
            let list = app.collectionViews["browser.tabs.list"]
            let start = list.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.7))
            start.press(forDuration: 0.05, thenDragTo: start.withOffset(CGVector(dx: 0, dy: -160)),
                        withVelocity: .slow, thenHoldForDuration: 0.3)
        }
        return element.isHittable && !covered()
    }

    @MainActor
    private func waitUntil(timeout: TimeInterval = 10, _ condition: () -> Bool) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            if condition() { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        } while Date() < deadline
        return condition()
    }

    @MainActor
    private func attach(_ app: XCUIApplication, _ name: String) {
        let attachment = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}

extension XCUIApplication {
    var visibleNewTabID: String {
        guard buttons["browser.ipad.toolbar.sidebar"].exists else { return "browser.harbor-deck.new-tab" }
        return buttons["browser.ipad.toolbar.new-tab"].exists ? "browser.ipad.toolbar.new-tab" : "browser.sidebar.new-tab"
    }
}
