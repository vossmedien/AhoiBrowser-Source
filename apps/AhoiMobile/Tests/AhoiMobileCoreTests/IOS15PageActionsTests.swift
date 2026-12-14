import XCTest
import WebKit
import AhoiCloudKitSpike
@testable import AhoiMobileCore

/// Lead integrates this file into the existing app-hosted core target.
final class IOS15PageActionsTests: XCTestCase {
    func testCopiedAndSharedLinksLoseTrackingParameters() throws {
        let clean = { (text: String) throws -> String in
            let url = try XCTUnwrap(URL(string: text))
            return MobilePageLink.withoutTrackingParameters(url).absoluteString
        }
        XCTAssertEqual(
            try clean("https://example.test/a?utm_source=news&id=7&fbclid=abc#section"),
            "https://example.test/a?id=7#section"
        )
        XCTAssertEqual(try clean("https://example.test/a?UTM_Source=news&fbclid=abc"), "https://example.test/a")
        // Order, encoding and unrelated parameters stay as typed.
        XCTAssertEqual(
            try clean("https://example.test/?q=a%20b&gclid=1&utm_sourcex=1&&x"),
            "https://example.test/?q=a%20b&utm_sourcex=1&&x"
        )
        XCTAssertEqual(try clean("https://example.test/a?id=7"), "https://example.test/a?id=7")
        XCTAssertEqual(try clean("mailto:a@example.test?utm_source=x"), "mailto:a@example.test?utm_source=x")
    }

