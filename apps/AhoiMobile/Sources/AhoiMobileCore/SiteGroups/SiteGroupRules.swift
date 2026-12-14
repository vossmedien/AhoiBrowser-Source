import Foundation

/// SITEGROUPS rule model (handoffs/site-groups-20261017/FEATURE-CONTRACT.md),
/// stored device-locally as JSON after `schemas/site-groups.schema.json`, the
/// same document the desktop profile pref holds (A1). Semantics equal the
/// desktop core `site_group_core.cc` and the reference
/// `tools/site_groups/check_fixtures.py`; both run
/// `fixtures/site-groups/matching-cases.json`.
public enum SiteGroupRuleKind: String, Codable, Sendable {
    case site
    case collection
}

public enum SiteGroupRuleOrigin: String, Codable, Sendable {
    case base
    case user
}

public struct SiteGroupRule: Codable, Equatable, Sendable {
    public var id: String
    public var kind: SiteGroupRuleKind
    public var name: String
    /// Canonical domains (`SiteGroupRules.isCanonicalDomain`).
    public var domains: [String]
    /// Palette key (`SiteGroupRules.paletteColors`).
    public var color: String
    /// Space (Workspace) UUIDs, lowercase; empty means every space.
    public var spaces: [String]
    public var enabled: Bool
    public var origin: SiteGroupRuleOrigin

    public init(
        id: String,
        kind: SiteGroupRuleKind = .site,
        name: String,
        domains: [String],
        color: String,
        spaces: [String] = [],
        enabled: Bool = true,
        origin: SiteGroupRuleOrigin = .user
    ) {
        self.id = id
        self.kind = kind
        self.name = name
        self.domains = domains
        self.color = color
        self.spaces = spaces
        self.enabled = enabled
        self.origin = origin
    }

    private enum CodingKeys: String, CodingKey, CaseIterable {
        case id, kind, name, domains, color, spaces, enabled, origin
    }

    public init(from decoder: Decoder) throws {
        try SiteGroupRules.rejectUnknownKeys(decoder, known: CodingKeys.allCases.map(\.rawValue))
        let container = try decoder.container(keyedBy: CodingKeys.self)
        id = try container.decode(String.self, forKey: .id)
        kind = try container.decode(SiteGroupRuleKind.self, forKey: .kind)
        name = try container.decode(String.self, forKey: .name)
        domains = try container.decode([String].self, forKey: .domains)
        color = try container.decode(String.self, forKey: .color)
        spaces = try container.decodeIfPresent([String].self, forKey: .spaces) ?? []
        enabled = try container.decode(Bool.self, forKey: .enabled)
        origin = try container.decode(SiteGroupRuleOrigin.self, forKey: .origin)
    }

    public func encode(to encoder: Encoder) throws {
        var container = encoder.container(keyedBy: CodingKeys.self)
        try container.encode(id, forKey: .id)
        try container.encode(kind, forKey: .kind)
        try container.encode(name, forKey: .name)
        try container.encode(domains, forKey: .domains)
        try container.encode(color, forKey: .color)
        if !spaces.isEmpty {
            try container.encode(spaces, forKey: .spaces)
        }
        try container.encode(enabled, forKey: .enabled)
        try container.encode(origin, forKey: .origin)
    }
}

public struct SiteGroupSettings: Codable, Equatable, Sendable {
    public static let version = 1

    public var threshold: Int
    public var rules: [SiteGroupRule]

    public init(threshold: Int = SiteGroupRules.thresholdOff, rules: [SiteGroupRule]) {
        self.threshold = threshold
        self.rules = rules
    }

    private enum CodingKeys: String, CodingKey, CaseIterable {
        case version, threshold, rules
    }

    /// Strict: unknown keys, another version, schema violations and SG-M3
    /// conflicts reject the whole document.
    public init(from decoder: Decoder) throws {
        try SiteGroupRules.rejectUnknownKeys(decoder, known: CodingKeys.allCases.map(\.rawValue))
        let container = try decoder.container(keyedBy: CodingKeys.self)
        guard try container.decode(Int.self, forKey: .version) == Self.version else {
            throw DecodingError.dataCorruptedError(
                forKey: .version, in: container, debugDescription: "unsupported version")
        }
        threshold = try container.decode(Int.self, forKey: .threshold)
        rules = try container.decode([SiteGroupRule].self, forKey: .rules)
        if let error = validationErrors().first {
            throw DecodingError.dataCorrupted(
                .init(codingPath: decoder.codingPath, debugDescription: error))
        }
    }

    public func encode(to encoder: Encoder) throws {
        var container = encoder.container(keyedBy: CodingKeys.self)
        try container.encode(Self.version, forKey: .version)
        try container.encode(threshold, forKey: .threshold)
        try container.encode(rules, forKey: .rules)
    }

    /// Fresh install: D4 base set, threshold off (D1).
    public static var defaults: SiteGroupSettings {
        SiteGroupSettings(rules: SiteGroupRules.baseRules)
    }

