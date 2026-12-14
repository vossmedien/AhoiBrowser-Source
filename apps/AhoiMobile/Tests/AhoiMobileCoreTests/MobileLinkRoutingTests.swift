import XCTest
@testable import AhoiMobileCore
import AhoiCloudKitSpike

/// #36 (V5.3): the iOS reader of the Mac's link routing behaves like
/// overlay/chromium/src/ahoi/browser/navigation/link_routing_unittest.cc.
/// Fixtures are version-1 JSON exactly as the Mac's codec writes it.
final class MobileLinkRoutingTests: XCTestCase {
    private typealias Settings = MobileLinkRoutingSettings

    private func rule(
        _ host: String,
        subdomains: Bool = false,
        path: String = "",
        mode: Settings.OpenMode = .normalTab,
        target: UUID = UUID()
    ) -> Settings.Rule {
        Settings.Rule(
            id: UUID(), enabled: true, host: host, includeSubdomains: subdomains,
            pathPrefix: path, targetWorkspaceID: target, mode: mode
        )
    }

    private func matches(_ rule: Settings.Rule, _ url: String) -> Bool {
        MobileLinkRouting.matches(rule, url: URL(string: url)!)
    }

    private func json(_ object: Any) -> Data {
        try! JSONSerialization.data(withJSONObject: object)
    }

    private func ruleJSON(
        id: UUID = UUID(), host: String, target: UUID, path: String? = nil, mode: String = "normal_tab"
    ) -> [String: Any] {
        var dict: [String: Any] = [
            "id": id.uuidString.lowercased(), "enabled": true, "host": host,
            "include_subdomains": false, "target_workspace_id": target.uuidString.lowercased(), "mode": mode,
        ]
        if let path { dict["path_prefix"] = path }
        return dict
    }

    private func settingsJSON(rules: [Any], enabled: Bool = true, version: Any = 1) -> [String: Any] {
        ["version": version, "enabled": enabled, "rules": rules,
         "default": ["target": "last_active", "mode": "normal_tab"]]
    }

    func testOnlyHttpAndHttpsAreRoutable() {
        XCTAssertTrue(MobileLinkRouting.isRoutable(URL(string: "https://example.com/")!))
        XCTAssertTrue(MobileLinkRouting.isRoutable(URL(string: "http://example.com:8080/a")!))
        XCTAssertFalse(MobileLinkRouting.isRoutable(URL(string: "file:///tmp/a.html")!))
        XCTAssertFalse(MobileLinkRouting.isRoutable(URL(string: "mailto:a@example.com")!))
        XCTAssertFalse(MobileLinkRouting.isRoutable(URL(string: "ftp://example.com/")!))
    }

    func testCanonicalHostsAndPaths() {
        XCTAssertEqual(MobileLinkRouting.normalizedHost("example.com"), "example.com")
        XCTAssertEqual(MobileLinkRouting.normalizedHost("xn--bcher-kva.de"), "xn--bcher-kva.de")
        XCTAssertEqual(MobileLinkRouting.normalizedHost("192.168.0.1"), "192.168.0.1")
        XCTAssertEqual(MobileLinkRouting.normalizedHost("[::1]"), "[::1]")
        XCTAssertEqual(MobileLinkRouting.normalizedHost("localhost"), "localhost")
        for bad in ["", ".", "example.com:8080", "https://example.com", "example.com/path",
                    "user@example.com", "example.com?q=1", "exa mple.com", "1.2.3"] {
            XCTAssertNil(MobileLinkRouting.normalizedHost(bad), bad)
        }
        // Stored hosts must already be canonical; these are rejected as stored.
        XCTAssertNotEqual(MobileLinkRouting.normalizedHost("Example.COM."), "Example.COM.")

        XCTAssertEqual(MobileLinkRouting.normalizedPathPrefix(""), "")
        XCTAssertEqual(MobileLinkRouting.normalizedPathPrefix("/"), "")
        XCTAssertEqual(MobileLinkRouting.normalizedPathPrefix("/a/b"), "/a/b")
        XCTAssertEqual(MobileLinkRouting.normalizedPathPrefix("/a%20b"), "/a%20b")
        XCTAssertNotEqual(MobileLinkRouting.normalizedPathPrefix("/a/"), "/a/")
        for bad in ["a", "/a?b", "/a#b", "/a b", "/a/./b"] {
            XCTAssertNotEqual(MobileLinkRouting.normalizedPathPrefix(bad), bad, bad)
        }
    }