    /// One list for Mac and iPhone: a parameter added on the desktop fails here.
    func testTrackingParametersMatchTheDesktopList() throws {
        // Tests run on the Mac host, so the repository file is readable directly.
        var url = URL(fileURLWithPath: #filePath)
        for _ in 0..<5 { url.deleteLastPathComponent() }
        url.appendPathComponent("overlay/chromium/src/ahoi/browser/privacy/privacy_mode_service.cc")
        let source = try String(contentsOf: url, encoding: .utf8)
        let start = try XCTUnwrap(source.range(of: "kTrackingParameters = "))
        let end = try XCTUnwrap(source.range(of: "});", range: start.upperBound..<source.endIndex))
        let desktop = source[start.upperBound..<end.lowerBound].split(separator: "\"")
            .enumerated().filter { $0.offset % 2 == 1 }.map { String($0.element) }
        XCTAssertFalse(desktop.isEmpty)
        XCTAssertEqual(Set(desktop), MobilePageLink.trackingParameters)
        XCTAssertEqual(desktop.count, MobilePageLink.trackingParameters.count)
    }

    @MainActor
    func testReaderDoesNotCopyNestedDraftsOrChangeTheLiveDocument() async throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        browser.loadUITestFixture()
        let page = try XCTUnwrap(browser.selectedPage)
        let tabID = browser.selectedTabID
        try await waitForFixture(page)
        _ = try await page.callJavaScript(#"""
        const article = document.querySelector('article');
        article.insertAdjacentHTML('beforeend', `
          <p>Published context <span contenteditable="true">IOS15_SECRET_EDITABLE_DRAFT</span></p>
          <p>Published context <textarea>IOS15_SECRET_TEXTAREA_DRAFT</textarea></p>
          <p>Published context <select><option>IOS15_SECRET_SELECT_DRAFT</option></select></p>
          <p>Published context <input value="IOS15_SECRET_INPUT_DRAFT"></p>
        `);
        window.scrollTo(0, 200);
        """#)
        var scrollReady = false
        for _ in 0..<400 {
            if try await page.callJavaScript("return window.scrollY === 200;") as? Bool == true {
                scrollReady = true
                break
            }
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTAssertTrue(scrollReady, "The fixture scroll must settle before the Reader snapshot.")
        guard scrollReady else { throw URLError(.timedOut) }
        let snapshotScript = #"""
        return JSON.stringify({
          html: document.body.innerHTML,
          scroll: scrollY, history: history.length, url: location.href,
          draft: document.querySelector('[contenteditable]').innerText
        });
        """#
        let before = try await page.callJavaScript(snapshotScript) as? String
        let result = await browser.selectedReaderArticle()
        let article = try XCTUnwrap(result)
        let text = article.paragraphs.joined(separator: "\n")
        XCTAssertTrue(text.contains("The first paragraph is ordinary visible prose"))
        XCTAssertFalse(text.contains("IOS15_SECRET_"))
        let after = try await page.callJavaScript(snapshotScript) as? String
        XCTAssertNotNil(before)
        XCTAssertEqual(before, after, "Reader must not rewrite the page, history, scroll, or drafts.")
        XCTAssertEqual(browser.selectedTabID, tabID)
        XCTAssertTrue(browser.selectedPage === page)
    }

    @MainActor
    func testExternalActivationPreservesAnEmptySeparatedWorkspace() async throws {
        let workspaceID = UUID()
        let registry = MobileSeparatedWorkspaceDataStores.webKit(
            idStore: InMemorySeparatedWorkspaceIDStore([workspaceID])
        )
        let browser = MobileBrowserController(
            store: InMemoryMobileBrowserSessionStore(),
            separatedWorkspaceDataStores: registry
        )
        browser.didLoad = true
        let sourceID = browser.createTab(workspaceID: WorkspaceID(rawValue: workspaceID))
        let sourcePage = try XCTUnwrap(browser.page(for: sourceID, createIfBlank: true))
        let incoming = try XCTUnwrap(URL(string: "https://external.example.test/ios15"))
        browser.handleExternalURL(incoming)
        XCTAssertNotEqual(browser.selectedTabID, sourceID)
        XCTAssertEqual(browser.tabs.count, 2)
        XCTAssertNil(browser.tabs.first { $0.id == sourceID }?.url)
        XCTAssertTrue(browser.pages[sourceID] === sourcePage)
        XCTAssertNil(browser.selectedTab?.workspaceID)
        XCTAssertEqual(browser.selectedTab?.mode, .normal)
        XCTAssertEqual(browser.selectedTab?.url, incoming.absoluteString)
        XCTAssertTrue(browser.websiteDataStores[browser.selectedTabID!] === browser.normalWebsiteDataStore)
        browser.handleExternalURL(incoming)
        XCTAssertEqual(browser.tabs.count, 2, "Redelivery still opens exactly once.")
        browser.close(sourceID)
        try await registry.removeDataStore(for: workspaceID)
    }

    @MainActor
    func testExternalActivationStillReusesAnOrdinaryBlankTab() throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        browser.didLoad = true
        let sourceID = browser.createTab()
        let incoming = try XCTUnwrap(URL(string: "https://external.example.test/blank"))
        browser.handleExternalURL(incoming)
        XCTAssertEqual(browser.selectedTabID, sourceID)
        XCTAssertEqual(browser.tabs.count, 1)
        XCTAssertEqual(browser.selectedTab?.url, incoming.absoluteString)
    }

    @MainActor
    func testExternalActivationDoesNotOverwriteALivePageWithLaggingMetadata() async throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        browser.loadUITestFixture()
        browser.didLoad = true
        let sourceID = try XCTUnwrap(browser.selectedTabID)
        let page = try XCTUnwrap(browser.selectedPage)
        try await waitForFixture(page)
        let originalURL = page.url
        let index = try XCTUnwrap(browser.tabs.firstIndex { $0.id == sourceID })
        browser.tabs[index].url = nil
        browser.handleExternalURL(try XCTUnwrap(URL(string: "https://external.example.test/live")))
        XCTAssertEqual(browser.tabs.count, 2)
        XCTAssertTrue(browser.pages[sourceID] === page)
        XCTAssertEqual(page.url, originalURL)
        XCTAssertNotEqual(browser.selectedTabID, sourceID)
    }

    @MainActor
    func testExternalConfirmationRejectsAStaleSourceAndPreservesANewerRequest() throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let sourceID = browser.createTab()
        let oldRequest = MobilePendingExternalOpen(
            url: try XCTUnwrap(URL(string: "mailto:ios15@example.test")),
            origin: "https://example.test", sourceTabID: sourceID
        )
        _ = browser.createTab()
        // Simulates a delayed source callback arriving after the selection cleanup.
        browser.pendingExternalOpen = oldRequest
        XCTAssertNil(browser.confirmPendingExternalOpen(requestID: oldRequest.id))
        XCTAssertNil(browser.pendingExternalOpen)
        let newRequest = MobilePendingExternalOpen(
            url: oldRequest.url, origin: oldRequest.origin,
            sourceTabID: try XCTUnwrap(browser.selectedTabID)
        )
        browser.pendingExternalOpen = newRequest
        browser.cancelPendingExternalOpen(requestID: oldRequest.id)
        XCTAssertNil(browser.confirmPendingExternalOpen(requestID: oldRequest.id))
        XCTAssertEqual(browser.pendingExternalOpen?.id, newRequest.id)
        XCTAssertEqual(browser.confirmPendingExternalOpen(requestID: newRequest.id), newRequest.url)
        XCTAssertNil(browser.confirmPendingExternalOpen(requestID: newRequest.id))
    }

    @MainActor
    private func waitForFixture(_ page: WebPage) async throws {
        for _ in 0..<400 {
            if !page.isLoading,
               let ready = try? await page.callJavaScript(
                   "return document.querySelector('article') !== null;"
               ), ready as? Bool == true { return }
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTFail("The existing local article fixture must finish rendering.")
        throw URLError(.timedOut)
    }
}
