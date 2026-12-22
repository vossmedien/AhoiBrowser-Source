import AhoiCloudKitSpike
import Foundation
import XCTest
@testable import AhoiMobileCore

@MainActor
final class MobileTabOrganizationTests: XCTestCase {
    private var defaults: UserDefaults!
    private var suiteName = ""

    override func setUp() async throws {
        suiteName = "MobileTabOrganizationTests." + UUID().uuidString
        defaults = UserDefaults(suiteName: suiteName)
    }

    override func tearDown() async throws {
        defaults.removePersistentDomain(forName: suiteName)
    }

    func testDuplicateReviewNormalizesWWWAndFragmentButExcludesPrivateTabs() {
        let first = MobileTabRecord(title: "First", url: "https://www.example.test/path#one")
        let second = MobileTabRecord(title: "Second", url: "https://example.test/path#two")
        let privateTab = MobileTabRecord(title: "Private", url: "https://example.test/path",
                                         mode: .privateBrowsing)

        let groups = MobileTabOrganization.duplicateGroups(in: [first, second, privateTab])

        XCTAssertEqual(groups.map { Set($0.map(\.id)) }, [Set([first.id, second.id])])
    }

    func testSnoozePersistsOnlyNormalTabIdentityAndCanBeRestored() throws {
        let store = MobileTabSnoozeStore(defaults: defaults)
        let normal = MobileTabRecord(url: "https://example.test/")
        let privateTab = MobileTabRecord(url: "https://private.test/", mode: .privateBrowsing)
        let later = Date().addingTimeInterval(3_600)

        store.snooze(normal, until: later)
        store.snooze(privateTab, until: later)

        XCTAssertEqual(try XCTUnwrap(store.date(for: normal.id)).timeIntervalSince1970, later.timeIntervalSince1970,
                       accuracy: 0.001)
        XCTAssertNil(store.date(for: privateTab.id))
        XCTAssertFalse(defaults.dictionary(forKey: MobileTabSnoozeStore.defaultsKey)?
            .keys.contains(where: { $0.contains("private.test") }) ?? false)
        store.restore(normal.id)
        XCTAssertNil(store.date(for: normal.id))
    }

    func testProjectSessionStoresOnlyNormalWebURLs() {
        let store = MobileProjectSessionStore(defaults: defaults)
        let normal = MobileTabRecord(url: "https://example.test/work")
        let privateTab = MobileTabRecord(url: "https://private.test/", mode: .privateBrowsing)
        let empty = MobileTabRecord()

        XCTAssertTrue(store.save(name: "Relaunch", tabs: [normal, privateTab, empty], isSeparated: { _ in false }))
        XCTAssertEqual(store.sessions.count, 1)
        XCTAssertEqual(store.sessions[0].tabs.map(\.url), ["https://example.test/work"])
    }

    func testSessionPreservesExactTargetAndNeverEvictsOtherProjects() {
        let store = MobileProjectSessionStore(defaults: defaults)
        let id = WorkspaceID()
        let original = "https://www.example.test/work?q=1#item"
        let tabs = [MobileTabRecord(url: original),
                    MobileTabRecord(workspaceID: id, url: "https://isolated.test/"),
                    MobileTabRecord(url: "https://user:pass@example.test/")]
        for n in 1...20 {
            XCTAssertTrue(store.save(name: "Set \(n)", tabs: tabs, isSeparated: { $0 == id }))
        }
        let saved = store.sessions
        XCTAssertEqual(saved.first?.tabs.map(\.url), [original])
        XCTAssertFalse(store.save(name: "Overflow", tabs: tabs, isSeparated: { $0 == id }))
        XCTAssertEqual(MobileProjectSessionStore(defaults: defaults).sessions, saved)
    }
}
