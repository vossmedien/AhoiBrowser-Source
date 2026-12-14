import Foundation
import XCTest
import AhoiCloudKitSpike
@testable import AhoiMobileCore

/// SITEGROUPS T6: projection of local tabs, menu actions and persistence.
@MainActor
final class MobileSiteGroupStoreTests: XCTestCase {
    private var defaults: UserDefaults!
    private var suiteName = ""
    private let spaceA = WorkspaceID(rawValue: UUID())
    private let spaceB = WorkspaceID(rawValue: UUID())

    override func setUp() async throws {
        suiteName = "MobileSiteGroupStoreTests." + UUID().uuidString
        defaults = UserDefaults(suiteName: suiteName)
    }

    override func tearDown() async throws {
        defaults.removePersistentDomain(forName: suiteName)
    }

    private func tab(_ url: String, in space: WorkspaceID? = nil, saved: Bool = false,
                     mode: MobileBrowsingMode = .normal) -> MobileTabRecord {
        MobileTabRecord(workspaceID: space, url: url, isSaved: saved, mode: mode)
    }

    private func enabledStore() -> MobileSiteGroupStore {
        let store = MobileSiteGroupStore(defaults: defaults)
        store.setEnabled(true)
        return store
    }

    func testOffByDefaultAndBaseSetGroupsPerWorkspaceWhenEnabled() {
        let tabs = [
            tab("https://www.youtube.com/watch?v=1", in: spaceA),
            tab("https://example.org/", in: spaceA),
            tab("https://m.youtube.com/", in: spaceB),
            tab("https://chatgpt.com/", in: spaceA),
            tab("https://claude.ai/new", in: spaceA),
            tab("https://notyoutube.com/", in: spaceA),
        ]
        let off = MobileSiteGroupStore(defaults: defaults)
        XCTAssertEqual(off.project(tabs).groups, [])
        XCTAssertEqual(off.project(tabs).ungrouped, tabs)

        let projection = enabledStore().project(tabs)
        XCTAssertEqual(projection.groups.map(\.name), ["YouTube", "KI", "YouTube"])
        XCTAssertEqual(projection.groups.map { $0.tabs.map(\.id) },
                       [[tabs[0].id], [tabs[3].id, tabs[4].id], [tabs[2].id]])
        XCTAssertEqual(projection.ungrouped.map(\.id), [tabs[1].id, tabs[5].id])
        XCTAssertNotEqual(projection.groups[0].id, projection.groups[2].id, "SG-R1: one group per workspace")
    }

    func testSavedAndPrivateTabsAreNeverGrouped() {
        let store = enabledStore()
        let saved = [tab("https://www.youtube.com/a", in: spaceA, saved: true),
                     tab("https://www.youtube.com/b", in: spaceA)]
        XCTAssertEqual(store.project(saved).groups.map { $0.tabs.map(\.id) }, [[saved[1].id]])
        XCTAssertEqual(store.project(saved).ungrouped.map(\.id), [saved[0].id])

        let privateTabs = [tab("https://www.youtube.com/", mode: .privateBrowsing)]
        XCTAssertEqual(store.project(privateTabs).groups, [], "SG-P2")
        XCTAssertNil(store.ownGroupDomain(for: privateTabs[0]))
    }

    func testThresholdGroupKeepsUntilOneTabRemainsAndCanBecomeARule() throws {
        try XCTSkipIf(PublicSuffixList.bundled == nil, "PSL resource not bundled")
        let store = enabledStore()
        var settings = store.settings
        settings.threshold = 3
        XCTAssertTrue(store.update(settings))
        var tabs = [tab("https://docs.github.com/", in: spaceA), tab("https://github.com/", in: spaceA)]
        XCTAssertEqual(store.project(tabs).groups, [])
        tabs.append(tab("https://gist.github.com/", in: spaceA))
        let group = try XCTUnwrap(store.project(tabs).groups.first)
        XCTAssertEqual(group.autoDomain, "github.com")
        tabs.removeLast()
        XCTAssertEqual(store.project(tabs).groups.count, 1, "SG-T3: no flicker at N-1")
        tabs.removeLast()
        XCTAssertEqual(store.project(tabs).groups, [])

        store.keepAsRule(domain: "github.com")
        XCTAssertEqual(store.settings.rules.last?.domains, ["github.com"])
        XCTAssertEqual(store.project(tabs).groups.first?.name, "github.com", "SG-T4: a rule now")
    }

