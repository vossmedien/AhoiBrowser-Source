import XCTest

final class AhoiMobileUITests: MobileBrowserUITestCase {
    @MainActor
    func testLocalFixtureAndPrivateTabLifecycle() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        XCTAssertTrue(
            app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 8),
            "The deterministic local WebPage fixture must render."
        )
        XCTAssertTrue(app.buttons["browser.address"].exists)
        XCTAssertTrue(app.buttons["browser.tabs"].exists)

        app.buttons["browser.more"].tap()
        XCTAssertTrue(app.buttons["browser.actions.new-tab"].waitForExistence(timeout: 2))
        XCTAssertTrue(app.buttons["browser.actions.workspaces"].exists)
        XCTAssertTrue(app.buttons["browser.actions.share"].exists)
        XCTAssertTrue(app.buttons["browser.new-private-tab"].waitForExistence(timeout: 2))
        app.buttons["browser.new-private-tab"].tap()
        XCTAssertTrue(app.buttons["browser.address.private"].waitForExistence(timeout: 3))

        app.terminate()
        relaunchExactCandidate(app)
        XCTAssertFalse(
            app.buttons["browser.address.private"].waitForExistence(timeout: 1),
            "Private tabs must never survive process restart."
        )
        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 5))
    }

    @MainActor
    func testReaderExtractsVisibleArticleAndReturnsToSamePage() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 8))

        app.buttons["browser.more"].tap()
        let reader = app.buttons["browser.actions.reader"]
        XCTAssertTrue(
            revealInLazySheet(reader, in: app),
            "The reader action must be offered in the actions sheet."
        )
        for _ in 0..<4 {
            if reader.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(reader.isHittable)
        reader.tap()

        let content = app.descendants(matching: .any)["browser.reader.content"]
        XCTAssertTrue(content.waitForExistence(timeout: 8))
        XCTAssertTrue(content.staticTexts["Ahoi Reader fixture article"].exists)
        XCTAssertTrue(content.staticTexts.matching(NSPredicate(
            format: "label BEGINSWITH %@", "The first paragraph is ordinary visible prose"
        )).firstMatch.exists)
        XCTAssertFalse(content.staticTexts["Ahoi fixture page"].exists)
        XCTAssertFalse(content.staticTexts["Ahoi visible find target"].exists)
        attachScreenshot(named: "reader-loaded-article", of: app)

        app.buttons["browser.reader.return"].tap()
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["browser.address"].exists)
    }

    @MainActor
    func testPageLinkCopiesAndUnavailableReaderKeepOriginalPage() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 8))

        app.buttons["browser.more"].tap()
        let addressCopy = app.buttons["browser.actions.copy-address"]
        let markdownCopy = app.buttons["browser.actions.copy-markdown"]
        XCTAssertTrue(addressCopy.waitForExistence(timeout: 5))
        for _ in 0..<4 {
            if addressCopy.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(addressCopy.isHittable)
        addressCopy.tap()
        assertCopiedTextPastesThroughAddressEditor(
            "https://fixture.ahoibrowser.test/start",
            screenshotName: "page-address-pasted", in: app
        )
        XCTAssertTrue(waitForHittable(app.buttons["browser.more"], timeout: 5))
        app.buttons["browser.more"].tap()
        XCTAssertTrue(revealInLazySheet(markdownCopy, in: app))
        markdownCopy.tap()
        attachScreenshot(named: "page-link-copy-actions", of: app)
        assertCopiedTextPastesThroughAddressEditor(
            "[Ahoi Fixture](<https://fixture.ahoibrowser.test/start>)",
            screenshotName: "page-markdown-pasted", in: app
        )

        let removeArticle = app.webViews.buttons["Remove Reader article fixture"]
        XCTAssertTrue(removeArticle.waitForExistence(timeout: 5))
        removeArticle.tap()
        XCTAssertFalse(app.webViews.staticTexts["Ahoi Reader fixture article"].exists)
        app.buttons["browser.more"].tap()
        let reader = app.buttons["browser.actions.reader"]
        XCTAssertTrue(
            revealInLazySheet(reader, in: app),
            "The reader action must be offered in the actions sheet."
        )
        for _ in 0..<4 {
            if reader.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(reader.isHittable)
        reader.tap()

        let alert = app.alerts.firstMatch
        XCTAssertTrue(alert.waitForExistence(timeout: 8))
        XCTAssertTrue(
            alert.staticTexts["No readable article found on this page."].exists ||
            alert.staticTexts["Auf dieser Seite wurde kein lesbarer Artikel gefunden."].exists
        )
        XCTAssertFalse(app.descendants(matching: .any)["browser.reader.content"].exists)
        attachScreenshot(named: "reader-unavailable-original-page", of: app)
        alert.buttons.firstMatch.tap()
        app.buttons["browser.actions.done"].tap()
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].exists)
    }

    /// Creating a Workspace pushes its detail on iPhone; Done must still close
    /// the library from there (build66 left it stuck behind the pushed detail).
    /// On iPad the library stays a split view whose detail column carries the
    /// same Done button, so the journey runs in both widths.
    @MainActor
    func testLibraryClosesWithDoneAfterCreatingWorkspace() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 8))
        let name = "Fertig \(UUID().uuidString.prefix(6))"
        app.buttons["browser.more"].tap()
        let workspaces = app.buttons["browser.actions.workspaces"]
        XCTAssertTrue(waitForHittable(workspaces, timeout: 5))
        workspaces.tap()
        let manage = app.buttons["browser.library.manage"]
        XCTAssertTrue(waitForHittable(manage, timeout: 8))
        manage.tap()
        let create = app.buttons["browser.library.create.workspace"]
        XCTAssertTrue(waitForHittable(create, timeout: 8))
        create.tap()
        let identified = app.textFields["browser.library.create.name"]
        let field = identified.waitForExistence(timeout: 3)
            ? identified : app.alerts.firstMatch.textFields.firstMatch
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        field.tap()
        field.typeText(name)
        let confirm = app.buttons["browser.library.create.confirm"]
        XCTAssertTrue(waitForHittable(confirm, timeout: 5))
        confirm.tap()
        XCTAssertTrue(confirm.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.navigationBars.staticTexts[name].waitForExistence(timeout: 8)
                      || app.staticTexts[name].waitForExistence(timeout: 2))
        attachScreenshot(named: "library-created-workspace-detail", of: app)

        // Sidebar and pushed detail both carry Done; the sidebar's copy sits off
        // screen after the push, so tap the on-screen one.
        let doneButtons = app.buttons.matching(identifier: "browser.library.done")
        XCTAssertTrue(doneButtons.firstMatch.waitForExistence(timeout: 5))
        let screen = app.windows.firstMatch.frame
        let done = doneButtons.allElementsBoundByIndex.first {
            $0.isHittable && screen.contains(CGPoint(x: $0.frame.midX, y: $0.frame.midY))
        }
        XCTAssertNotNil(done, "Done must be reachable on the pushed detail.")
        done?.tap()
        // The pushed compact detail hides the sidebar list, so the library root
        // alone does not prove the sheet closed; every Done and the new detail
        // title must be gone too.
        XCTAssertTrue(
            app.descendants(matching: .any)["browser.library.root"].waitForNonExistence(timeout: 5)
        )
        XCTAssertTrue(doneButtons.firstMatch.waitForNonExistence(timeout: 5))
        XCTAssertFalse(app.navigationBars.staticTexts[name].exists)
        attachScreenshot(named: "library-closed-browser-ready", of: app)

        // The address control sits in the Harbor deck over the loaded page. The
        // WebView's accessibility frame reaches under the expanded deck, so
        // XCUITest reports the address as not hittable even right after
        // launch; opening the address sheet proves the browser is interactive.
        let address = app.buttons["browser.address"]
        XCTAssertTrue(address.waitForExistence(timeout: 5))
        address.tap()
        XCTAssertTrue(app.buttons["browser.address.clear"].waitForExistence(timeout: 5),
                      "The browser must accept input once the library has closed.")
    }

    /// Saved-page Home help needs real shared-tab presence; see
    /// `MobileBrowserTabWorkspaceRealE2EUITests.testSavedPageHomeAddressHelpReturnAndRestore`.
    @MainActor
    func testContextualHelpExplainsLinkPreview() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])
        defer { app.terminate() }
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 8))

        let link = app.webViews.links["Open Ahoi link actions"]
        XCTAssertTrue(link.waitForExistence(timeout: 5))
        link.press(forDuration: 1.2)
        let previewHelp = app.staticTexts["browser.link-actions.preview-help"]
        XCTAssertTrue(previewHelp.waitForExistence(timeout: 8))
        XCTAssertTrue(app.buttons["browser.link-actions.preview"].exists)
        XCTAssertTrue(
            previewHelp.label.hasPrefix("Die Vorschau lädt den Link") ||
            previewHelp.label.hasPrefix("Preview loads the link")
        )
        attachScreenshot(named: "link-preview-help", of: app)
    }

    @MainActor
    func testUnsafeSchemeIsExplainedAndRejected() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestFixture"])

        XCTAssertTrue(app.buttons["browser.address"].waitForExistence(timeout: 5))
        app.buttons["browser.address"].tap()
        let address = app.textFields.firstMatch
        XCTAssertTrue(address.waitForExistence(timeout: 3))
        let clearAddress = app.buttons["browser.address.clear"]
        XCTAssertTrue(clearAddress.waitForExistence(timeout: 2))
        clearAddress.tap()
        XCTAssertFalse((address.value as? String ?? "").contains("fixture.ahoibrowser"))
        address.tap()
        XCTAssertTrue(app.keyboards.firstMatch.waitForExistence(timeout: 2))
        address.typeText("javascript:alert(1)")
        XCTAssertEqual(address.value as? String, "javascript:alert(1)")
        // Submit through the keyboard. The software Go key resolves to an
        // off-screen element on a Simulator with the hardware keyboard
        // attached, so Return is typed instead: it commits through the field's
        // `onSubmit`, which no other journey exercises (they tap
        // `browser.search.navigate`).
        address.typeText("\n")

        XCTAssertTrue(
            app.descendants(matching: .any)["browser.error.message"].waitForExistence(timeout: 3),
            "The localized validation message must be exposed to assistive technology."
        )
        XCTAssertTrue(address.exists, "Invalid input must keep the address editor open.")
    }

    @MainActor
    func testOfflineFailureExplainsAndOffersRetry() throws {
        let app = launchExactCandidate(arguments: ["-AhoiUITestOffline"])

        XCTAssertTrue(
            app.descendants(matching: .any)["browser.page-failure"].waitForExistence(timeout: 8)
        )
        XCTAssertTrue(app.descendants(matching: .any)["browser.retry"].exists)
        XCTAssertFalse(
            app.webViews.firstMatch.exists,
            "A failure presentation must replace stale web content semantically and visually."
        )
    }

    @MainActor
    func testDebugLocalSyncOptInStaysLocalAndFailClosed() throws {
        let app = launchExactCandidate(arguments: [])
        attachScreenshot(named: "01-normal-browser-before-sync", of: app)

        openSettings(in: app)
        let toggle = app.switches["settings.sync.enabled"]
        revealSyncToggle(toggle, in: app)
        setSwitch(toggle, enabled: false)
        // Disabling rebuilds the form and can scroll the row away again.
        revealSyncToggle(toggle, in: app)
        setSwitch(toggle, enabled: true)
        // Enabling rebuilds the whole settings form; the scroll position can
        // return to the top, which leaves the sync footer outside the
        // materialised part of the lazy list.
        revealSyncToggle(toggle, in: app)
        // The status rows and "Sync now" follow the switch. With the switch at
        // the lower edge of the form they are not materialised on the iPad
        // (diag-ipad-16, 14 Nov 2026), and reading an unresolved row fails:
        // bring the last of them into the form before reading any.
        let syncNow = app.buttons["settings.sync.now"]
        revealSyncToggle(syncNow, in: app)

        let state = app.descendants(matching: .any)["settings.sync.state"]
        let keyLifecycle = app.descendants(matching: .any)["settings.sync.key-lifecycle"]
        XCTAssertTrue(state.exists)
        XCTAssertTrue(keyLifecycle.exists)
        // The status row is derived from asynchronously updated model state
        // right after the switch flips, so wait for it instead of sampling once.
        let localOnly = Self.providerFreeSyncStates
        let keysOff = ["Sync keys are off", "Sync-Schlüssel sind deaktiviert"]
        _ = waitForCondition(timeout: 5) {
            localOnly.contains(state.value as? String ?? "")
                && keysOff.contains(keyLifecycle.value as? String ?? "")
        }
        XCTAssertTrue(
            localOnly.contains(state.value as? String ?? ""),
            "The provider-free status must stay \"Setup required\" in every supported test locale. Actual: \(String(describing: state.value))"
        )
        XCTAssertTrue(
            keysOff.contains(keyLifecycle.value as? String ?? ""),
            "DebugLocal must not activate or fabricate a sync key. Actual: \(String(describing: keyLifecycle.value))"
        )
        XCTAssertFalse(
            syncNow.isEnabled,
            "Sync now must stay disabled without an entitled runtime."
        )
        let configurationMissing = app.descendants(matching: .any)["settings.sync.configuration-missing"]
        // The explanation is the section footer of a lazy list, below the rows
        // checked above: scroll to it only after those rows were read.
        let form = app.descendants(matching: .any)["settings.form"]
        for _ in 0..<4 where !configurationMissing.exists { form.swipeUp() }
        XCTAssertTrue(
            configurationMissing.waitForExistence(timeout: 3),
            "Provider-free DebugLocal must explain that enabled sync remains local-only."
        )
        XCTAssertTrue(app.buttons["settings.done"].exists)
        attachScreenshot(named: "02-provider-free-sync-opt-in", of: app)

        app.buttons["settings.done"].tap()
        app.terminate()
        relaunchExactCandidate(app, arguments: [])

        openSettings(in: app)
        let restoredToggle = app.switches["settings.sync.enabled"]
        revealSyncToggle(restoredToggle, in: app)
        revealSyncToggle(syncNow, in: app)
        XCTAssertEqual(restoredToggle.value as? String, "1")
        XCTAssertTrue(
            Self.providerFreeSyncStates.contains(
                app.descendants(matching: .any)["settings.sync.state"].value as? String ?? ""
            ),
            "The opt-in must persist without fabricating an entitled runtime."
        )
        attachScreenshot(named: "03-sync-opt-in-after-normal-relaunch", of: app)

        setSwitch(restoredToggle, enabled: false)
        XCTAssertTrue(
            app.descendants(matching: .any)["settings.sync.configuration-missing"]
                .waitForNonExistence(timeout: 3)
        )
        // Disabling rebuilds the form once more and can move the rows.
        revealSyncToggle(syncNow, in: app)
        XCTAssertFalse(syncNow.isEnabled)
        attachScreenshot(named: "04-sync-opt-out-restored", of: app)
    }

    @MainActor
    func testCloudKitDevelopmentSyncOptInShowsRealTransportBoundary() throws {
        let environment = ProcessInfo.processInfo.environment
        guard environment["AHOI_MOBILE_REAL_E2E"] == "1",
              environment["AHOI_MOBILE_EXPECTED_BUILD_MODE"] == "CloudKitDevelopment" else {
            throw XCTSkip(
                "This journey requires an exact CloudKitDevelopment simulator candidate binding."
            )
        }

        let app = launchExactCandidate(arguments: [])
        openSettings(in: app)
        let toggle = app.switches["settings.sync.enabled"]
        revealSyncToggle(toggle, in: app)
        setSwitch(toggle, enabled: false)
        setSwitch(toggle, enabled: true)

        let state = app.descendants(matching: .any)["settings.sync.state"]
        let keyLifecycle = app.descendants(matching: .any)["settings.sync.key-lifecycle"]
        XCTAssertTrue(state.waitForExistence(timeout: 3))
        XCTAssertTrue(keyLifecycle.waitForExistence(timeout: 3))

        let keysOff = ["Sync keys are off", "Sync-Schlüssel sind deaktiviert"]
        let setupIssue = app.descendants(matching: .any)["settings.sync.setup-issue"]
        let configurationMissingElement = app.descendants(matching: .any)[
            "settings.sync.configuration-missing"
        ]
        let activationDeadline = Date(timeIntervalSinceNow: 30)
        while Date() < activationDeadline,
              keysOff.contains(keyLifecycle.value as? String ?? ""),
              !setupIssue.exists,
              !configurationMissingElement.exists {
            RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.2))
        }

        let stateValue = state.value as? String ?? ""
        let keyValue = keyLifecycle.value as? String ?? ""
        let configurationMissing = configurationMissingElement.exists
        let setupIssueExists = setupIssue.exists
        let setupIssueValue = setupIssueExists ? (setupIssue.value as? String ?? "") : ""
        let operationError = app.descendants(matching: .any)["browser.library.error"].exists
        let observation = "state=\(stateValue);keyLifecycle=\(keyValue);" +
            "configurationMissing=\(configurationMissing);" +
            "setupIssue=\(setupIssueValue);operationError=\(operationError)"
        let observationAttachment = XCTAttachment(string: observation)
        observationAttachment.name = "CloudKitDevelopment transport boundary"
        observationAttachment.lifetime = .keepAlways
        add(observationAttachment)
        XCTAssertTrue(
            !keysOff.contains(keyValue) || configurationMissing || setupIssueExists ||
                operationError,
            "The real CloudKitDevelopment activation neither settled nor exposed an error. " +
                observation
        )

        let activationBlocked = configurationMissing || setupIssueExists
        if activationBlocked {
            XCTAssertFalse(
                app.buttons["settings.sync.now"].isEnabled,
                "A failed real transport activation must not enable manual Sync. \(observation)"
            )
            if setupIssueExists {
                XCTAssertFalse(
                    setupIssueValue.isEmpty,
                    "A typed setup issue must publish its bounded evidence value."
                )
            }
        } else {
            XCTAssertTrue(
                app.buttons["settings.sync.now"].isEnabled,
                "An active entitled transport must expose manual Sync. \(observation)"
            )
        }

        attachScreenshot(named: "01-cloudkit-development-transport-boundary", of: app)
        setSwitch(toggle, enabled: false)
        XCTAssertEqual(toggle.value as? String, "0")
        attachScreenshot(named: "02-cloudkit-development-opt-out", of: app)
    }

    @MainActor
    func testDeviceRevocationConfirmsScopeAndRemovesRemoteTarget() throws {
        let app = launchExactCandidate(arguments: [
            "-AhoiUITestFixture",
            "-AhoiUITestDeviceRevocation",
        ])

        openSettings(in: app)
        let removeFixtureMac = app.buttons[
            "settings.devices.remove.72000000-0000-4000-8000-000000000002"
        ]
        reveal(removeFixtureMac, in: app)
        XCTAssertTrue(
            removeFixtureMac.isHittable,
            "The deterministic Mac fixture must expose an explicit revoke action."
        )
        removeFixtureMac.tap()

        let warning = localizedStaticText(
            in: app,
            labels: [
                "Fixture Mac will disappear from synced devices and remote-command targets. This does not rotate the shared encrypted payload key.",
                "Fixture Mac verschwindet aus synchronisierten Geräten und Fernbefehlszielen. Der gemeinsame verschlüsselte Nutzdaten-Schlüssel wird dadurch nicht gewechselt.",
            ]
        )
        XCTAssertTrue(
            warning.waitForExistence(timeout: 3),
            "Confirmation must distinguish device removal from payload-key rotation."
        )

        let identifiedConfirmation = app.buttons.matching(
            identifier: "settings.devices.remove.confirm"
        ).firstMatch
        let labeledConfirmation = localizedButton(
            in: app,
            labels: ["Revoke and remove", "Widerrufen und entfernen"]
        )
        let confirmation = identifiedConfirmation.waitForExistence(timeout: 1)
            ? identifiedConfirmation
            : labeledConfirmation
        XCTAssertTrue(confirmation.waitForExistence(timeout: 2))
        confirmation.tap()

        XCTAssertTrue(
            removeFixtureMac.waitForNonExistence(timeout: 4),
            "A revoked device must disappear from actionable settings rows."
        )
        XCTAssertFalse(
            app.buttons[
                "settings.devices.remove.72000000-0000-4000-8000-000000000002"
            ].exists,
            "The revoked Mac must no longer be exposed as a remote-command target action."
        )

        let cryptographicLimit = localizedStaticText(
            in: app,
            labels: [
                "Removing a device stops Ahoi Sync and remote-command targeting from current records. Because the encrypted payload key is currently shared, this is not complete per-device cryptographic isolation.",
                "Das Entfernen stoppt Ahoi Sync und Fernbefehle für das Gerät in den aktuellen Datensätzen. Da der verschlüsselte Nutzdaten-Schlüssel derzeit geteilt wird, ist dies noch keine vollständige kryptografische Isolierung pro Gerät.",
            ]
        )
        reveal(cryptographicLimit, in: app)
        XCTAssertTrue(
            cryptographicLimit.exists,
            "The honest shared-key isolation limit must remain visible after revocation."
        )
    }

    @MainActor
    func openSettings(in app: XCUIApplication) {
        XCTAssertTrue(app.buttons["browser.more"].waitForExistence(timeout: 8))
        app.buttons["browser.more"].tap()
        let settings = app.buttons["browser.actions.settings"]
        // The actions sheet is a lazy list. With the extra action rows of a
        // loaded private page the settings row existed after one swipe but
        // still lay below the fold on the iPad (ziel-ipad-1, 12 Nov 2026):
        // scroll until the row answers hit testing, then tap it once.
        XCTAssertTrue(
            revealInLazySheet(settings, in: app),
            "The settings action must be reachable in the actions sheet."
        )
        settings.tap()
    }

    /// Since the sync setup issues were classified, a provider-free DebugLocal
    /// build with sync enabled reports `staticConfiguration` ("Setup required")
    /// instead of the older generic "Local only". Nothing leaves the device;
    /// the footer `settings.sync.configuration-missing` names the cause.
    private static let providerFreeSyncStates = [
        "Setup required", "Einrichtung erforderlich",
    ]

    @MainActor
    private func waitForCondition(timeout: TimeInterval, _ condition: () -> Bool) -> Bool {
        let deadline = Date().addingTimeInterval(timeout)
        repeat {
            if condition() { return true }
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        } while Date() < deadline
        return condition()
    }

    @MainActor
    private func setSwitch(
        _ toggle: XCUIElement,
        enabled: Bool,
        file: StaticString = #filePath,
        line: UInt = #line
    ) {
        let expectedValue = enabled ? "1" : "0"
        guard (toggle.value as? String) != expectedValue else { return }
        guard waitForHittable(toggle, timeout: 3) else {
            XCTFail("The sync opt-in switch is not visible and actionable.", file: file, line: line)
            return
        }

        // One tap on the switch control itself; a second attempt would hide a
        // swallowed tap. A SwiftUI Toggle reports its whole row as the switch
        // element, and only the trailing control toggles: the row centre
        // (`tap()`) did nothing on the iPad (ziel-ipad-1, 12 Nov 2026), and a
        // trailing fraction of the row leaves the control on a wide row. The
        // control keeps its size on every device, so the point is measured in
        // points from the row's trailing edge.
        let predicate = NSPredicate(format: "value == %@", expectedValue)
        toggle.coordinate(withNormalizedOffset: CGVector(dx: 1, dy: 0.5))
            .withOffset(CGVector(dx: -30, dy: 0))
            .tap()
        let expectation = XCTNSPredicateExpectation(predicate: predicate, object: toggle)
        XCTAssertEqual(
            XCTWaiter.wait(for: [expectation], timeout: 3),
            .completed,
            "The sync opt-in switch did not reach the requested state. Row frame: \(toggle.frame)",
            file: file,
            line: line
        )
    }

    @MainActor
    private func reveal(
        _ element: XCUIElement,
        in app: XCUIApplication,
        maximumSwipes: Int = 7
    ) {
        for _ in 0..<maximumSwipes {
            if element.waitForExistence(timeout: 1), element.isHittable { return }
            app.swipeUp()
        }
    }

    @MainActor
    func revealSyncToggle(_ toggle: XCUIElement, in app: XCUIApplication) {
        let form = app.descendants(matching: .any)["settings.form"]
        XCTAssertTrue(form.waitForExistence(timeout: 3))
        // The settings form is lazy: a row below the fold is not in the
        // accessibility tree at all, and reading `frame` of an unresolved
        // element fails the test. Scroll until the row exists. "Reachable"
        // means the switch answers hit testing and lies in the visible part
        // of the form; on iPad the form frame can end exactly at the row's
        // edge, so an inset form frame never contains the row.
        let window = app.windows.firstMatch.frame.insetBy(dx: 0, dy: 8)
        // The visible part of the form, with one point for frame rounding.
        // The form runs on under the sheet's bar, which takes the touches
        // there while a row beneath it still answers hit testing (a tap on a
        // switch under the bar did nothing, voll-ipad-5, 13 Nov 2026): the
        // part down to just below "Done" does not count as visible.
        let done = app.buttons["settings.done"]
        func visibleForm() -> CGRect {
            var visible = form.frame.intersection(window)
            if done.exists {
                let top = done.frame.maxY + 16
                if top > visible.minY, top < visible.maxY {
                    visible = CGRect(
                        x: visible.minX, y: top,
                        width: visible.width, height: visible.maxY - top
                    )
                }
            }
            return visible.insetBy(dx: -1, dy: -1)
        }
        // Drags the form by `travel` points and holds at the end, so no
        // inertia carries the rows on. Starts on the leading label column,
        // away from the switches.
        func drag(by travel: CGFloat) {
            let visible = visibleForm()
            let start = app.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(
                dx: visible.minX + visible.width * 0.25,
                dy: visible.midY
            ))
            start.press(
                forDuration: 0.05,
                thenDragTo: start.withOffset(CGVector(dx: 0, dy: travel)),
                withVelocity: .slow,
                thenHoldForDuration: 0.3
            )
        }
        // A fling (`swipeUp`) carried a row from below the fold to under the
        // sheet's bar on the iPad (voll-ipad-5, 13 Nov 2026). Half the visible
        // form per step cannot move a row that just entered past the top.
        func scrollStep() { drag(by: -visibleForm().height / 2) }
        for _ in 0..<12 {
            guard toggle.exists else {
                scrollStep()
                continue
            }
            let visible = visibleForm()
            let frame = toggle.frame
            if toggle.isHittable, visible.contains(frame) { return }
            // The row is materialised but cut by an edge of the visible form.
            // A full swipe overshoots: eight of them pushed a row that was
            // already partly visible out of the form on the iPad (ziel-ipad-1,
            // 12 Nov 2026). Drag by the missing distance instead, in either
            // direction.
            let below = frame.maxY - visible.maxY
            let above = visible.minY - frame.minY
            guard below > 0 || above > 0 else {
                scrollStep()
                continue
            }
            // The margin also covers the pan recognizer's start threshold.
            drag(by: below > 0 ? -(below + 24) : above + 24)
        }
        XCTAssertTrue(
            toggle.exists && toggle.isHittable && visibleForm().contains(toggle.frame),
            "The settings row must be reachable and fully visible in the form before interaction. "
                + "Row: \(toggle.exists ? toggle.frame : .null), visible form: \(visibleForm())"
        )
    }

    @MainActor
    private func localizedStaticText(
        in app: XCUIApplication,
        labels: [String]
    ) -> XCUIElement {
        app.staticTexts.matching(
            NSPredicate(format: "label IN %@", labels)
        ).firstMatch
    }

    @MainActor
    private func localizedButton(
        in app: XCUIApplication,
        labels: [String]
    ) -> XCUIElement {
        app.buttons.matching(
            NSPredicate(format: "label IN %@", labels)
        ).firstMatch
    }

    /// Lazy sheet lists only materialize rows near the viewport.
    @MainActor
    private func revealInLazySheet(_ element: XCUIElement, in app: XCUIApplication) -> Bool {
        if element.waitForExistence(timeout: 2), element.isHittable { return true }
        for _ in 0..<4 {
            app.swipeUp()
            if element.waitForExistence(timeout: 1), element.isHittable { return true }
        }
        return false
    }

    /// A background UI runner cannot read another app's pasteboard. Exercise
    /// the user's native Paste action in Ahoi, then cancel without navigating.
    @MainActor
    private func assertCopiedTextPastesThroughAddressEditor(
        _ expected: String, screenshotName: String, in app: XCUIApplication
    ) {
        let done = app.buttons["browser.actions.done"]
        XCTAssertTrue(waitForHittable(done, timeout: 5))
        done.tap()
        XCTAssertTrue(done.waitForNonExistence(timeout: 5))

        // The existing loaded-page address control can report false hittability;
        // the presented editor and its native clear action prove the tap landed.
        let address = app.buttons["browser.address"]
        XCTAssertTrue(address.waitForExistence(timeout: 5))
        address.tap()
        let field = app.textFields["browser.address.field"]
        XCTAssertTrue(waitForHittable(field, timeout: 5))
        clearAddressEditor(field, in: app)
        field.press(forDuration: 1.1)
        let labels = NSPredicate(format: "label IN %@", ["Paste", "Einsetzen", "Einfügen"])
        let menuItem = app.menuItems.matching(labels).firstMatch
        let paste = menuItem.waitForExistence(timeout: 2)
            ? menuItem : app.buttons.matching(labels).firstMatch
        XCTAssertTrue(waitForHittable(paste, timeout: 5), "The native Paste action must be visible.")
        paste.tap()
        let pasted = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", expected), object: field
        )
        XCTAssertEqual(XCTWaiter.wait(for: [pasted], timeout: 5), .completed)
        XCTAssertEqual(field.value as? String, expected)
        attachScreenshot(named: screenshotName, of: app)

        let cancel = localizedButton(in: app, labels: ["Cancel", "Abbrechen"])
        XCTAssertTrue(waitForHittable(cancel, timeout: 5))
        cancel.tap()
        XCTAssertTrue(field.waitForNonExistence(timeout: 5))
        XCTAssertTrue(app.webViews.staticTexts["Ahoi fixture page"].waitForExistence(timeout: 5))
    }

    @MainActor
    func attachScreenshot(named name: String, of app: XCUIApplication) {
        let attachment = XCTAttachment(screenshot: app.screenshot())
        attachment.name = name
        attachment.lifetime = .keepAlways
        add(attachment)
    }
}