    /// SG-S2 "Basis-Set wiederherstellen": base rules return to the D4 state in
    /// front of the user's rules, which keep their relative order.
    public func restoringBaseSet() -> SiteGroupSettings {
        SiteGroupSettings(
            threshold: threshold,
            rules: SiteGroupRules.baseRules + rules.filter { $0.origin == .user })
    }

    /// Every schema and SG-M3 violation; empty when valid.
    public func validationErrors() -> [String] {
        var errors: [String] = []
        if !SiteGroupRules.isValidThreshold(threshold) {
            errors.append("threshold must be 0 or 2-10")
        }
        if rules.count > SiteGroupRules.maxRules {
            errors.append("too many rules")
        }
        var ids = Set<String>()
        var owners: [String: String] = [:]
        for rule in rules {
            errors += SiteGroupRules.validationErrors(of: rule)
            if !ids.insert(rule.id).inserted {
                errors.append("duplicate rule id \(rule.id)")
            }
            for domain in rule.domains {
                let key = rule.origin.rawValue + " " + domain
                if let owner = owners[key], owner != rule.id {
                    errors.append("\(domain) in \(owner) and \(rule.id) (SG-M3)")
                } else {
                    owners[key] = rule.id
                }
            }
        }
        return errors
    }
}

/// Rejection reasons of settings input; raw values equal the fixture codes.
public enum SiteGroupDomainInputError: String, Error, Sendable {
    case empty
    case scheme
    case path
    case invalid
    case ipLiteral = "ip_literal"
    case singleLabel = "single_label"
}

public enum SiteGroupRules {
    public static let thresholdOff = 0
    public static let thresholdRange = 2...10
    public static let maxRules = 100
    public static let maxDomainsPerRule = 50
    public static let maxSpacesPerRule = 100
    public static let maxNameLength = 80
    public static let baseRuleIDPrefix = "base-"
    public static let autoGroupKeyPrefix = "auto:"
    /// Chromium `TabGroupColorId` names (schema `paletteColor`).
    public static let paletteColors: Set<String> = [
        "grey", "blue", "red", "yellow", "green", "pink", "purple", "cyan", "orange",
    ]

    /// Decision D4 shipping state, in this order.
    public static let baseRules: [SiteGroupRule] = [
        SiteGroupRule(id: "base-youtube", name: "YouTube", domains: ["youtube.com"],
                      color: "red", origin: .base),
        SiteGroupRule(id: "base-reddit", name: "Reddit", domains: ["reddit.com"],
                      color: "orange", origin: .base),
        SiteGroupRule(id: "base-wikipedia", name: "Wikipedia", domains: ["wikipedia.org"],
                      color: "grey", origin: .base),
        SiteGroupRule(id: "base-x", name: "X", domains: ["x.com", "twitter.com"],
                      color: "blue", origin: .base),
        SiteGroupRule(id: "base-ki", kind: .collection, name: "KI",
                      domains: ["chatgpt.com", "claude.ai", "gemini.google.com"],
                      color: "purple", origin: .base),
    ]

    public static func isValidThreshold(_ threshold: Int) -> Bool {
        threshold == thresholdOff || thresholdRange.contains(threshold)
    }

    private static func isLowerAlnum(_ c: UInt8) -> Bool {
        (c >= 0x61 && c <= 0x7A) || (c >= 0x30 && c <= 0x39)
    }

    public static func isDNSLabel<S: StringProtocol>(_ label: S) -> Bool {
        let bytes = Array(label.utf8)
        guard let first = bytes.first, let last = bytes.last, bytes.count <= 63 else { return false }
        return isLowerAlnum(first) && isLowerAlnum(last)
            && bytes.allSatisfy { isLowerAlnum($0) || $0 == 0x2D }
    }

    /// Schema TLD alternative: [a-z]{2,63} or xn--[a-z0-9-]{1,59}.
    private static func isTopLabel<S: StringProtocol>(_ label: S) -> Bool {
        let bytes = Array(label.utf8)
        if label.hasPrefix("xn--") {
            let rest = bytes.dropFirst(4)
            return (1...59).contains(rest.count) && rest.allSatisfy { isLowerAlnum($0) || $0 == 0x2D }
        }
        return (2...63).contains(bytes.count) && bytes.allSatisfy { $0 >= 0x61 && $0 <= 0x7A }
    }

    /// Schema `domain`: lowercase ASCII LDH labels, at least two, Punycode IDN.
    public static func isCanonicalDomain(_ domain: String) -> Bool {
        guard (3...253).contains(domain.utf8.count) else { return false }
        let labels = domain.split(separator: ".", omittingEmptySubsequences: false)
        guard labels.count >= 2, let top = labels.last, isTopLabel(top) else { return false }
        return labels.dropLast().allSatisfy { isDNSLabel($0) }
    }

    public static func isRuleID(_ id: String) -> Bool {
        let bytes = Array(id.utf8)
        guard let first = bytes.first, bytes.count <= 64, isLowerAlnum(first) else { return false }
        return bytes.allSatisfy { isLowerAlnum($0) || $0 == 0x2D }
    }

