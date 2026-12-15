import UIKit
import XCTest

// Sync opt-in and device-revocation journeys (split from
// AhoiMobileUITests.swift, source line budget).
extension AhoiMobileUITests {
    @MainActor
    func testDebugLocalSyncOptInStaysLocalAndFailClosed() throws {
        let app = launchExactCandidate(arguments: [])
        attachScreenshot(named: "01-normal-browser-before-sync", of: app)

        openSyncSettings(in: app)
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
        let form = app.descendants(matching: .any)["settings.sync.form"]
        for _ in 0..<4 where !configurationMissing.exists { form.swipeUp() }
        XCTAssertTrue(
            configurationMissing.waitForExistence(timeout: 3),
            "Provider-free DebugLocal must explain that enabled sync remains local-only."
        )
        leaveSettingsSubScreen(in: app)
        XCTAssertTrue(app.buttons["settings.done"].exists)
        attachScreenshot(named: "02-provider-free-sync-opt-in", of: app)

        app.buttons["settings.done"].tap()
        app.terminate()
        relaunchExactCandidate(app, arguments: [])

        openSyncSettings(in: app)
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
        openSyncSettings(in: app)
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

        openSyncSettings(in: app)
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
}