    func testExactHostDoesNotMatchLookalikes() {
        let exact = rule("example.com")
        XCTAssertTrue(matches(exact, "https://example.com/"))
        XCTAssertTrue(matches(exact, "https://EXAMPLE.com./x"))
        XCTAssertTrue(matches(exact, "http://example.com:8443/x"))
        XCTAssertFalse(matches(exact, "https://www.example.com/"))
        XCTAssertFalse(matches(exact, "https://notexample.com/"))
        XCTAssertFalse(matches(exact, "https://example.com.evil.net/"))
        XCTAssertFalse(matches(exact, "https://example.co/"))
    }

    func testSubdomainsOnlyWhenIncluded() {
        let wide = rule("example.com", subdomains: true)
        XCTAssertTrue(matches(wide, "https://example.com/"))
        XCTAssertTrue(matches(wide, "https://www.example.com/"))
        XCTAssertTrue(matches(wide, "https://a.b.example.com/"))
        XCTAssertFalse(matches(wide, "https://notexample.com/"))
        XCTAssertFalse(matches(wide, "https://example.com.evil.net/"))
        XCTAssertFalse(matches(wide, "https://www.example.com.evil.net/"))
    }

    func testQueryFragmentAndUserinfoNeverMatch() {
        let exact = rule("example.com")
        XCTAssertFalse(matches(exact, "https://evil.net/?next=https://example.com/"))
        XCTAssertFalse(matches(exact, "https://evil.net/#example.com"))
        XCTAssertFalse(matches(exact, "https://evil.net/example.com"))
        XCTAssertFalse(matches(exact, "https://example.com@evil.net/"))
        let docs = rule("example.com", path: "/docs")
        XCTAssertFalse(matches(docs, "https://example.com/?p=/docs"))
        XCTAssertFalse(matches(docs, "https://example.com/#/docs"))
        XCTAssertTrue(matches(docs, "https://example.com/docs?x=1#y"))
    }

    func testIDNAndDotSegmentsMatchLikeGURL() {
        let idn = rule("xn--bcher-kva.de")
        XCTAssertTrue(matches(idn, "https://xn--bcher-kva.de/"))
        if let unicode = URL(string: "https://bücher.de/x") {
            XCTAssertTrue(MobileLinkRouting.matches(idn, url: unicode))
        }
        let admin = rule("example.org", path: "/admin")
        XCTAssertFalse(matches(admin, "https://example.org/admin/../x"), "WebKit loads /x.")
        XCTAssertFalse(matches(admin, "https://example.org/admin/%2e%2e/x"))
        XCTAssertTrue(matches(rule("example.org", path: "/x"), "https://example.org/admin/../x"))
        XCTAssertTrue(matches(admin, "https://example.org/./admin/b"))
    }

    func testPathPrefixMatchesAtSegmentBoundaries() {
        let prefix = rule("example.com", path: "/a")
        XCTAssertTrue(matches(prefix, "https://example.com/a"))
        XCTAssertTrue(matches(prefix, "https://example.com/a/"))
        XCTAssertTrue(matches(prefix, "https://example.com/a/b"))
        XCTAssertFalse(matches(prefix, "https://example.com/ab"))
        XCTAssertFalse(matches(prefix, "https://example.com/"))
        XCTAssertFalse(matches(prefix, "https://example.com/A"))
    }