    func testTakeOutLastsUntilTheTabShowsAnotherHost() {
        let store = enabledStore()
        var tabs = [tab("https://www.youtube.com/a", in: spaceA), tab("https://www.youtube.com/b", in: spaceA)]
        store.exempt(tabs[0])
        XCTAssertEqual(store.project(tabs).groups.first?.tabs.map(\.id), [tabs[1].id])
        XCTAssertEqual(store.project(tabs).ungrouped.map(\.id), [tabs[0].id])
        tabs[0].url = "https://example.org/"
        _ = store.project(tabs)
        tabs[0].url = "https://www.youtube.com/c"
        XCTAssertEqual(store.project(tabs).groups.first?.tabs.count, 2)
    }

    func testCollectionsMoveAUserDomainAndBaseRemovalOnlyDisables() {
        let store = enabledStore()
        store.keepAsRule(domain: "www.example.org")
        XCTAssertEqual(store.settings.rules.last?.domains, ["example.org"], "A7: www. dropped")
        store.newCollection(named: "Docs", domain: "example.org")
        XCTAssertNil(store.settings.rules.first { $0.kind == .site && $0.origin == .user },
                     "SG-M3: the emptied rule is gone, the domain is stored once")
        let docs = try! XCTUnwrap(store.collections.first { $0.name == "Docs" })
        store.add(domain: "example.net", toCollection: docs.id)
        XCTAssertEqual(store.settings.rules.first { $0.id == docs.id }?.domains, ["example.org", "example.net"])

        store.removeRule(ruleID: "base-youtube")
        XCTAssertEqual(store.settings.rules.first { $0.id == "base-youtube" }?.enabled, false)
        store.update(store.settings.restoringBaseSet())
        XCTAssertEqual(store.settings.rules.first { $0.id == "base-youtube" }?.enabled, true)
        XCTAssertNotNil(store.settings.rules.first { $0.id == docs.id }, "SG-S2 keeps own rules")
    }

    func testSettingsAndCollapseStatePersistAndInvalidSettingsAreRejected() {
        let store = enabledStore()
        store.rename(ruleID: "base-reddit", to: "Foren")
        let group = store.project([tab("https://www.reddit.com/", in: spaceA)]).groups[0]
        store.toggleCollapsed(group)
        var invalid = store.settings
        invalid.threshold = 1
        XCTAssertFalse(store.update(invalid))

        let reloaded = MobileSiteGroupStore(defaults: defaults)
        XCTAssertTrue(reloaded.isEnabled)
        XCTAssertEqual(reloaded.settings.rules.first { $0.id == "base-reddit" }?.name, "Foren")
        XCTAssertEqual(reloaded.settings.threshold, SiteGroupRules.thresholdOff)
        XCTAssertTrue(reloaded.isCollapsed(group))
    }

    func testThresholdMemoryEndsWhenItsWorkspaceHasNoTabs() throws {
        try XCTSkipIf(PublicSuffixList.bundled == nil, "PSL resource not bundled")
        let store = enabledStore()
        var settings = store.settings
        settings.threshold = 3
        store.update(settings)
        let three = (0..<3).map { tab("https://s\($0).github.com/", in: spaceA) }
        XCTAssertEqual(store.project(three, scope: [MobileSiteGroupStore.spaceID(spaceA)]).groups.count, 1)
        _ = store.project([], scope: [MobileSiteGroupStore.spaceID(spaceA)])
        XCTAssertEqual(store.project(Array(three.prefix(2))).groups, [],
                       "Two new tabs must not inherit a group of tabs that are gone.")
    }

    func testReopenSkipsATabThatIsAlreadyBack() async {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let first = browser.createTab(url: URL(string: "https://www.youtube.com/a")!)
        let second = browser.createTab(url: URL(string: "https://www.youtube.com/b")!)
        let group = store.project(browser.normalTabs).groups.first { $0.name == "YouTube" }!
        await store.closeAll(group) { browser.close($0) }
        XCTAssertFalse(browser.tabs.contains { [first, second].contains($0.id) })
        browser.undoClose()
        XCTAssertEqual(store.closedGroupTabs(in: browser).map(\.id), [first], "Only one tab is still closed")
        store.reopenClosedGroup(in: browser)
        XCTAssertEqual(browser.tabs.filter { [first, second].contains($0.id) }.count, 2,
                       "SG-U3: both back, none twice.")
        XCTAssertTrue(store.lastClosedGroup.isEmpty)
    }

