import Foundation
import XCTest
@testable import AhoiMobileCore

/// SITEGROUPS SG-M1–M5, SG-T1–T3, SG-O1/O2, SG-R1/R2, SG-S2/S3: the shared
/// fixture (`fixtures/site-groups/*.json`) against the iOS planner. The desktop
/// planner runs the same file; `tools/site_groups/check_fixtures.py` is the
/// reference.
final class SiteGroupPlannerTests: XCTestCase {
    private typealias JSON = [String: Any]

    private static func fixtureURL(_ name: String) -> URL {
        // Tests run on the Mac host, so the repository file is readable directly.
        var url = URL(fileURLWithPath: #filePath)
        for _ in 0..<5 { url.deleteLastPathComponent() }
        return url.appendingPathComponent("fixtures/site-groups/" + name)
    }

    private var base: SiteGroupSettings!
    private var cases: JSON!
    private var spaces: [String: String] = [:]
    private var ruleSets: [String: [SiteGroupRule]] = [:]
    private var suffixes: PublicSuffixList!

    override func setUpWithError() throws {
        let baseData = try Data(contentsOf: Self.fixtureURL("base-set.json"))
        base = try JSONDecoder().decode(SiteGroupSettings.self, from: baseData)
        let casesData = try Data(contentsOf: Self.fixtureURL("matching-cases.json"))
        cases = try XCTUnwrap(JSONSerialization.jsonObject(with: casesData) as? JSON)
        spaces = try XCTUnwrap(cases["spaces"] as? [String: String])
        let subset = try XCTUnwrap(cases["publicSuffixSubset"] as? JSON)
        let icann = try XCTUnwrap(subset["icann"] as? [String])
        let privateSuffixes = try XCTUnwrap(subset["private"] as? [String])
        suffixes = PublicSuffixList(suffixes: icann + privateSuffixes)
        for (name, value) in try XCTUnwrap(cases["ruleSets"] as? [String: JSON]) {
            XCTAssertEqual(value["extends"] as? String, "base-set.json")
            let disabled = Set(value["disable"] as? [String] ?? [])
            var rules = base.rules.map { rule -> SiteGroupRule in
                var copy = rule
                copy.enabled = rule.enabled && !disabled.contains(rule.id)
                return copy
            }
            for added in value["add"] as? [JSON] ?? [] {
                let data = try JSONSerialization.data(withJSONObject: added)
                rules.append(try JSONDecoder().decode(SiteGroupRule.self, from: data))
            }
            XCTAssertEqual(SiteGroupSettings(rules: rules).validationErrors(), [], name)
            ruleSets[name] = rules
        }
    }

    private func list(_ key: String) throws -> [JSON] {
        let items = try XCTUnwrap(cases[key] as? [JSON])
        XCTAssertFalse(items.isEmpty, key)
        return items
    }

    func testBaseSetMatchesDecisionD4() throws {
        XCTAssertEqual(base, SiteGroupSettings.defaults)
        let encoded = try JSONEncoder().encode(SiteGroupSettings.defaults)
        let roundTrip = try JSONDecoder().decode(SiteGroupSettings.self, from: encoded)
        XCTAssertEqual(roundTrip, base)
        let encodedObject = try XCTUnwrap(JSONSerialization.jsonObject(with: encoded) as? NSDictionary)
        let fileObject = try XCTUnwrap(
            JSONSerialization.jsonObject(with: Data(contentsOf: Self.fixtureURL("base-set.json"))) as? NSDictionary)
        XCTAssertEqual(encodedObject, fileObject)
    }

    func testNormalizationCases() throws {
        for item in try list("normalizationCases") {
            let id = item["id"] as? String ?? "?"
            let result = SiteGroupRules.normalizeRuleDomain(try XCTUnwrap(item["input"] as? String))
            switch result {
            case .success(let domain):
                XCTAssertEqual(domain, item["expected"] as? String, id)
            case .failure(let error):
                XCTAssertEqual(error.rawValue, item["error"] as? String, id)
            }
        }
    }

    func testConflictCases() throws {
        for item in try list("conflictCases") {
            let origin = try XCTUnwrap(SiteGroupRuleOrigin(rawValue: item["origin"] as? String ?? ""))
            let rules = try XCTUnwrap(ruleSets[item["ruleSet"] as? String ?? ""])
            let conflict = SiteGroupPlanner.findConflict(
                domain: try XCTUnwrap(item["domain"] as? String), origin: origin, rules: rules)
            XCTAssertEqual(conflict?.id, item["expectedConflict"] as? String, item["id"] as? String ?? "?")
        }
    }

    func testMatchCases() throws {
        for item in try list("matchCases") {
            let url = try XCTUnwrap(item["url"] as? String)
            let rules = try XCTUnwrap(ruleSets[item["ruleSet"] as? String ?? ""])
            let space = try XCTUnwrap(spaces[item["space"] as? String ?? ""])
            let rule = SiteGroupRules.host(forURLString: url).flatMap {
                SiteGroupPlanner.matchRule(host: $0, spaceID: space, rules: rules)
            }
            XCTAssertEqual(rule?.id, item["expectedRule"] as? String, "\(item["id"] ?? "?") \(url)")
        }
    }

    func testThresholdCases() throws {
        for item in try list("thresholdCases") {
            let id = item["id"] as? String ?? "?"
            let tabs = try XCTUnwrap(item["tabs"] as? [[String: String]]).map { tab in
                SiteGroupPlannerTab(spaceID: spaces[tab["space"] ?? ""] ?? "",
                                    host: SiteGroupRules.host(forURLString: tab["url"] ?? ""))
            }
            var existing = Set<SiteGroupAutoGroupID>()
            for (letter, domains) in item["existingAutoGroups"] as? [String: [String]] ?? [:] {
                for domain in domains {
                    existing.insert(SiteGroupAutoGroupID(spaceID: spaces[letter] ?? "", domain: domain))
                }
            }
            var expected: [SiteGroupSpacePlan] = []
            for (letter, plan) in try XCTUnwrap(item["expected"] as? [String: JSON]) {
                let groups = (plan["groups"] as? [JSON] ?? []).map {
                    SiteGroupPlannedGroup(key: $0["key"] as? String ?? "", tabs: $0["tabs"] as? [Int] ?? [])
                }
                expected.append(SiteGroupSpacePlan(spaceID: spaces[letter] ?? "", groups: groups,
                                                   ungrouped: plan["ungrouped"] as? [Int] ?? []))
            }
            let suffixes = self.suffixes!
            let got = SiteGroupPlanner.plan(
                tabs: tabs, rules: try XCTUnwrap(ruleSets[item["ruleSet"] as? String ?? ""]),
                threshold: try XCTUnwrap(item["threshold"] as? Int), existingAutoGroups: existing,
                registrableDomain: { suffixes.registrableDomain(for: $0) })
            XCTAssertEqual(got.sorted { $0.spaceID < $1.spaceID },
                           expected.sorted { $0.spaceID < $1.spaceID }, id)
        }
    }

    func testExcludedExemptAndPartitionedTabs() {
        let space = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
        let tabs = [
            SiteGroupPlannerTab(spaceID: space, host: "www.youtube.com"),
            SiteGroupPlannerTab(spaceID: space, host: "www.youtube.com", eligible: false),
            SiteGroupPlannerTab(spaceID: space, host: "www.youtube.com", exempt: true),
            SiteGroupPlannerTab(spaceID: space, partition: "site-session", host: "m.youtube.com"),
        ]
        let got = SiteGroupPlanner.plan(tabs: tabs, rules: SiteGroupRules.baseRules, threshold: 0,
                                        registrableDomain: nil)
        XCTAssertEqual(got, [SiteGroupSpacePlan(spaceID: space, groups: [
            SiteGroupPlannedGroup(key: "base-youtube", tabs: [0]),
            SiteGroupPlannedGroup(key: "base-youtube", partition: "site-session", tabs: [3]),
        ], ungrouped: [2])])
    }

    func testPublicSuffixListFormat() {
        let list = PublicSuffixList(listText: """
        // comment
        com
        uk
        co.uk
        *.ck
        !www.ck
        公司.cn
        cn
        // ===BEGIN PRIVATE DOMAINS===
        github.io
        """)
        XCTAssertEqual(list.registrableDomain(for: "news.bbc.co.uk"), "bbc.co.uk")
        XCTAssertNil(list.registrableDomain(for: "co.uk"))
        XCTAssertEqual(list.registrableDomain(for: "a.b.foo.ck"), "b.foo.ck")
        XCTAssertEqual(list.registrableDomain(for: "a.www.ck"), "www.ck")
        XCTAssertEqual(list.registrableDomain(for: "shop.xn--55qx5d.cn"), "shop.xn--55qx5d.cn")
        XCTAssertEqual(list.registrableDomain(for: "alice.github.io"), "alice.github.io")
        XCTAssertNil(list.registrableDomain(for: "localhost"))
        XCTAssertNil(list.registrableDomain(for: "127.0.0.1"))
        let icannOnly = PublicSuffixList(listText: "io\n// ===BEGIN PRIVATE DOMAINS===\ngithub.io",
                                         includePrivate: false)
        XCTAssertEqual(icannOnly.registrableDomain(for: "alice.github.io"), "github.io")
    }

    func testPlaceholderListDisablesThreshold() {
        // The committed resource is the placeholder until T6-WIRING.md is done.
        let placeholder = PublicSuffixList(listText: "// \(PublicSuffixList.placeholderMarker)\n")
        XCTAssertTrue(placeholder.isEmpty)
    }

    func testRejectsInvalidSettings() throws {
        let valid = try XCTUnwrap(
            JSONSerialization.jsonObject(with: JSONEncoder().encode(SiteGroupSettings.defaults)) as? JSON)
        let mutations: [String: (inout JSON, inout JSON) -> Void] = [
            "threshold one": { _, document in document["threshold"] = 1 },
            "threshold eleven": { _, document in document["threshold"] = 11 },
            "unknown color": { rule, _ in rule["color"] = "black" },
            "uppercase domain": { rule, _ in rule["domains"] = ["YouTube.com"] },
            "extra field": { rule, _ in rule["icon"] = "x" },
            "bad space": { rule, _ in rule["spaces"] = ["A"] },
            "missing origin": { rule, _ in rule["origin"] = nil },
            "user id with base origin": { rule, _ in rule["id"] = "user-youtube" },
            "same-origin duplicate": { rule, _ in rule["domains"] = ["reddit.com"] },
        ]
        for (name, mutate) in mutations {
            var document = valid
            var rules = try XCTUnwrap(document["rules"] as? [JSON])
            mutate(&rules[0], &document)
            document["rules"] = rules
            let data = try JSONSerialization.data(withJSONObject: document)
            XCTAssertThrowsError(try JSONDecoder().decode(SiteGroupSettings.self, from: data), name)
        }
    }

    func testRestoreBaseSetKeepsUserRules() {
        var settings = SiteGroupSettings.defaults
        settings.rules[0].enabled = false
        settings.rules[1].name = "Forum"
        settings.rules.remove(at: 2)
        let user = SiteGroupRule(id: "user-music", name: "Music", domains: ["music.youtube.com"], color: "pink")
        settings.rules.insert(user, at: 0)
        settings.threshold = 3
        let restored = settings.restoringBaseSet()
        XCTAssertEqual(restored.rules, SiteGroupRules.baseRules + [user])
        XCTAssertEqual(restored.threshold, 3)
    }
}
