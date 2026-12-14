import Foundation

/// One local tab in list order, as the sidebar/tab switcher hands it over.
public struct SiteGroupPlannerTab: Equatable, Sendable {
    public var spaceID: String
    /// Website-session partition; empty is the space default (A6).
    public var partition: String
    /// Canonical groupable host (`SiteGroupRules.host(for:)`); nil is never grouped.
    public var host: String?
    /// False for saved, folder and private tabs (A2, A4): left out of the plan.
    public var eligible: Bool
    /// SG-O3: dragged out by the user; stays ungrouped, not counted for a threshold.
    public var exempt: Bool

    public init(spaceID: String, partition: String = "", host: String?,
                eligible: Bool = true, exempt: Bool = false) {
        self.spaceID = spaceID
        self.partition = partition
        self.host = host
        self.eligible = eligible
        self.exempt = exempt
    }

    public init(spaceID: String, partition: String = "", url: URL?,
                eligible: Bool = true, exempt: Bool = false) {
        self.init(spaceID: spaceID, partition: partition,
                  host: url.flatMap(SiteGroupRules.host(for:)),
                  eligible: eligible, exempt: exempt)
    }
}

/// An automatic group that exists before this planning pass (SG-T3).
public struct SiteGroupAutoGroupID: Hashable, Sendable {
    public var spaceID: String
    public var partition: String
    public var domain: String

    public init(spaceID: String, partition: String = "", domain: String) {
        self.spaceID = spaceID
        self.partition = partition
        self.domain = domain
    }
}

public struct SiteGroupPlannedGroup: Equatable, Sendable {
    /// Rule id, or "auto:<registrable domain>" for a threshold group.
    public var key: String
    public var partition: String
    /// Indices into the planner input, ascending (SG-O2).
    public var tabs: [Int]

    public init(key: String, partition: String = "", tabs: [Int]) {
        self.key = key
        self.partition = partition
        self.tabs = tabs
    }
}

public struct SiteGroupSpacePlan: Equatable, Sendable {
    public var spaceID: String
    /// Rule groups in rule order, then threshold groups by first tab (SG-O1).
    public var groups: [SiteGroupPlannedGroup]
    /// Eligible tabs outside every group, ascending.
    public var ungrouped: [Int]

    public init(spaceID: String, groups: [SiteGroupPlannedGroup], ungrouped: [Int]) {
        self.spaceID = spaceID
        self.groups = groups
        self.ungrouped = ungrouped
    }
}

/// Pure SITEGROUPS planner; same semantics as the desktop `PlanGroups`.
public enum SiteGroupPlanner {
    public static func domainMatches(host: String, domain: String) -> Bool {
        host == domain || host.hasSuffix("." + domain)
    }

    /// Most specific domain (most labels) wins, then user before base, then
    /// rule order. Disabled rules and rules of other spaces never match.
    public static func matchRule(host: String, spaceID: String, rules: [SiteGroupRule]) -> SiteGroupRule? {
        var best: (labels: Int, user: Int, order: Int)?
        var match: SiteGroupRule?
        for (order, rule) in rules.enumerated() where rule.enabled {
            if !rule.spaces.isEmpty, !rule.spaces.contains(spaceID) { continue }
            for domain in rule.domains where domainMatches(host: host, domain: domain) {
                let key = (labels: domain.split(separator: ".").count,
                           user: rule.origin == .user ? 1 : 0, order: -order)
                if best.map({ key > $0 }) ?? true {
                    best = key
                    match = rule
                }
            }
        }
        return match
    }

    /// SG-M3: the rule of `origin` that already owns `domain`.
    public static func findConflict(domain: String, origin: SiteGroupRuleOrigin,
                                    rules: [SiteGroupRule]) -> SiteGroupRule? {
        rules.first { $0.origin == origin && $0.domains.contains(domain) }
    }

    private struct GroupWork {
        var group: SiteGroupPlannedGroup
        var ruleOrder = 0
        var domain = ""
    }