    func testDisablingPreservesDisplayedNormalOrderWithoutChangingRecordsPrivateOrPages() {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let other = tab("https://example.org/", in: spaceA)
        let saved = tab("https://reddit.com/", in: spaceA, saved: true)
        let youtube = tab("https://youtube.com/", in: spaceA)
        let privateTab = tab("https://youtube.com/", mode: .privateBrowsing)
        browser.tabs = [other, saved, privateTab, youtube]
        browser.selectedTabID = other.id
        _ = store.project(browser.normalTabs)
        store.setEnabled(false)
        store.preserveReleasedOrder(in: browser)
        XCTAssertEqual(browser.tabs, [youtube, other, privateTab, saved], "SG-O4: preserve the full flat normal order")
        XCTAssertEqual(browser.tabs.first { $0.id == saved.id }, saved, "Saved record stays byte-equivalent")
        XCTAssertEqual(browser.selectedTabID, other.id)
        XCTAssertTrue(browser.pages.isEmpty)
    }

    func testRemovingLastEnabledRuleAlsoReleasesDisplayedOrder() {
        let store = enabledStore()
        var settings = store.settings
        settings.rules.removeAll { $0.id != "base-youtube" }
        store.update(settings)
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let other = tab("https://example.org/", in: spaceA)
        let youtube = tab("https://youtube.com/", in: spaceA)
        browser.tabs = [other, youtube]
        _ = store.project(browser.normalTabs)
        store.removeRule(ruleID: "base-youtube")
        store.preserveReleasedOrder(in: browser)
        XCTAssertEqual(browser.tabs, [youtube, other])
    }

    func testReconciliationRemovesOnlyDisappearedCollapseStates() throws {
        let store = enabledStore()
        let a = tab("https://youtube.com/", in: spaceA)
        let b = tab("https://reddit.com/", in: spaceB)
        let groups = store.project([a, b]).groups
        groups.forEach(store.toggleCollapsed)
        let restored = MobileSiteGroupStore(defaults: defaults)
        restored.reconcile([a, b])
        XCTAssertEqual(restored.collapsed.count, 2, "SG-U1: restored live groups keep their state")
        restored.reconcile([b])
        XCTAssertEqual(restored.collapsed, [groups[1].id], "SG-R3: deleted space leaves no collapse key")
        restored.reconcile([])
        XCTAssertTrue(restored.collapsed.isEmpty)
        XCTAssertTrue((defaults.stringArray(forKey: MobileSiteGroupStore.collapsedKey) ?? []).isEmpty)
    }

    func testPlanningOneWorkspaceDoesNotResetAnotherWorkspaceThreshold() throws {
        _ = try XCTUnwrap(PublicSuffixList.bundled)
        let store = enabledStore()
        var settings = store.settings
        settings.threshold = 3
        store.update(settings)
        let a = (0..<3).map { tab("https://s\($0).github.com/", in: spaceA) }
        let b = (0..<3).map { tab("https://s\($0).example.org/", in: spaceB) }
        _ = store.project(a + b)
        _ = store.project([], scope: [MobileSiteGroupStore.spaceID(spaceA)])
        XCTAssertEqual(store.project(Array(b.prefix(2)), scope: [MobileSiteGroupStore.spaceID(spaceB)]).groups.count, 1)
        XCTAssertTrue(store.project(Array(a.prefix(2)), scope: [MobileSiteGroupStore.spaceID(spaceA)]).groups.isEmpty)
    }

    func testUndoCloseAlsoRejectsAnAlreadyLiveRuntimeIdentity() {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let record = tab("https://example.org/")
        browser.tabs = [record]
        browser.recentlyClosedTab = record
        browser.undoClose()
        XCTAssertEqual(browser.tabs.map(\.id), [record.id])
        XCTAssertEqual(browser.tabs.first?.presenceID, record.presenceID)
        XCTAssertEqual(browser.tabs.first?.url, record.url)
        XCTAssertNil(browser.recentlyClosedTab)
        XCTAssertEqual(browser.selectedTabID, record.id)
    }

    func testDisablingPreservesTheSidebarOrderAcrossSpacesAfterAScopedOverview() {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let otherA = tab("https://example.org/", in: spaceA)
        let youtubeB = tab("https://youtube.com/", in: spaceB)
        let youtubeA = tab("https://youtube.com/", in: spaceA)
        browser.tabs = [otherA, youtubeB, youtubeA]
        let projection = store.project(browser.normalTabs)
        let expected = projection.groups.flatMap { $0.tabs } + projection.ungrouped
        XCTAssertEqual(expected.map(\.id), [youtubeA.id, youtubeB.id, otherA.id])
        _ = store.project([youtubeB], scope: [MobileSiteGroupStore.spaceID(spaceB)])
        store.setEnabled(false)
        store.preserveReleasedOrder(in: browser)
        XCTAssertEqual(browser.tabs, expected, "SG-O4: no UUID sorting or per-space concatenation")
    }

