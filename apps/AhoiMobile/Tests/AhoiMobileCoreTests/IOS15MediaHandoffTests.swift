import XCTest
import WebKit
import AhoiCloudKitSpike
@testable import AhoiMobileCore

final class IOS15MediaHandoffTests: XCTestCase {
    @MainActor
    func testCapturePreservesSourceAndOnlyHandsOffTheWebAddress() async throws {
        let (browser, page, tabID) = try await loadedSource()
        let before = try await page.callJavaScript("return document.body.innerHTML + '|' + history.length + '|' + scrollY;") as? String
        let request = try XCTUnwrap(MobileMediaHandoffRequest(browser: browser))
        XCTAssertFalse(request.isPrivate)
        XCTAssertEqual(request.validatedURL(in: browser), page.url)
        XCTAssertEqual(browser.selectedTabID, tabID)
        XCTAssertEqual(browser.tabs.count, 1)
        XCTAssertTrue(browser.selectedPage === page)
        let after = try await page.callJavaScript("return document.body.innerHTML + '|' + history.length + '|' + scrollY;") as? String
        XCTAssertNotNil(before)
        XCTAssertEqual(before, after)
        XCTAssertEqual(MobilePageLink.safeURL(URL(string: "https://user:secret@example.test/watch?v=1")),
                       URL(string: "https://example.test/watch?v=1"))
        XCTAssertNil(MobilePageLink.safeURL(URL(string: "file:///private/media")))
        XCTAssertNil(MobilePageLink.safeURL(URL(string: "javascript:alert(1)")))
    }

    @MainActor
    func testPrivateSourceIsExplicitAndClosedSourceCannotActivate() async throws {
        let (browser, page, tabID) = try await loadedSource(mode: .privateBrowsing)
        let request = try XCTUnwrap(MobileMediaHandoffRequest(browser: browser))
        XCTAssertTrue(request.isPrivate)
        XCTAssertEqual(request.validatedURL(in: browser), page.url)
        browser.close(tabID)
        XCTAssertNil(request.validatedURL(in: browser))
    }

    @MainActor
    func testDelayedActivationRejectsSourceSelectionAndDocumentChanges() async throws {
        let (browser, page, tabID) = try await loadedSource()
        let request = try XCTUnwrap(MobileMediaHandoffRequest(browser: browser))
        let other = browser.createTab()
        XCTAssertNil(request.validatedURL(in: browser))
        browser.select(tabID)
        XCTAssertNotNil(request.validatedURL(in: browser))
        // A same-URL reload/rebound observer must invalidate the earlier request.
        browser.observeNavigations(of: page, tabID: tabID)
        XCTAssertNil(request.validatedURL(in: browser))
        browser.close(other)
    }

    @MainActor
    func testWorkspaceAndPageIdentityCannotChangeBehindConfirmation() async throws {
        let (browser, page, tabID) = try await loadedSource()
        let request = try XCTUnwrap(MobileMediaHandoffRequest(browser: browser))
        browser.moveTab(tabID, to: WorkspaceID(rawValue: UUID()))
        XCTAssertNil(request.validatedURL(in: browser))
        let currentRequest = try XCTUnwrap(MobileMediaHandoffRequest(browser: browser))
        browser.pages[tabID] = WebPage()
        XCTAssertNil(currentRequest.validatedURL(in: browser))
        browser.pages[tabID] = page
    }

    @MainActor
    private func loadedSource(
        mode: MobileBrowsingMode = .normal
    ) async throws -> (MobileBrowserController, WebPage, UUID) {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let tabID = browser.createTab(mode: mode)
        let page = try XCTUnwrap(browser.page(for: tabID, createIfBlank: true))
        let url = try XCTUnwrap(URL(string: "https://media.example.test/watch?v=ios15"))
        page.load(simulatedRequest: URLRequest(url: url), responseHTML:
            "<title>Media source</title><p id='ready'>Source preserved</p><input value='draft'>")
        for _ in 0..<400 {
            if !page.isLoading, page.url == url,
               let ready = try? await page.callJavaScript("return document.getElementById('ready') !== null;"),
               ready as? Bool == true { return (browser, page, tabID) }
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTFail("The local media source must finish loading.")
        throw URLError(.timedOut)
    }
}