    func testIPAndLocalhostRulesAreExactOnly() {
        let ip = rule("127.0.0.1", subdomains: true)
        XCTAssertTrue(matches(ip, "http://127.0.0.1:3000/"))
        XCTAssertFalse(matches(ip, "http://1.127.0.0.1/"))
        XCTAssertFalse(matches(ip, "http://a.127.0.0.1/"))
        XCTAssertTrue(matches(rule("[::1]", subdomains: true), "http://[::1]:8080/"))
        let local = rule("localhost", subdomains: true)
        XCTAssertTrue(matches(local, "http://localhost:5173/"))
        XCTAssertFalse(matches(local, "http://app.localhost/"))
    }

    func testFirstEnabledRuleWinsAndDefaultApplies() {
        var disabled = rule("example.com")
        disabled.enabled = false
        let docs = rule("example.com", path: "/docs", mode: .quickWindow)
        let any = rule("example.com", subdomains: true)
        var settings = Settings()
        settings.rules = [disabled, docs, any]
        let all = Set(settings.rules.map(\.targetWorkspaceID))

        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://example.com/docs/x")!, availableWorkspaces: all),
            .routed(rule: 1, target: docs.targetWorkspaceID, mode: .quickWindow)
        )
        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://www.example.com/")!, availableWorkspaces: all),
            .routed(rule: 2, target: any.targetWorkspaceID, mode: .normalTab)
        )
        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://other.org/")!, availableWorkspaces: all),
            .routed(rule: nil, target: nil, mode: .normalTab),
            "Without a match the default route (last active Workspace) applies."
        )
        settings.enabled = false
        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://example.com/docs")!, availableWorkspaces: all),
            .notRoutable, "Routing switched off routes nothing, like the Mac's dispatch."
        )
    }

    func testUnavailableExplicitTargetNeedsChoice() {
        let only = rule("example.com")
        var settings = Settings()
        settings.rules = [only]
        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://example.com/")!, availableWorkspaces: [UUID()]),
            .needsTargetChoice(rule: 0, unavailable: only.targetWorkspaceID, mode: .normalTab)
        )
        let stale = UUID()
        settings.defaultRoute.targetWorkspaceID = stale
        XCTAssertEqual(
            MobileLinkRouting.resolve(settings, url: URL(string: "https://other.org/")!, availableWorkspaces: []),
            .needsTargetChoice(rule: nil, unavailable: stale, mode: .normalTab)
        )
    }

    func testParsesTheMacsVersionOneJSON() {
        let target = UUID()
        let inbox = UUID()
        let parsed = Settings(json: json([
            "version": 1, "enabled": false,
            "rules": [ruleJSON(host: "example.org", target: target, path: "/a", mode: "quick_window")],
            "default": ["target": inbox.uuidString.lowercased(), "mode": "quick_window"],
        ]))
        XCTAssertFalse(parsed.enabled)
        XCTAssertEqual(parsed.rules.count, 1)
        XCTAssertEqual(parsed.rules.first?.host, "example.org")
        XCTAssertEqual(parsed.rules.first?.pathPrefix, "/a")
        XCTAssertEqual(parsed.rules.first?.targetWorkspaceID, target)
        XCTAssertEqual(parsed.rules.first?.mode, .quickWindow)
        XCTAssertEqual(parsed.defaultRoute, Settings.DefaultRoute(targetWorkspaceID: inbox, mode: .quickWindow))
    }

    func testStrictParseFallsBackToDefaults() {
        let good = ruleJSON(host: "example.com", target: UUID())
        XCTAssertEqual(Settings(json: json([String: Any]())), Settings())
        XCTAssertEqual(Settings(json: json(settingsJSON(rules: [good], enabled: false, version: 2))), Settings())
        XCTAssertEqual(Settings(json: json(settingsJSON(rules: [good], enabled: false, version: true))), Settings())
        XCTAssertEqual(Settings(json: json(settingsJSON(rules: [good], enabled: false, version: 1.5))), Settings())
        var badDefault = settingsJSON(rules: [good], enabled: false)
        badDefault["default"] = ["target": "nope", "mode": "normal_tab"]
        XCTAssertEqual(Settings(json: json(badDefault)), Settings())
        var badRules = settingsJSON(rules: [good], enabled: false)
        badRules["rules"] = "nope"
        XCTAssertEqual(Settings(json: json(badRules)), Settings())
        XCTAssertEqual(Settings(json: Data("not json".utf8)), Settings())
    }

    func testMalformedOrDuplicateRulesAreDropped() {
        let id = UUID()
        let good = ruleJSON(id: id, host: "example.com", target: UUID())
        let duplicate = ruleJSON(id: id, host: "other.org", target: UUID())
        let notCanonical = ruleJSON(host: "Third.NET", target: UUID())
        let badMode = ruleJSON(host: "fourth.net", target: UUID(), mode: "incognito")
        var upperID = ruleJSON(host: "fifth.net", target: UUID())
        upperID["id"] = UUID().uuidString
        let trailingSlash = ruleJSON(host: "sixth.net", target: UUID(), path: "/a/")
        let parsed = Settings(json: json(settingsJSON(
            rules: [good, duplicate, notCanonical, "not a dict", badMode, upperID, trailingSlash]
        )))
        XCTAssertEqual(parsed.rules.map(\.id), [id])
        XCTAssertEqual(parsed.rules.first?.host, "example.com")
    }

    // MARK: Applying a route (MobileBrowserControllerExternalURLs)

    @MainActor
    private func routedBrowser(rules: [Settings.Rule], available: Set<UUID>) -> MobileBrowserController {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        var settings = Settings()
        settings.rules = rules
        browser.linkRouting = MobileLinkRoutingSource(settings: settings) { available }
        return browser
    }

    @MainActor
    func testExternalLinkOpensInTheRulesWorkspace() async throws {
        let workspace = UUID()
        let browser = routedBrowser(rules: [rule("example.org", target: workspace)], available: [workspace])
        await browser.load()

        let routed = try XCTUnwrap(URL(string: "https://example.org/?ahoi-route"))
        browser.handleClaimedExternalURL(routed)
        XCTAssertEqual(browser.selectedTab?.url, routed.absoluteString)
        XCTAssertEqual(browser.selectedTab?.workspaceID?.rawValue, workspace,
                       "A link a Mac rule matches opens in the rule's Workspace.")

        let unrouted = try XCTUnwrap(URL(string: "https://other.net/"))
        browser.handleClaimedExternalURL(unrouted)
        XCTAssertEqual(browser.selectedTab?.url, unrouted.absoluteString)
        XCTAssertNil(browser.selectedTab?.workspaceID, "Without a match the link opens as before.")
    }

    @MainActor
    func testColdStartExternalLinkIsRoutedOnceTheSessionHasLoaded() async throws {
        let workspace = UUID()
        let browser = routedBrowser(rules: [rule("example.org", target: workspace)], available: [workspace])
        let incoming = try XCTUnwrap(URL(string: "https://example.org/cold"))
        browser.handleExternalURL(incoming)
        await browser.load()
        XCTAssertEqual(browser.selectedTab?.url, incoming.absoluteString)
        XCTAssertEqual(browser.selectedTab?.workspaceID?.rawValue, workspace)
    }

    @MainActor
    func testMissingWorkspaceAndHistoryReopenAreNotRouted() async throws {
        let missing = UUID()
        let browser = routedBrowser(rules: [rule("example.org", target: missing)], available: [])
        await browser.load()
        browser.handleClaimedExternalURL(try XCTUnwrap(URL(string: "https://example.org/missing")))
        XCTAssertNil(browser.selectedTab?.workspaceID,
                     "A target that is not on this device opens like the last active Workspace.")

        let present = UUID()
        let history = routedBrowser(rules: [rule("example.org", target: present)], available: [present])
        await history.load()
        history.handleExternalURL(try XCTUnwrap(URL(string: "https://example.org/history")),
                                  routesByWorkspaceRules: false)
        XCTAssertEqual(history.selectedTab?.url, "https://example.org/history")
        XCTAssertNil(history.selectedTab?.workspaceID, "Reopening from history ignores the routing rules.")
    }

    @MainActor
    func testWithoutASettingsSourceNothingIsRouted() async throws {
        let browser = MobileBrowserController(store: InMemoryMobileBrowserSessionStore())
        await browser.load()
        XCTAssertNil(browser.linkRouting, "Without the synchronized setting there is no source.")
        browser.handleClaimedExternalURL(try XCTUnwrap(URL(string: "https://example.org/plain")))
        XCTAssertNil(browser.selectedTab?.workspaceID)
    }

    // MARK: The synchronized setting (#23) as the source

    private func settingSnapshot(
        _ valueJSON: String, deleted: Bool = false, workspaces: [UUID] = []
    ) throws -> CompanionSnapshot {
        let device = DeviceID()
        let id = CompanionBrowserSettingCatalog.recordID(for: MobileSharedLinkRouting.settingID)
        let stamp = HybridLogicalClock(physicalMilliseconds: 100, nodeID: device)
        let version = SyncVersion(modifiedAt: stamp, modifiedBy: device)
        var snapshot = CompanionSnapshot.empty
        snapshot.workspaces = workspaces.map {
            Workspace(workspaceID: WorkspaceID(rawValue: $0), name: "Sync-Test", version: version)
        }
        snapshot.productRecords.permittedSettings = [try CompanionPermittedSettingRecord(
            id: id, settingID: MobileSharedLinkRouting.settingID, valueJSON: valueJSON,
            version: version,
            tombstone: deleted ? Tombstone(
                entityID: id, deletedAt: stamp, deletedBy: device, originalParentID: nil,
                originalOrderKey: nil, purgeAfterMilliseconds: 3_000_000_000
            ) : nil
        )]
        return snapshot
    }

    private func macRoutingJSON(target: UUID) -> String {
        String(decoding: json(settingsJSON(rules: [ruleJSON(host: "example.org", target: target)])), as: UTF8.self)
    }

    func testWithoutTheSyncedSettingNothingIsShared() {
        XCTAssertNil(MobileSharedLinkRouting.resolve(in: .empty, sharingEnabled: true))
    }

    /// Needs the settings catalog to carry link routing (#23); until then no
    /// record is portable and the browser routes nothing.
    @MainActor
    func testSharedRoutingReadsTheMacsSyncedRulesOnlyWhileShared() throws {
        let target = UUID()
        let value = macRoutingJSON(target: target)
        try XCTSkipUnless(
            CompanionBrowserSettingCatalog.validatesValue(settingID: MobileSharedLinkRouting.settingID, valueJSON: value),
            "The settings catalog carries link routing only with #23."
        )
        let snapshot = try settingSnapshot(value, workspaces: [target])
        XCTAssertNil(MobileSharedLinkRouting.resolve(in: snapshot, sharingEnabled: false))
        XCTAssertNil(MobileSharedLinkRouting.resolve(
            in: try settingSnapshot(value, deleted: true, workspaces: [target]), sharingEnabled: true
        ))
        XCTAssertNil(MobileSharedLinkRouting.resolve(
            in: try settingSnapshot("null", workspaces: [target]), sharingEnabled: true
        ))

        let shared = try XCTUnwrap(MobileSharedLinkRouting.resolve(in: snapshot, sharingEnabled: true))
        XCTAssertEqual(shared.settings.rules.map(\.host), ["example.org"])
        XCTAssertEqual(shared.workspaces, [target])
        let source = shared.source
        XCTAssertEqual(
            MobileLinkRouting.resolve(
                source.settings, url: URL(string: "https://example.org/a")!,
                availableWorkspaces: source.availableWorkspaces()
            ),
            .routed(rule: 0, target: target, mode: .normalTab)
        )
    }
}