    func testTheSameDisplayedOrderCanBeReleasedAgainAfterReopening() {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let other = tab("https://example.org/", in: spaceA)
        let youtube = tab("https://youtube.com/", in: spaceA)
        browser.tabs = [other, youtube]
        _ = store.project(browser.normalTabs)
        store.setEnabled(false)
        let firstEvent = store.releasedOrderEventID
        let firstOrder = store.releasedOrder
        store.preserveReleasedOrder(in: browser)
        store.setEnabled(true)
        browser.tabs = [other, youtube] // Group close/reopen can restore this physical order.
        _ = store.project(browser.normalTabs)
        store.setEnabled(false)
        XCTAssertEqual(store.releasedOrder, firstOrder)
        XCTAssertNotEqual(store.releasedOrderEventID, firstEvent,
                          "SG-O4: notify the lifecycle even when the projected IDs are identical")
        store.preserveReleasedOrder(in: browser)
        XCTAssertEqual(browser.tabs, [youtube, other])
    }

    func testGroupUndoPreservesALaterUnrelatedSingleUndo() async {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let a = browser.createTab(url: URL(string: "https://youtube.com/a")!)
        let b = browser.createTab(url: URL(string: "https://youtube.com/b")!)
        let unrelated = browser.createTab(url: URL(string: "https://example.org/")!)
        let group = store.project(browser.normalTabs).groups.first { $0.name == "YouTube" }!
        await store.closeAll(group) { browser.close($0) }
        browser.close(unrelated)
        let remaining = Set(browser.tabs.map(\.id)) // Includes the native last-tab placeholder.
        store.reopenClosedGroup(in: browser)
        XCTAssertEqual(browser.recentlyClosedTab?.id, unrelated)
        XCTAssertEqual(Set(browser.tabs.map(\.id)), remaining.union([a, b]))
        XCTAssertTrue(store.closedGroupTabs(in: browser).isEmpty)
        browser.undoClose()
        XCTAssertEqual(Set(browser.tabs.map(\.id)), remaining.union([a, b, unrelated]))
        XCTAssertEqual(browser.tabs.count, remaining.count + 3)
    }

    func testGroupReopenCountExcludesRejectedClosesAndSingleUndo() async {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let a = browser.createTab(url: URL(string: "https://youtube.com/a")!)
        let b = browser.createTab(url: URL(string: "https://youtube.com/b")!)
        let group = store.project(browser.normalTabs).groups.first { $0.name == "YouTube" }!
        await store.closeAll(group) { if $0 == a { browser.close($0) } }
        XCTAssertEqual(store.closedGroupTabs(in: browser).map(\.id), [a])
        browser.undoClose()
        XCTAssertTrue(store.closedGroupTabs(in: browser).isEmpty)
        store.reopenClosedGroup(in: browser)
        XCTAssertEqual(Set(browser.tabs.map(\.id)), [a, b])
        XCTAssertEqual(browser.tabs.count, 2)
    }

    func testGroupUndoWaitsForEveryAsynchronousClose() async {
        let store = enabledStore()
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        let a = browser.createTab(url: URL(string: "https://youtube.com/a")!)
        let b = browser.createTab(url: URL(string: "https://youtube.com/b")!)
        let group = store.project(browser.normalTabs).groups.first { $0.name == "YouTube" }!
        await store.closeAll(group) { id in
            browser.close(id)
            await Task.yield()
            XCTAssertTrue(store.closedGroupTabs(in: browser).isEmpty,
                          "Do not offer partial undo while another close is pending")
        }
        XCTAssertEqual(Set(store.closedGroupTabs(in: browser).map(\.id)), [a, b])
    }

    func testCloseAllRemembersTheGroupForReopen() async {
        let store = enabledStore()
        let tabs = [tab("https://www.youtube.com/a", in: spaceA), tab("https://www.youtube.com/b", in: spaceA)]
        let group = store.project(tabs).groups[0]
        var closed: [UUID] = []
        await store.closeAll(group) { closed.append($0) }
        XCTAssertEqual(closed, tabs.map(\.id))
        XCTAssertEqual(store.lastClosedGroup.map(\.id), tabs.map(\.id))
    }
}
