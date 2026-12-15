import UIKit
import XCTest

/// V5 iOS parity in the tab overview (#34, #35, #78 K6) through the real UI.
/// Workspace structure comes from the DEBUG seed `-AhoiUITestStructureSeed`
/// (a Workspace with the 12 h archive rule, one temporary page and a split of
/// two pages, as the Mac would sync them); no real profile or sync zone.
final class MobileTabOverviewStructureUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 10
    /// The overview shows tabs as cards, or as rows while editing, with
    /// VoiceOver or at accessibility text sizes.
    /// The seeded title of the archived page and the title of the page it loads.
    private static let archiveTabTitles = ["Archivtest", "Example Domain"]
    private static let tabEntryPattern = "browser\\.tab-(card|row)\\..*"
    private static var tabEntry: NSPredicate { NSPredicate(format: "identifier MATCHES %@", tabEntryPattern) }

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
        let reopen = app.descendants(matching: .any)["browser.tabs.list"]
            .buttons.matching(identifier: "browser.sitegroup.reopen").firstMatch
        XCTAssertTrue(waitForHittable(reopen, timeout: stateTimeout), "Reopen is offered after Close All.")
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
        guard UIDevice.current.userInterfaceIdiom == .pad else {
            throw XCTSkip("The saved hierarchy with its folders lives in the iPad sidebar.")
        }
        XCUIDevice.shared.orientation = .landscapeLeft
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture", "-AhoiUITestFolderSeed"])
        defer { XCUIDevice.shared.orientation = .portrait }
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
        let loosePage = app.buttons["browser.sidebar.saved-page.5eed0117-0000-4000-8000-000000000024"]
        XCTAssertTrue(folders[0].waitForExistence(timeout: stateTimeout),
                      "The sidebar lists the seeded Workspace's folders.")
        XCTAssertTrue(waitUntil { folders.allSatisfy(\.exists) && folderPages.allSatisfy(\.exists) },
                      "All folders start open with their pages.")
        // Counted in the tab overview: the sidebar may fold same-site tabs
        // into a site group, which says nothing about open tabs.
        let tabsBefore = overviewTabCount(in: app)
        XCTAssertGreaterThan(tabsBefore, 0, "The seed's tab is open.")
        attach(app, "k7-folders-open")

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
        XCTAssertEqual(overviewTabCount(in: app), tabsBefore, "Collapsing folders keeps every tab.")

        folders[0].tap()
        XCTAssertTrue(waitUntil { folderPages[0].exists && folders[1].exists },
                      "Tapping a folder opens it again.")
        XCTAssertFalse(folderPages[1].exists, "The nested folder stays closed.")
        XCTAssertFalse(folderPages[2].exists, "The other folder stays closed.")
        attach(app, "k7-folder-reopened")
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

    /// Scrolls until the element is hittable and clear of the "Close All"
    /// bar; `isHittable` alone also accepts a row lying under the bar.
    @MainActor
    private func revealInList(_ element: XCUIElement, in app: XCUIApplication) -> Bool {
        guard element.waitForExistence(timeout: stateTimeout) else { return false }
        let bar = app.descendants(matching: .any)["browser.tabs.close-all-bar"]
        func covered() -> Bool { bar.exists && element.frame.maxY > bar.frame.minY }
        for _ in 0..<8 where !element.isHittable || covered() {
            let list = app.collectionViews.firstMatch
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
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}