    private struct SpaceWork {
        var spaceID: String
        var ruleGroups: [GroupWork] = []
        var autoGroups: [GroupWork] = []
        var ungrouped: [Int] = []
    }

    private static func groupIndex(_ groups: inout [GroupWork], key: String, partition: String) -> Int {
        if let index = groups.firstIndex(where: { $0.group.key == key && $0.group.partition == partition }) {
            return index
        }
        groups.append(GroupWork(group: SiteGroupPlannedGroup(key: key, partition: partition, tabs: [])))
        return groups.count - 1
    }

    /// Target groups per space, spaces in order of their first eligible tab.
    /// `threshold` 0 dissolves every automatic group (SG-O4); otherwise a
    /// domain group forms from `threshold` tabs and an existing one persists
    /// while at least two remain (SG-T3). `registrableDomain` nil disables
    /// threshold groups.
    public static func plan(
        tabs: [SiteGroupPlannerTab],
        rules: [SiteGroupRule],
        threshold: Int,
        existingAutoGroups: Set<SiteGroupAutoGroupID> = [],
        registrableDomain: ((String) -> String?)?
    ) -> [SiteGroupSpacePlan] {
        var spaces: [SpaceWork] = []
        let autoDomain = threshold == SiteGroupRules.thresholdOff ? nil : registrableDomain
        for (index, tab) in tabs.enumerated() where tab.eligible {
            let spaceIndex = spaces.firstIndex { $0.spaceID == tab.spaceID } ?? {
                spaces.append(SpaceWork(spaceID: tab.spaceID))
                return spaces.count - 1
            }()
            guard !tab.exempt, let host = tab.host else {
                spaces[spaceIndex].ungrouped.append(index)
                continue
            }
            if let rule = matchRule(host: host, spaceID: tab.spaceID, rules: rules) {
                let group = groupIndex(&spaces[spaceIndex].ruleGroups, key: rule.id, partition: tab.partition)
                spaces[spaceIndex].ruleGroups[group].ruleOrder = rules.firstIndex { $0.id == rule.id } ?? 0
                spaces[spaceIndex].ruleGroups[group].group.tabs.append(index)
            } else if let domain = autoDomain?(host), !domain.isEmpty {
                let group = groupIndex(&spaces[spaceIndex].autoGroups,
                                       key: SiteGroupRules.autoGroupKeyPrefix + domain, partition: tab.partition)
                spaces[spaceIndex].autoGroups[group].domain = domain
                spaces[spaceIndex].autoGroups[group].group.tabs.append(index)
            } else {
                spaces[spaceIndex].ungrouped.append(index)
            }
        }
        return spaces.map { space in
            var ungrouped = space.ungrouped
            let ruleGroups = space.ruleGroups
                .enumerated()
                .sorted { ($0.element.ruleOrder, $0.element.group.tabs[0], $0.offset)
                    < ($1.element.ruleOrder, $1.element.group.tabs[0], $1.offset) }
                .map(\.element.group)
            var autoGroups: [SiteGroupPlannedGroup] = []
            for work in space.autoGroups {
                let id = SiteGroupAutoGroupID(spaceID: space.spaceID, partition: work.group.partition,
                                              domain: work.domain)
                let keeps = work.group.tabs.count >= 2 && existingAutoGroups.contains(id)
                if work.group.tabs.count >= threshold || keeps {
                    autoGroups.append(work.group)
                } else {
                    ungrouped += work.group.tabs
                }
            }
            autoGroups.sort { $0.tabs[0] < $1.tabs[0] }
            return SiteGroupSpacePlan(spaceID: space.spaceID, groups: ruleGroups + autoGroups,
                                      ungrouped: ungrouped.sorted())
        }
    }
}