    public static func isSpaceID(_ id: String) -> Bool {
        let bytes = Array(id.utf8)
        guard bytes.count == 36 else { return false }
        return bytes.enumerated().allSatisfy { index, c in
            [8, 13, 18, 23].contains(index)
                ? c == 0x2D
                : (c >= 0x30 && c <= 0x39) || (c >= 0x61 && c <= 0x66)
        }
    }

    static func validationErrors(of rule: SiteGroupRule) -> [String] {
        var errors: [String] = []
        let id = rule.id
        if !isRuleID(id) { errors.append("rule id '\(id)' is invalid") }
        if (rule.origin == .base) != id.hasPrefix(baseRuleIDPrefix) {
            errors.append("\(id): origin/prefix mismatch")
        }
        // JSON Schema counts code points.
        if !(1...maxNameLength).contains(rule.name.unicodeScalars.count) {
            errors.append("\(id): name length")
        }
        if !(1...maxDomainsPerRule).contains(rule.domains.count) {
            errors.append("\(id): domain count")
        }
        if Set(rule.domains).count != rule.domains.count {
            errors.append("\(id): duplicate domain")
        }
        for domain in rule.domains where !isCanonicalDomain(domain) {
            errors.append("\(id): domain '\(domain)' not canonical")
        }
        if !paletteColors.contains(rule.color) {
            errors.append("\(id): unknown color '\(rule.color)'")
        }
        if rule.spaces.count > maxSpacesPerRule || Set(rule.spaces).count != rule.spaces.count
            || !rule.spaces.allSatisfy(isSpaceID) {
            errors.append("\(id): invalid spaces")
        }
        return errors
    }

    // MARK: Hosts

    /// Groupable canonical host of a main-frame URL (SG-M4, SG-M5): http(s)
    /// only; lowercase, IDN as Punycode (Foundation IDNA encoding), port and
    /// one trailing dot ignored. Nil for every other URL.
    public static func host(forURLString string: String) -> String? {
        guard let components = URLComponents(string: string, encodingInvalidCharacters: true),
              let scheme = components.scheme?.lowercased(),
              scheme == "http" || scheme == "https",
              var host = components.encodedHost?.lowercased()
        else { return nil }
        if host.hasSuffix(".") { host.removeLast() }
        guard !host.isEmpty, !host.contains(".."), !host.contains("%") else { return nil }
        return host
    }

    public static func host(for url: URL) -> String? {
        host(forURLString: url.absoluteString)
    }

    public static func isIPLiteral(_ host: String) -> Bool {
        let bare = host.hasPrefix("[") && host.hasSuffix("]") ? String(host.dropFirst().dropLast()) : host
        var v4 = in_addr()
        var v6 = in6_addr()
        return inet_pton(AF_INET, bare, &v4) == 1 || inet_pton(AF_INET6, bare, &v6) == 1
    }

    /// Settings input (SG-S3, A7) to a canonical rule domain: trimmed, reduced
    /// to its host for an http(s) URL, rejected with a path or another scheme,
    /// and one leading "www." label dropped so a pasted address means the site.
    public static func normalizeRuleDomain(_ input: String) -> Result<String, SiteGroupDomainInputError> {
        let text = input.trimmingCharacters(in: .whitespacesAndNewlines)
        if text.isEmpty { return .failure(.empty) }
        let host: String?
        if let separator = text.range(of: "://") {
            let scheme = text[..<separator.lowerBound].lowercased()
            guard scheme == "http" || scheme == "https" else { return .failure(.scheme) }
            host = Self.host(forURLString: text)
        } else {
            if text.contains("/") { return .failure(.path) }
            // Characters a URL parser would read as port, userinfo, query or fragment.
            if text.contains(where: { ":?#@\\% ".contains($0) }) { return .failure(.invalid) }
            host = Self.host(forURLString: "http://" + text + "/")
        }
        guard let host else { return .failure(.invalid) }
        if isIPLiteral(host) { return .failure(.ipLiteral) }
        var labels = host.split(separator: ".", omittingEmptySubsequences: false)
        guard labels.allSatisfy({ isDNSLabel($0) }) else { return .failure(.invalid) }
        guard labels.count >= 2 else { return .failure(.singleLabel) }
        if labels.count > 2, labels[0] == "www" { labels.removeFirst() }
        let domain = labels.joined(separator: ".")
        // Like desktop: also the schema TLD pattern, so input that cannot be
        // stored is rejected before saving.
        return isCanonicalDomain(domain) ? .success(domain) : .failure(.invalid)
    }

    // MARK: Decoding support

    private struct AnyKey: CodingKey {
        var stringValue: String
        var intValue: Int? { nil }
        init(stringValue: String) { self.stringValue = stringValue }
        init?(intValue: Int) { nil }
    }

    static func rejectUnknownKeys(_ decoder: Decoder, known: [String]) throws {
        let container = try decoder.container(keyedBy: AnyKey.self)
        if let unknown = container.allKeys.first(where: { !known.contains($0.stringValue) }) {
            throw DecodingError.dataCorrupted(
                .init(codingPath: decoder.codingPath, debugDescription: "unexpected property \(unknown.stringValue)"))
        }
    }
}
