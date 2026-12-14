import XCTest
@testable import AhoiMobileCore

/// #117 K7: Back on the first page of a link-opened tab returns to its opener.
final class MobileBackToOpenerTests: XCTestCase {
    @MainActor
    func testBackReturnsToTheOpenerOnlyWhileBothTabsAreOpen() {
        let opener = MobileTabRecord(title: "Opener")
        let opened = MobileTabRecord(title: "Opened by a link")
        let other = MobileTabRecord(title: "Other")
        let browser = MobileBrowserController()
        browser.tabs = [opener, opened, other]
        browser.openerTabIDs[opened.id] = opener.id

        browser.selectedTabID = opened.id
        XCTAssertEqual(browser.backReturnTarget, opener.id)
        browser.selectedTabID = opener.id
        XCTAssertNil(browser.backReturnTarget)

        // A saved page keeps its own history (K3).
        browser.selectedTabID = opened.id
        browser.tabs[1].isSaved = true
        XCTAssertNil(browser.backReturnTarget)
        browser.tabs[1].isSaved = false

        // Closing the opener ends the relationship.
        browser.close(opener.id, feedback: false)
        browser.selectedTabID = opened.id
        XCTAssertNil(browser.backReturnTarget)
        XCTAssertTrue(browser.openerTabIDs.isEmpty)
    }

    @MainActor
    func testClosingTheOpenedTabForgetsIt() {
        let opener = MobileTabRecord(title: "Opener")
        let opened = MobileTabRecord(title: "Opened by a link")
        let browser = MobileBrowserController()
        browser.tabs = [opener, opened]
        browser.openerTabIDs[opened.id] = opener.id
        browser.selectedTabID = opener.id
        browser.close(opened.id, feedback: false)
        XCTAssertTrue(browser.openerTabIDs.isEmpty)
        XCTAssertEqual(browser.selectedTabID, opener.id)
    }

    @MainActor
    func testOpenInNewTabRemembersItsOpenerOnlyBesideIt() throws {
        let browser = MobileBrowserController()
        let source = browser.createTab(mode: .normal)
        browser.selectedTabID = source
        let workspace = browser.tabs.first { $0.id == source }?.workspaceID
        func pending() throws -> MobilePendingLink {
            MobilePendingLink(
                url: try XCTUnwrap(URL(string: "https://example.test/next")),
                sourceTabID: source,
                sourceOrigin: "https://fixture.example.test",
                workspaceID: workspace,
                sourceMode: .normal
            )
        }

        browser.pendingLink = try pending()
        let opened = try XCTUnwrap(browser.openPendingLink())
        XCTAssertEqual(browser.openerTabIDs[opened], source)

        // A private tab is no way back to a normal one.
        browser.pendingLink = try pending()
        if let privateTab = browser.openPendingLink(mode: .privateBrowsing) {
            XCTAssertNil(browser.openerTabIDs[privateTab])
        }
    }
}
