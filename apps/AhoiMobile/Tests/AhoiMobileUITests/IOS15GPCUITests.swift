import Foundation
import XCTest

final class IOS15GPCUITests: MobileBrowserRealE2ETestCase {
    @MainActor
    func testDeviceOptInAndOptOutReachJavaScriptFramesAndRequestHeaders() async throws {
        guard #available(iOS 27.0, *) else {
            throw XCTSkip("The public WebKit GPC navigation API requires iOS 27.")
        }
        let fixture = try await requireReachableFixture()
        let app = coldLaunchApplication()
        openSettings(in: app)
        XCTAssertTrue(MobileUIAcceptanceContract.waitForSwitch(
            app.switches["settings.privacy.gpc"], toEqual: false, timeout: 3
        ), "A fresh test installation must leave GPC off until the user opts in.")
        closeSettings(in: app)

        for (stage, enabled) in [("default", false), ("opt-in", true), ("opt-out", false)] {
            if stage != "default" { setGPC(enabled, in: app) }
            // A unique public query-key name binds receipts to this exact load,
            // without resetting a shared fixture or accepting an earlier run.
            let key = "ios15-gpc-\(stage)-\(UUID().uuidString.lowercased())"
            navigate(to: fixture.url(path: "/injection?\(key)=1"), in: app)
            observePageGPC(enabled: enabled, in: app)
            try await assertMainResourceGPC(enabled, queryKey: key, fixture: fixture)
            let attachment = XCTAttachment(screenshot: app.screenshot())
            attachment.name = "ios15-gpc-\(stage)"
            attachment.lifetime = .keepAlways
            add(attachment)
        }
    }

    @MainActor
    private func openSettings(in app: XCUIApplication) {
        app.buttons["browser.more"].tap()
        let list = app.descendants(matching: .any)["browser.actions.list"]
        XCTAssertTrue(list.waitForExistence(timeout: 4))
        let settings = app.buttons["browser.actions.settings"]
        reveal(settings, in: list)
        settings.tap()
        let form = app.descendants(matching: .any)["settings.form"]
        XCTAssertTrue(form.waitForExistence(timeout: 4))
        reveal(app.switches["settings.privacy.gpc"], in: form)
    }

    @MainActor
    private func closeSettings(in app: XCUIApplication) {
        app.buttons["settings.done"].tap()
        XCTAssertTrue(app.descendants(matching: .any)["settings.form"].waitForNonExistence(timeout: 4))
    }

    @MainActor
    private func setGPC(_ enabled: Bool, in app: XCUIApplication) {
        openSettings(in: app)
        let toggle = app.switches["settings.privacy.gpc"]
        XCTAssertEqual(MobileUIAcceptanceContract.switchIsOn(toggle), !enabled)
        let before = XCTAttachment(screenshot: app.screenshot())
        before.name = "ios15-gpc-settings-before-\(enabled ? "on" : "off")"
        before.lifetime = .keepAlways
        add(before)
        guard waitForHittable(toggle, timeout: 3) else {
            XCTFail("The native GPC switch must be visibly actionable.")
            return
        }
        let frame = toggle.frame
        guard !frame.isNull, !frame.isEmpty,
              [frame.minX, frame.minY, frame.width, frame.height].allSatisfy({ $0.isFinite }),
              app.frame.contains(frame) else {
            XCTFail("The native GPC switch must have a finite, visible frame.")
            return
        }
        // Existing native switch convention: tap the trailing track, not its row label.
        toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.92, dy: 0.5)).tap()
        let after = XCTAttachment(screenshot: app.screenshot())
        after.name = "ios15-gpc-settings-after-\(enabled ? "on" : "off")"
        after.lifetime = .keepAlways
        add(after)
        XCTAssertTrue(MobileUIAcceptanceContract.waitForSwitch(toggle, toEqual: enabled, timeout: 3))
        closeSettings(in: app)
    }

    @MainActor
    private func observePageGPC(enabled: Bool, in app: XCUIApplication) {
        let web = app.webViews.firstMatch
        XCTAssertTrue(web.staticTexts["CSS, LESS, SASS and JavaScript injection controls"]
            .waitForExistence(timeout: 8))
        let input = web.textViews["JavaScript"]
        reveal(input, in: web)
        input.tap()
        input.typeKey("a", modifierFlags: .command)
        // The existing fixture's visible Apply control runs this observation.
        // It never sets navigator properties, headers or feature flags. The
        // disabled signal may be false or absent; an enabled signal must be true.
        let script = """
        let f=document.createElement('iframe');f.src='/privacy/echo';f.onload=async()=>{let t=document.querySelector('#injection-target');t.textContent='GPC:'+JSON.stringify([navigator.globalPrivacyControl===true,f.contentWindow.navigator.globalPrivacyControl===true,JSON.parse(f.contentDocument.body.innerText).gpc,(await(await fetch('/privacy/echo',{cache:'no-store'})).json()).gpc]);document.activeElement.blur();t.scrollIntoView()};document.body.append(f)
        """
        input.typeText(script)
        let entered = XCTNSPredicateExpectation(
            predicate: NSPredicate(format: "value == %@", script), object: input
        )
        if XCTWaiter.wait(for: [entered], timeout: 3) != .completed {
            let mismatch = XCTAttachment(string: input.value as? String ?? "<missing>")
            mismatch.name = "ios15-gpc-first-native-input-mismatch"
            mismatch.lifetime = .keepAlways
            add(mismatch)
            guard waitForHittable(input, timeout: 3) else {
                XCTFail("The native textarea must remain actionable for its single re-entry.")
                return
            }
            input.tap()
            input.typeKey("a", modifierFlags: .command)
            input.typeText(XCUIKeyboardKey.delete.rawValue)
            let cleared = XCTNSPredicateExpectation(
                predicate: NSPredicate(format: "value == %@", ""), object: input
            )
            guard XCTWaiter.wait(for: [cleared], timeout: 3) == .completed else {
                XCTFail("Native select-all/delete must clear the textarea before re-entry.")
                return
            }
            // Same bounded chunk/prefix convention as enterExactAddress. One
            // native re-entry only; a further lost character fails before Apply.
            var consumed = ""
            var start = script.startIndex
            while start < script.endIndex {
                var end = script.index(start, offsetBy: 10, limitedBy: script.endIndex) ?? script.endIndex
                var probe = script.index(after: start)
                while probe < end {
                    if script[probe] == script[script.index(before: probe)] {
                        end = probe
                        break
                    }
                    probe = script.index(after: probe)
                }
                let chunk = String(script[start..<end])
                input.typeText(chunk)
                consumed += chunk
                let prefix = XCTNSPredicateExpectation(
                    predicate: NSPredicate(format: "value == %@", consumed), object: input
                )
                guard XCTWaiter.wait(for: [prefix], timeout: 3) == .completed else {
                    XCTFail("The single native re-entry lost input before the full script was entered.")
                    return
                }
                start = end
            }
        }
        XCTAssertEqual(input.value as? String, script, "Observe only after the exact script was entered.")
        let apply = web.buttons["Apply JavaScript control"]
        reveal(apply, in: web)
        apply.tap()
        let bit = enabled ? "true" : "false"
        XCTAssertTrue(web.staticTexts["GPC:[\(bit),\(bit),\(bit),\(bit)]"]
            .waitForExistence(timeout: 8),
            "Main/frame JavaScript and frame/fetch HTTP headers must agree with the native setting.")
    }

    @MainActor
    private func assertMainResourceGPC(
        _ enabled: Bool, queryKey: String, fixture: FixtureContext
    ) async throws {
        var request = URLRequest(url: fixture.url(path: "/__fixture/receipts"))
        request.cachePolicy = .reloadIgnoringLocalCacheData
        request.timeoutInterval = 3
        let (data, response) = try await URLSession.shared.data(for: request)
        XCTAssertEqual((response as? HTTPURLResponse)?.statusCode, 200)
        let payload = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
        let receipts = try XCTUnwrap(payload["receipts"] as? [[String: Any]])
        let loads = receipts.filter {
            $0["path"] as? String == "/injection" &&
                ($0["queryKeys"] as? [String])?.contains(queryKey) == true &&
                $0["method"] as? String == "GET" && $0["status"] as? Int == 200
        }
        XCTAssertFalse(loads.isEmpty, "The fixture must attest the actual browser main-resource load.")
        for load in loads {
            let signals = try XCTUnwrap(load["requestSignals"] as? [String: Any])
            XCTAssertEqual(signals["gpc"] as? Bool, enabled,
                "The browser's main-resource Sec-GPC signal must match the native setting.")
        }
        let attachment = XCTAttachment(data: data, uniformTypeIdentifier: "public.json")
        attachment.name = "ios15-gpc-main-resource-receipts"
        attachment.lifetime = .keepAlways
        add(attachment)
    }

    @MainActor
    private func reveal(_ element: XCUIElement, in container: XCUIElement) {
        for _ in 0..<10 {
            if element.exists && element.isHittable { return }
            container.swipeUp()
        }
        XCTAssertTrue(waitForHittable(element, timeout: 3))
    }
}