/// Public Suffix List lookup for threshold groups (A8: iOS has no public
/// eTLD+1 API). Follows the PSL algorithm with wildcard and exception rules,
/// private registries included like Chromium's INCLUDE_PRIVATE_REGISTRIES; a
/// host under no listed rule, a public suffix itself and an IP literal have no
/// registrable domain (Chromium EXCLUDE_UNKNOWN_REGISTRIES).
///
/// Data: https://publicsuffix.org/list/public_suffix_list.dat, Mozilla Public
/// License 2.0, bundled unmodified as Resources/public_suffix_list.dat. If the
/// file is replaced by a placeholder carrying `placeholderMarker`, `bundled` is
/// nil and threshold grouping stays off. Provenance and update path:
/// handoffs/site-groups-20261017/T6-WIRING.md.
public struct PublicSuffixList: Sendable {
    public static let placeholderMarker = "AHOI-PSL-PLACEHOLDER"

    private var rules: Set<String> = []
    private var wildcards: Set<String> = []
    private var exceptions: Set<String> = []

    public var isEmpty: Bool { rules.isEmpty && wildcards.isEmpty && exceptions.isEmpty }

    /// Plain suffix rules, e.g. the fixture subset.
    public init(suffixes: some Sequence<String>) {
        for suffix in suffixes { add(rule: suffix) }
    }

    /// `public_suffix_list.dat` text. `includePrivate` false stops at the
    /// "===BEGIN PRIVATE DOMAINS===" section.
    public init(listText: String, includePrivate: Bool = true) {
        for rawLine in listText.split(whereSeparator: \.isNewline) {
            let line = rawLine.trimmingCharacters(in: .whitespaces)
            if line.contains("===BEGIN PRIVATE DOMAINS===") && !includePrivate { break }
            if line.isEmpty || line.hasPrefix("//") { continue }
            // A rule ends at the first whitespace.
            add(rule: String(line.prefix { !$0.isWhitespace }))
        }
    }

    private mutating func add(rule: String) {
        var text = rule.lowercased()
        var target = \PublicSuffixList.rules
        if text.hasPrefix("!") {
            text.removeFirst()
            target = \PublicSuffixList.exceptions
        } else if text.hasPrefix("*.") {
            text.removeFirst(2)
            target = \PublicSuffixList.wildcards
        }
        // List entries are Unicode; hosts are Punycode.
        if !text.allSatisfy(\.isASCII) {
            guard let ascii = SiteGroupRules.host(forURLString: "http://" + text + "/") else { return }
            text = ascii
        }
        if !text.isEmpty { self[keyPath: target].insert(text) }
    }

    public func registrableDomain(for host: String) -> String? {
        guard !host.isEmpty, !SiteGroupRules.isIPLiteral(host) else { return nil }
        let labels = host.split(separator: ".", omittingEmptySubsequences: false)
        func suffix(from index: Int) -> String { labels[index...].joined(separator: ".") }
        var suffixStart: Int?
        for index in labels.indices {
            let candidate = suffix(from: index)
            if exceptions.contains(candidate) {
                suffixStart = index + 1
                break
            }
            if rules.contains(candidate)
                || (index + 1 < labels.count && wildcards.contains(suffix(from: index + 1))) {
                suffixStart = index
                break
            }
        }
        guard let start = suffixStart, start > 0, start <= labels.count else { return nil }
        return suffix(from: start - 1)
    }

    /// The bundled list, or nil when only a placeholder is bundled.
    public static let bundled: PublicSuffixList? = {
        guard let url = resourceBundle.url(forResource: "public_suffix_list", withExtension: "dat"),
              let text = try? String(contentsOf: url, encoding: .utf8),
              !text.contains(placeholderMarker)
        else { return nil }
        let list = PublicSuffixList(listText: text)
        return list.isEmpty ? nil : list
    }()

    private final class BundleMarker {}

    private static var resourceBundle: Bundle {
        #if SWIFT_PACKAGE
        Bundle.module
        #else
        Bundle(for: BundleMarker.self)
        #endif
    }
}
