import UIKit
import XCTest

/// SITEGROUPS T6: website groups in the iPad sidebar and the tab overview.
/// Uses public `https://example.com|org/?…` pages with a per-run token; the
/// rule is created through Settings like a user would.
final class SiteGroupsUITests: MobileBrowserUITestCase {
    private let stateTimeout: TimeInterval = 10
    private let networkTimeout: TimeInterval = 20

    /// SG-S1–S3, SG-M1, SG-O1, SG-U1–U4, SG-P2, SG-O4 in the regular-width sidebar.
    @MainActor
    func testSidebarGroupsByRuleCollapsesAcrossRelaunchClosesAndReopens() throws {
        XCUIDevice.shared.orientation = .portrait
        // Reset only the starting tab population; all group actions and navigation
        // below use the real UI. relaunchExactCandidate defaults to no fixture.
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        guard UIDevice.current.userInterfaceIdiom == .pad else {
            throw XCTSkip("The sidebar journey requires the regular-width iPad sidebar.")
        }
        XCTAssertTrue(app.buttons["browser.sidebar.command"].waitForExistence(timeout: stateTimeout))
        let name = "Beispiel " + String(UUID().uuidString.lowercased().prefix(6))
        // A teardown block, not `defer`: with `continueAfterFailure = false` a
        // failed assertion ends the journey without unwinding, so a `defer`
        // cleanup was skipped exactly when a rule was left behind.
        addTeardownBlock { @MainActor [weak self] in self?.disableAndRemoveUserRules(in: app) }

        openSiteGroupSettings(in: app)
        setFeature(true, in: app)
        XCTAssertTrue(app.buttons["settings.sitegroups.rule.base-youtube"].waitForExistence(timeout: stateTimeout),
                      "SG-S2: the base set is listed as soon as the feature is on.")
        removeUserRules(in: app)
        attach(app, "settings-base-set")
        addRule(named: name, in: app)
        closeSiteGroupSettings(in: app)

        openPage("https://example.com/?sg-a=1", in: app)
        newTab(in: app)
        openPage("https://example.com/?sg-b=1", in: app)
        newTab(in: app)
        openPage("https://example.org/?sg-c=1", in: app)

        let header = groupHeader(name, in: app)
        XCTAssertTrue(header.waitForExistence(timeout: stateTimeout), "SG-M1: a group head for the rule.")
        XCTAssertTrue(header.label.contains("2"), "Head must count two tabs: \(header.label)")
        let orgRow = localTab(containing: "example.org", in: app)
        revealInSidebar(orgRow, in: app)
        XCTAssertTrue(orgRow.waitForExistence(timeout: stateTimeout))
        let comRows = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS %@", "browser.sidebar.local-tab.", "example.com"))
        XCTAssertEqual(comRows.count, 2)
        XCTAssertTrue(comRows.allElementsBoundByIndex.allSatisfy { header.frame.minY < $0.frame.minY
            && $0.frame.minY < orgRow.frame.minY }, "SG-O1: grouped tabs first, under their head.")
        attach(app, "sidebar-group-expanded")

        revealInSidebar(header, in: app)
        header.tap()
        XCTAssertTrue(waitUntil { comRows.count == 0 }, "Collapsed: only the active tab would stay visible.")
        XCTAssertTrue(header.label.contains(isGerman(app) ? "eingeklappt" : "collapsed"), header.label)
        attach(app, "sidebar-group-collapsed")
        relaunchExactCandidate(app)
        XCTAssertTrue(groupHeader(name, in: app).waitForExistence(timeout: stateTimeout))
        XCTAssertEqual(comRows.count, 0, "SG-U1: collapse state survives a relaunch.")
        revealInSidebar(groupHeader(name, in: app), in: app)
        groupHeader(name, in: app).tap()
        XCTAssertTrue(waitUntil { comRows.count == 2 })

        // SG-U4: own group from the tab menu.
        revealInSidebar(localTab(containing: "example.org", in: app), in: app)
        localTab(containing: "example.org", in: app).press(forDuration: 1.2)
        tapMenuItem(["Eigene Gruppe für example.org", "Own Group for example.org"], in: app)
        XCTAssertTrue(groupHeader("example.org", in: app).waitForExistence(timeout: stateTimeout))
        attach(app, "sidebar-two-groups")

        // SG-U3: close exactly this group, then reopen it.
        let tabCount = sidebarTabOrder(in: app).count
        revealInSidebar(groupHeader(name, in: app), in: app)
        groupHeader(name, in: app).press(forDuration: 1.2)
        tapMenuItem(["Alle Tabs schließen", "Close All Tabs"], in: app)
        XCTAssertTrue(waitUntil { comRows.count == 0 && !self.groupHeader(name, in: app).exists })
        XCTAssertTrue(groupHeader("example.org", in: app).exists, "Other groups stay unchanged.")
        let reopen = app.buttons["browser.sitegroup.reopen"]
        XCTAssertTrue(reopen.waitForExistence(timeout: stateTimeout))
        attach(app, "sidebar-group-closed")
        reopen.tap()
        XCTAssertTrue(waitUntil { comRows.count == 2 && self.groupHeader(name, in: app).exists })
        XCTAssertEqual(sidebarTabOrder(in: app).count, tabCount)
        attach(app, "sidebar-group-reopened")

        // SG-P2: no website groups while browsing privately.
        typeHardwareKeyCommand("n", modifierFlags: [.command, .shift], in: app)
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: stateTimeout))
        XCTAssertTrue(waitUntil { app.buttons.matching(identifierPrefix: "browser.sitegroup.").count == 0 })
        attach(app, "sidebar-private-no-groups")
        typeHardwareKeyCommand("w", modifierFlags: .command, in: app)
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: stateTimeout))

        // SG-O4: switching off dissolves the groups; no tab closes.
        let visibleOrder = sidebarTabOrder(in: app)
        openSiteGroupSettings(in: app)
        setFeature(false, in: app)
        closeSiteGroupSettings(in: app)
        XCTAssertTrue(waitUntil { app.buttons.matching(identifierPrefix: "browser.sitegroup.").count == 0 })
        let dissolvedOrder = sidebarTabOrder(in: app)
        XCTAssertEqual(dissolvedOrder.count, tabCount)
        XCTAssertEqual(dissolvedOrder, visibleOrder, "SG-O4: same visible order after disabling")
        attach(app, "sidebar-feature-off")
    }

    /// SG-V1 iPhone: the tab overview renders the same groups.
    @MainActor
    func testTabOverviewShowsCollapsibleGroups() throws {
        XCUIDevice.shared.orientation = .portrait
        // Reset only the starting tab population; all group actions and navigation
        // below use the real UI. relaunchExactCandidate defaults to no fixture.
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        let name = "Beispiel " + String(UUID().uuidString.lowercased().prefix(6))
        // A teardown block, not `defer`: with `continueAfterFailure = false` a
        // failed assertion ends the journey without unwinding, so a `defer`
        // cleanup was skipped exactly when a rule was left behind.
        addTeardownBlock { @MainActor [weak self] in self?.disableAndRemoveUserRules(in: app) }

        openSiteGroupSettings(in: app)
        setFeature(true, in: app)
        removeUserRules(in: app)
        addRule(named: name, in: app)
        closeSiteGroupSettings(in: app)

        openPage("https://example.com/?sg-a=2", in: app)
        newTab(in: app)
        openPage("https://example.com/?sg-b=2", in: app)
        newTab(in: app)
        openPage("https://example.org/?sg-c=2", in: app)

        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: stateTimeout))
        tabs.tap()
        let header = groupHeader(name, in: app)
        XCTAssertTrue(header.waitForExistence(timeout: stateTimeout), "The tab overview must show the group head.")
        XCTAssertTrue(header.label.contains("2"), header.label)
        let rows = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS %@", "browser.tab-row.", "example.com"))
        XCTAssertEqual(rows.count, 2)
        attach(app, "overview-group-expanded")
        header.tap()
        XCTAssertTrue(waitUntil { rows.count == 0 })
        attach(app, "overview-group-collapsed")
        header.tap()
        XCTAssertTrue(waitUntil { rows.count == 2 })
        app.buttons["browser.tabs.done"].tap()
    }

    /// A sheet nested on the tab overview answers the cancel key first: the
    /// group settings close and the overview underneath stays open. XCUI's
    /// literal Escape does not reach UIKit on the simulator, so the journey
    /// sends Command-Period, the system's second spelling of the same command,
    /// with the hardware keyboard attached again after the typing above.
    @MainActor
    func testCancelKeyClosesNestedGroupSettingsAndKeepsTabOverview() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        let name = "Beispiel " + String(UUID().uuidString.lowercased().prefix(6))
        // A teardown block, not `defer`: with `continueAfterFailure = false` a
        // failed assertion ends the journey without unwinding, so a `defer`
        // cleanup was skipped exactly when a rule was left behind.
        addTeardownBlock { @MainActor [weak self] in self?.disableAndRemoveUserRules(in: app) }

        openSiteGroupSettings(in: app)
        setFeature(true, in: app)
        removeUserRules(in: app)
        addRule(named: name, in: app)
        closeSiteGroupSettings(in: app)

        openPage("https://example.com/?sg-a=3", in: app)
        newTab(in: app)
        openPage("https://example.com/?sg-b=3", in: app)

        let tabs = app.buttons["browser.tabs"]
        XCTAssertTrue(waitForHittable(tabs, timeout: stateTimeout))
        tabs.tap()
        let overview = app.descendants(matching: .any)["browser.tabs.mode"]
        XCTAssertTrue(overview.waitForExistence(timeout: stateTimeout))
        let header = groupHeader(name, in: app)
        XCTAssertTrue(header.waitForExistence(timeout: stateTimeout), "The tab overview must show the group head.")
        header.press(forDuration: 1.0)
        tapMenuItem(["Website Group Settings", "Einstellungen für Website-Gruppen"], in: app)
        let nestedSettings = app.switches["settings.sitegroups.enabled"]
        XCTAssertTrue(nestedSettings.waitForExistence(timeout: stateTimeout),
                      "The group menu must present the settings on top of the overview.")

        typeHardwareKeyCommand(".", modifierFlags: .command, in: app)
        let nestedClosed = waitUntil(timeout: 4) { !nestedSettings.exists }
        let outcome = XCTAttachment(string: "nestedClosed=\(nestedClosed) overview=\(overview.exists)")
        outcome.name = "cancel-key-over-nested-settings"
        outcome.lifetime = .keepAlways
        add(outcome)
        // The overview must outlast the key press, not only the first look
        // after it: without the fix both were gone 0.6 s after the key.
        XCTAssertFalse(waitUntil(timeout: 2) { !overview.exists },
                       "The cancel key must not close the tab overview under a nested sheet.")
        XCTAssertTrue(nestedClosed, "The cancel key must close the nested group settings.")
        XCTAssertTrue(waitForHittable(app.buttons["browser.tabs.done"], timeout: stateTimeout),
                      "The overview must be topmost again.")

        // Another presentation replaces the overview while the settings are on
        // top. Both go, and a reopened overview starts without the settings.
        header.press(forDuration: 1.0)
        tapMenuItem(["Website Group Settings", "Einstellungen für Website-Gruppen"], in: app)
        XCTAssertTrue(nestedSettings.waitForExistence(timeout: stateTimeout))
        typeHardwareKeyCommand("l", modifierFlags: .command, in: app)
        let addressField = app.textFields["browser.address.field"]
        XCTAssertTrue(addressField.waitForExistence(timeout: stateTimeout),
                      "The address command must replace the overview and the settings on top of it.")
        let cancel = app.buttons.matching(NSPredicate(format: "label IN %@", ["Cancel", "Abbrechen"])).firstMatch
        XCTAssertTrue(waitForHittable(cancel, timeout: stateTimeout))
        cancel.tap()
        XCTAssertTrue(addressField.waitForNonExistence(timeout: stateTimeout))
        XCTAssertTrue(waitForHittable(tabs, timeout: stateTimeout))
        tabs.tap()
        XCTAssertTrue(overview.waitForExistence(timeout: stateTimeout))
        XCTAssertFalse(nestedSettings.waitForExistence(timeout: 2),
                       "A reopened overview must not start with the group settings on top.")

        // The overview is topmost and answers the next cancel key itself.
        typeHardwareKeyCommand(".", modifierFlags: .command, in: app)
        XCTAssertTrue(waitUntil(timeout: 4) { !overview.exists },
                      "With no nested sheet the cancel key must close the tab overview.")
    }

    // MARK: - Helpers

    @MainActor
    private func groupHeader(_ name: String, in app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label BEGINSWITH %@", "browser.sitegroup.", name + ","
        )).firstMatch
    }

    @MainActor
    private func localTab(containing text: String, in app: XCUIApplication) -> XCUIElement {
        app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS %@", "browser.sidebar.local-tab.", text
        )).firstMatch
    }

    /// Scrolls the iPad sidebar until `element` is on screen. Above the tab
    /// rows the sidebar also lists Workspaces and saved pages, so the tab that
    /// was opened last sits below the materialised range; on the iPhone the
    /// rows live in the tab switcher instead and need no scrolling.
    @MainActor
    private func revealInSidebar(_ element: XCUIElement, in app: XCUIApplication) {
        guard !(element.exists && element.isHittable) else { return }
        guard UIDevice.current.userInterfaceIdiom == .pad else { return }
        let anchor = app.buttons["browser.sidebar.command"]
        guard anchor.waitForExistence(timeout: stateTimeout) else { return }
        let x = anchor.frame.midX
        let origin = app.windows.firstMatch.coordinate(withNormalizedOffset: .zero)
        let depth = app.windows.firstMatch.frame.height
        // Small steps keep the rows above (the group head this test checks)
        // materialised instead of jumping past them.
        for (from, to) in [
            (depth * 0.62, depth * 0.45),
            (depth * 0.45, depth * 0.62),
        ] {
            for _ in 0..<10 where !(element.exists && element.isHittable) {
                origin.withOffset(CGVector(dx: x, dy: from))
                    .press(
                        forDuration: 0.05,
                        thenDragTo: origin.withOffset(CGVector(dx: x, dy: to))
                    )
            }
        }
    }

    /// The sidebar's tab rows in list order, top to bottom.
    ///
    /// The sidebar is a lazy list with Workspaces and saved pages above the
    /// tab rows, so only the rows near the visible range exist. After the
    /// classes that leave Workspaces and saved pages behind, a plain count
    /// saw two rows with the groups shown and four without them
    /// (voll-ipad-1, 12 Nov 2026). The rows are therefore read while
    /// scrolling down and back up in the small steps of `revealInSidebar`;
    /// every reading is a contiguous slice of the list and is merged in.
    @MainActor
    private func sidebarTabOrder(in app: XCUIApplication) -> [String] {
        let rows = app.buttons.matching(identifierPrefix: "browser.sidebar.local-tab.")
        func reading() -> [String] { rows.allElementsBoundByIndex.map(\.identifier) }
        let firstReading = reading()
        var order = firstReading
        let anchor = app.buttons["browser.sidebar.command"]
        guard UIDevice.current.userInterfaceIdiom == .pad,
              anchor.waitForExistence(timeout: stateTimeout) else { return order }
        let x = anchor.frame.midX
        let origin = app.windows.firstMatch.coordinate(withNormalizedOffset: .zero)
        let depth = app.windows.firstMatch.frame.height
        for (from, to) in [
            (depth * 0.62, depth * 0.45),
            (depth * 0.45, depth * 0.62),
        ] {
            var last = reading()
            var sawRows = !last.isEmpty
            var unchanged = 0
            for _ in 0..<20 {
                origin.withOffset(CGVector(dx: x, dy: from))
                    .press(
                        forDuration: 0.05,
                        thenDragTo: origin.withOffset(CGVector(dx: x, dy: to))
                    )
                let slice = reading()
                merge(slice, into: &order)
                if slice.isEmpty {
                    if sawRows { break } // scrolled past the tab rows
                    continue
                }
                sawRows = true
                unchanged = slice == last ? unchanged + 1 : 0
                if unchanged == 2 { break } // end of the list
                last = slice
            }
        }
        let note = XCTAttachment(
            string: "rows before scrolling: \(firstReading.count), all rows: \(order.count)\n"
                + order.joined(separator: "\n")
        )
        note.name = "sidebar-tab-order"
        note.lifetime = .keepAlways
        add(note)
        return order
    }

    /// Places a contiguous slice of the list before or after the rows known
    /// so far. A slice that shares no row with them cannot be placed.
    private func merge(_ slice: [String], into order: inout [String]) {
        guard !order.isEmpty else {
            order = slice
            return
        }
        guard let firstKnown = slice.firstIndex(where: order.contains),
              let lastKnown = slice.lastIndex(where: order.contains) else {
            if !slice.isEmpty {
                XCTFail("The sidebar scrolled past tab rows that were never read: \(slice)")
            }
            return
        }
        order.insert(contentsOf: slice[..<firstKnown], at: 0)
        order.append(contentsOf: slice[(lastKnown + 1)...])
    }

    @MainActor
    private func isGerman(_ app: XCUIApplication) -> Bool {
        // The toolbar's Back button is always on screen; the sidebar's search
        // row scrolls out of the lazy list once a row further down is revealed.
        app.buttons["browser.back"].label == "Zurück"
    }

    /// #51 review: an unsaved rule draft survives a swipe on the sheet and
    /// has no silent Back; Cancel discards it explicitly.
    @MainActor
    func testRuleEditorKeepsAnUnsavedDraftUntilSaveOrCancel() throws {
        XCUIDevice.shared.orientation = .portrait
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        addTeardownBlock { @MainActor [weak self] in self?.disableAndRemoveUserRules(in: app) }
        openSiteGroupSettings(in: app)
        setFeature(true, in: app)
        let add = app.buttons["settings.sitegroups.add"]
        reveal(add, in: app)
        add.tap()
        let nameField = app.textFields["settings.sitegroups.editor.name"]
        XCTAssertTrue(nameField.waitForExistence(timeout: stateTimeout))
        let cancel = app.buttons["settings.sitegroups.editor.cancel"]
        XCTAssertFalse(cancel.exists, "An untouched editor needs no Cancel; Back leaves it.")
        nameField.tap()
        nameField.typeText("Entwurf")
        XCTAssertTrue(waitForHittable(cancel, timeout: stateTimeout), "A draft offers Cancel.")
        // The editor's own bar, not the browser's: swipe the sheet itself.
        let editorBar = app.navigationBars.containing(.button, identifier: "settings.sitegroups.editor.cancel").firstMatch
        XCTAssertTrue(editorBar.exists)
        editorBar.swipeDown(velocity: .fast)
        sleep(1)
        XCTAssertTrue(nameField.exists, "A swipe on the sheet keeps the draft.")
        XCTAssertEqual(nameField.value as? String, "Entwurf")
        attach(app, "rule-editor-draft-kept")
        cancel.tap()
        XCTAssertTrue(nameField.waitForNonExistence(timeout: stateTimeout), "Cancel leaves the editor.")
        XCTAssertEqual(app.buttons.matching(identifierPrefix: "settings.sitegroups.rule.user-").count, 0,
                       "Cancel saves nothing.")
        attach(app, "rule-editor-cancelled")
        closeSiteGroupSettings(in: app)
    }

    @MainActor
    private func openSiteGroupSettings(in app: XCUIApplication) {
        let more = app.buttons["browser.more"]
        XCTAssertTrue(waitForHittable(more, timeout: stateTimeout))
        more.tap()
        let list = app.descendants(matching: .any)["browser.actions.list"]
        XCTAssertTrue(list.waitForExistence(timeout: 4))
        let settings = app.buttons["browser.actions.settings"]
        reveal(settings, in: list)
        settings.tap()
        let form = app.descendants(matching: .any)["settings.form"]
        XCTAssertTrue(form.waitForExistence(timeout: 4))
        let entry = app.buttons["settings.sitegroups"]
        reveal(entry, in: form)
        entry.tap()
        XCTAssertTrue(app.switches["settings.sitegroups.enabled"].waitForExistence(timeout: stateTimeout))
    }

    @MainActor
    private func closeSiteGroupSettings(in app: XCUIApplication) {
        let done = app.buttons["settings.done"]
        if !done.isHittable {
            // The pushed Website Groups page shows Back, not the sheet's Done.
            app.navigationBars.buttons.element(boundBy: 0).tap()
        }
        XCTAssertTrue(waitForHittable(done, timeout: stateTimeout))
        done.tap()
        XCTAssertTrue(app.descendants(matching: .any)["settings.form"].waitForNonExistence(timeout: 4))
    }

    @MainActor
    private func setFeature(_ enabled: Bool, in app: XCUIApplication) {
        let toggle = app.switches["settings.sitegroups.enabled"]
        reveal(toggle, in: app)
        guard MobileUIAcceptanceContract.switchIsOn(toggle) != enabled else { return }
        XCTAssertTrue(waitForHittable(toggle, timeout: 3))
        // Existing native switch convention: tap the trailing track.
        toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        XCTAssertTrue(MobileUIAcceptanceContract.waitForSwitch(toggle, toEqual: enabled, timeout: 3))
    }

    @MainActor
    private func removeUserRules(in app: XCUIApplication) {
        let rows = app.buttons.matching(identifierPrefix: "settings.sitegroups.rule.user-")
        for _ in 0..<20 {
            // Rows below the fold are created lazily; a count and the next
            // query can come from different snapshots, so resolve one row.
            let row = rows.firstMatch
            if !row.exists { app.swipeUp() }
            guard row.waitForExistence(timeout: 2) else { break }
            row.swipeLeft()
            let delete = app.buttons.matching(NSPredicate(format: "label IN %@", ["Löschen", "Delete"])).firstMatch
            XCTAssertTrue(delete.waitForExistence(timeout: 3))
            delete.tap()
        }
        XCTAssertEqual(rows.count, 0)
    }

    /// SG-S3 on the way: a path is rejected, a pasted URL becomes its site.
    @MainActor
    private func addRule(named name: String, in app: XCUIApplication) {
        let add = app.buttons["settings.sitegroups.add"]
        reveal(add, in: app)
        add.tap()
        let nameField = app.textFields["settings.sitegroups.editor.name"]
        XCTAssertTrue(nameField.waitForExistence(timeout: stateTimeout))
        nameField.tap()
        nameField.typeText(name)
        let domain = app.textFields["settings.sitegroups.editor.domain"]
        domain.tap()
        domain.typeText("example.com/pfad")
        app.buttons["settings.sitegroups.editor.domain-add"].tap()
        XCTAssertTrue(app.staticTexts["settings.sitegroups.editor.error"].waitForExistence(timeout: 3),
                      "SG-S3: an entry with a path is rejected before saving.")
        attach(app, "settings-rule-path-rejected")
        clear(domain)
        domain.typeText("https://www.example.com/")
        app.buttons["settings.sitegroups.editor.domain-add"].tap()
        XCTAssertTrue(app.staticTexts["example.com"].waitForExistence(timeout: 3),
                      "SG-S3: a pasted URL is stored as its site without www.")
        attach(app, "settings-rule-editor")
        domain.tap()
        domain.typeText("example.org/pfad")
        app.buttons["settings.sitegroups.editor.save"].tap()
        XCTAssertTrue(app.textFields["settings.sitegroups.editor.domain"].exists,
                      "SG-S3: Save must keep the editor open for an invalid pending domain.")
        XCTAssertTrue(app.staticTexts["settings.sitegroups.editor.error"].exists)
        attach(app, "settings-invalid-save-retained")
        clear(domain)
        app.buttons["settings.sitegroups.editor.save"].tap()
        let row = app.buttons.matching(NSPredicate(
            format: "identifier BEGINSWITH %@ AND label CONTAINS %@", "settings.sitegroups.rule.user-", name)).firstMatch
        XCTAssertTrue(row.waitForExistence(timeout: stateTimeout), "The new rule must be listed.")
    }

    /// The edit-menu "Select All" popup is timing dependent and a missed popup
    /// left the previous text in the field. Delete the exact current content
    /// instead, which is deterministic.
    @MainActor
    private func clear(_ field: XCUIElement) {
        field.tap()
        let current = field.value as? String ?? ""
        // An empty field reports its placeholder as value, so this may delete a
        // few characters too many; extra deletes in an empty field are no-ops.
        field.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: current.count))
    }

    @MainActor
    private func disableAndRemoveUserRules(in app: XCUIApplication) {
        guard app.state == .runningForeground else { return }
        if app.switches["settings.sitegroups.enabled"].exists || app.buttons["settings.done"].exists {
            closeSiteGroupSettings(in: app)
        }
        if app.buttons["browser.tabs.done"].exists { app.buttons["browser.tabs.done"].tap() }
        openSiteGroupSettings(in: app)
        setFeature(true, in: app)
        removeUserRules(in: app)
        setFeature(false, in: app)
        closeSiteGroupSettings(in: app)
    }
    @MainActor
    private func newTab(in app: XCUIApplication) {
        if UIDevice.current.userInterfaceIdiom == .pad {
            let newTab = app.buttons["browser.sidebar.new-tab"]
            XCTAssertTrue(waitForHittable(newTab, timeout: stateTimeout))
            newTab.tap()
        } else {
            app.typeKey("t", modifierFlags: .command)
        }
        dismissNewTabPalette(in: app)
        XCTAssertTrue(waitUntil { (app.buttons["browser.address"].value as? String ?? "").isEmpty
            || !(app.buttons["browser.address"].value as? String ?? "").contains("example") })
    }

    @MainActor
    private func openPage(_ address: String, in app: XCUIApplication) {
        let url = URL(string: address)!
        let control = app.buttons["browser.address"]
        // One tap must open the editor: the deck has to answer hit testing
        // first, so a sheet that is still leaving cannot take the tap.
        //
        // On the iPhone the address capsule floats over the page. XCUITest's
        // hit test resolves that point to the web content underneath for as
        // long as a web page is loaded, even right after launch with no sheet
        // involved, while the deck's own row below the page answers it
        // (diag-iphone-1, 13 Nov 2026). A leaving sheet covers that row last,
        // so there the row stands in for the capsule.
        XCTAssertTrue(control.waitForExistence(timeout: stateTimeout))
        let hitTarget = UIDevice.current.userInterfaceIdiom == .pad ? control : app.buttons["browser.more"]
        XCTAssertTrue(waitForHittable(hitTarget, timeout: stateTimeout))
        control.tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(waitForHittable(field, timeout: stateTimeout))
        clearAddressEditor(field, in: app)
        enterExactAddress(url.absoluteString, into: field, in: app)
        let go = app.buttons["browser.search.navigate"]
        XCTAssertTrue(waitForHittable(go, timeout: stateTimeout))
        go.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: stateTimeout))
        assertAddress(url, containsOrigin: url.host() ?? "", in: app)
        XCTAssertTrue(exampleDomainPage(in: app).waitForExistence(timeout: networkTimeout),
                      "The public \(url.host() ?? "") page must load.")
    }

    @MainActor
    private func tapMenuItem(_ labels: [String], in app: XCUIApplication) {
        let item = app.buttons.matching(NSPredicate(format: "label IN %@", labels)).firstMatch
        XCTAssertTrue(item.waitForExistence(timeout: 4), "Menu must offer one of \(labels).")
        // A context menu lists its items before it answers hit testing. On a
        // freshly erased iPad simulator the first menu's item existed but was
        // not hittable during XCTest's three quick tap attempts (exp-ipad-1,
        // 12 Nov 2026), so wait for hit testing before the single tap.
        XCTAssertTrue(waitForHittable(item, timeout: stateTimeout), "\(labels) must become hittable.")
        item.tap()
        XCTAssertTrue(item.waitForNonExistence(timeout: stateTimeout))
    }

    @MainActor
    private func reveal(_ element: XCUIElement, in container: XCUIElement) {
        for direction in [true, false] {
            for _ in 0..<6 {
                if element.exists && element.isHittable { return }
                if container.identifier == "browser.actions.list" {
                    // The actions sheet may sit at its medium detent. A drag on
                    // the list itself first resizes the sheet, so use the same
                    // application-level swipe as every other Settings journey
                    // (`openSettings`), which expands the sheet and scrolls.
                    if direction { XCUIApplication().swipeUp() } else { XCUIApplication().swipeDown() }
                } else if direction { container.swipeUp() } else { container.swipeDown() }
            }
        }
        if !waitForHittable(element, timeout: 3) {
            let app = XCUIApplication()
            attach(app, "reveal-failed")
            add(XCTAttachment(string: app.debugDescription))
            XCTFail("\(element) must become hittable.")
        }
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
