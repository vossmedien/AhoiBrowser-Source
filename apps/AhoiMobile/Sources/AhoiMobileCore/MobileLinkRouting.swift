import Foundation

/// The Mac's routing of external links (`ahoi.navigation.link_routing`,
/// version 1) read on iOS (#36, V5.3): the same strict codec and the same
/// matcher as overlay/chromium/src/ahoi/browser/navigation/link_routing.cc.
/// No iOS editor and no format of its own. iOS reads the Mac's synchronized
/// setting record (#23) and never authors it.
public struct MobileLinkRoutingSettings: Equatable, Sendable {
    public static let version = 1

    public enum OpenMode: String, Equatable, Sendable {
        case normalTab = "normal_tab"
        /// The Mac's small window; iOS has none and opens a normal tab.
        case quickWindow = "quick_window"
    }

    public struct Rule: Equatable, Sendable {
        public var id: UUID
        public var enabled: Bool
        /// Canonical: lowercase, no trailing dot; an IP literal or
        /// "localhost" only matches exactly.
        public var host: String
        public var includeSubdomains: Bool
        /// Empty, or a canonical path starting with "/" without a trailing
        /// "/"; matches at segment boundaries only.
        public var pathPrefix: String
        public var targetWorkspaceID: UUID
        public var mode: OpenMode
    }

    public struct DefaultRoute: Equatable, Sendable {
        /// `nil`: the last active Workspace.
        public var targetWorkspaceID: UUID?
        public var mode: OpenMode
    }

    public var enabled = true
    /// Evaluated in order; the first enabled matching rule wins.
    public var rules: [Rule] = []
    public var defaultRoute = DefaultRoute(targetWorkspaceID: nil, mode: .normalTab)

    public init() {}

    /// Strict version-1 parse, like `ParseRoutingSettings`: an unknown version
    /// or a malformed top level yields default settings; a malformed or
    /// duplicate rule is dropped, never repaired.
    public init(jsonObject: Any) {
        guard let dict = jsonObject as? [String: Any],
              Self.int(dict["version"]) == Self.version,
              let enabled = Self.bool(dict["enabled"]),
              let rules = dict["rules"] as? [Any],
              let defaultDict = dict["default"] as? [String: Any],
              let defaultRoute = Self.decodeDefault(defaultDict) else { return }
        self.enabled = enabled
        self.defaultRoute = defaultRoute
        var ids = Set<UUID>()
        for value in rules {
            if let rule = Self.decodeRule(value), ids.insert(rule.id).inserted {
                self.rules.append(rule)
            }
        }
    }

    public init(json: Data) {
        self.init(jsonObject: (try? JSONSerialization.jsonObject(with: json)) ?? [:])
    }

    // MARK: Decoding

    private static func bool(_ value: Any?) -> Bool? {
        guard let number = value as? NSNumber,
              CFGetTypeID(number) == CFBooleanGetTypeID() else { return nil }
        return number.boolValue
    }

    /// `FindInt`: an integer, never a boolean or a floating-point number.
    private static func int(_ value: Any?) -> Int? {
        guard let number = value as? NSNumber,
              CFGetTypeID(number) != CFBooleanGetTypeID(),
              !CFNumberIsFloatType(number) else { return nil }
        return Int(exactly: number.doubleValue)
    }

    /// `base::Uuid::ParseLowercase`: only the lowercase canonical form.
    private static func lowercaseUUID(_ value: Any?) -> UUID? {
        guard let string = value as? String,
              let uuid = UUID(uuidString: string),
              uuid.uuidString.lowercased() == string else { return nil }
        return uuid
    }

    private static func decodeRule(_ value: Any) -> Rule? {
        guard let dict = value as? [String: Any],
              let id = lowercaseUUID(dict["id"]),
              let enabled = bool(dict["enabled"]),
              let host = dict["host"] as? String,
              let includeSubdomains = bool(dict["include_subdomains"]),
              let target = lowercaseUUID(dict["target_workspace_id"]),
              let mode = (dict["mode"] as? String).flatMap(OpenMode.init(rawValue:)) else { return nil }
        // Stored values must already be canonical; nothing is repaired.
        guard MobileLinkRouting.normalizedHost(host) == host else { return nil }
        var pathPrefix = ""
        if let path = dict["path_prefix"] {
            guard let string = path as? String,
                  MobileLinkRouting.normalizedPathPrefix(string) == string else { return nil }
            pathPrefix = string
        }
        return Rule(
            id: id, enabled: enabled, host: host, includeSubdomains: includeSubdomains,
            pathPrefix: pathPrefix, targetWorkspaceID: target, mode: mode
        )
    }

    private static func decodeDefault(_ dict: [String: Any]) -> DefaultRoute? {
        guard let target = dict["target"] as? String,
              let mode = (dict["mode"] as? String).flatMap(OpenMode.init(rawValue:)) else { return nil }
        if target == "last_active" { return DefaultRoute(targetWorkspaceID: nil, mode: mode) }
        guard let id = lowercaseUUID(target) else { return nil }
        return DefaultRoute(targetWorkspaceID: id, mode: mode)
    }
}

public enum MobileLinkRoute: Equatable, Sendable {
    /// Not an http(s) URL with a host, or routing is off: the app keeps its
    /// own behaviour.
    case notRoutable
    /// `target` `nil`: the last active Workspace. `rule` `nil`: the default.
    case routed(rule: Int?, target: UUID?, mode: MobileLinkRoutingSettings.OpenMode)
    /// The winning explicit target is not on this device; the Mac offers a
    /// chooser, iOS opens it like the last active Workspace.
    case needsTargetChoice(rule: Int?, unavailable: UUID, mode: MobileLinkRoutingSettings.OpenMode)
}

public enum MobileLinkRouting {
    /// `IsRoutableUrl`: only http/https URLs with a host.
    public static func isRoutable(_ url: URL) -> Bool {
        guard let scheme = url.scheme?.lowercased(), scheme == "http" || scheme == "https",
              let host = urlHost(url) else { return false }
        return !host.isEmpty
    }

    /// `ResolveRoute` with availability. Routing that is switched off routes
    /// nothing, like the Mac's dispatch.
    public static func resolve(
        _ settings: MobileLinkRoutingSettings,
        url: URL,
        availableWorkspaces: Set<UUID>
    ) -> MobileLinkRoute {
        guard settings.enabled, isRoutable(url) else { return .notRoutable }
        for (index, rule) in settings.rules.enumerated() where rule.enabled && matches(rule, url: url) {
            return finish(rule: index, target: rule.targetWorkspaceID, mode: rule.mode, available: availableWorkspaces)
        }
        return finish(
            rule: nil, target: settings.defaultRoute.targetWorkspaceID,
            mode: settings.defaultRoute.mode, available: availableWorkspaces
        )
    }

    private static func finish(
        rule: Int?, target: UUID?, mode: MobileLinkRoutingSettings.OpenMode, available: Set<UUID>
    ) -> MobileLinkRoute {
        if let target, !available.contains(target) {
            return .needsTargetChoice(rule: rule, unavailable: target, mode: mode)
        }
        return .routed(rule: rule, target: target, mode: mode)
    }

    /// `RuleMatchesUrl`, ignoring `enabled`. Query and fragment never take
    /// part; scheme (http/https) and port do not restrict a rule.
    public static func matches(_ rule: MobileLinkRoutingSettings.Rule, url: URL) -> Bool {
        guard isRoutable(url), !rule.host.isEmpty, let rawHost = urlHost(url) else { return false }
        let host = stripTrailingDot(rawHost)
        var hostMatches = host == rule.host
        if !hostMatches, rule.includeSubdomains, !isExactOnlyHost(rule.host),
           host.count > rule.host.count + 1 {
            // Label boundary: "a.example.com" matches, "notexample.com" and
            // "example.com.evil.net" never do.
            hostMatches = host.hasSuffix("." + rule.host)
        }
        guard hostMatches else { return false }
        guard !rule.pathPrefix.isEmpty else { return true }
        let path = urlPath(url)
        return path == rule.pathPrefix || path.hasPrefix(rule.pathPrefix + "/")
    }

    // MARK: Canonical forms

    /// `NormalizeRuleHost` for the hosts the Mac stores: lowercase ASCII
    /// (IDN as punycode), no port, path, userinfo or trailing dot; an IPv6
    /// literal in brackets. Anything else is not canonical. Narrower than
    /// GURL: a stored host with other characters GURL keeps ("+", "~", ...)
    /// is dropped on iOS.
    static func normalizedHost(_ input: String) -> String? {
        guard !input.isEmpty else { return nil }
        var candidate = input
        let bracketed = candidate.hasPrefix("[") && candidate.hasSuffix("]")
        if !bracketed, candidate.contains(":") { candidate = "[\(candidate)]" }
        if candidate.contains(where: { "/\\?#@ %".contains($0) }) { return nil }
        if candidate.hasPrefix("[") {
            let inner = candidate.dropFirst().dropLast()
            guard !inner.isEmpty, inner.contains(":"),
                  inner.allSatisfy({ $0.isHexDigit || $0 == ":" || $0 == "." }) else { return nil }
            return candidate.lowercased()
        }
        guard !candidate.contains(":") else { return nil }
        let host = stripTrailingDot(candidate.lowercased())
        guard !host.isEmpty, !host.hasSuffix("."),
              host.allSatisfy({ $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "-" || $0 == "_" || $0 == ".") }),
              !host.split(separator: ".", omittingEmptySubsequences: false).contains(where: \.isEmpty)
        else { return nil }
        // A purely numeric host is an IPv4 address; only the dotted quad is
        // canonical (GURL rewrites "1.2.3" or "0x7f.1").
        if host.allSatisfy({ $0.isNumber || $0 == "." }) {
            let parts = host.split(separator: ".")
            guard parts.count == 4, parts.allSatisfy({ part in
                Int(part).map { (0...255).contains($0) && String($0) == part } ?? false
            }) else { return nil }
        }
        return host
    }

    /// `NormalizeRulePathPrefix` for stored prefixes: "" and "/" give "",
    /// otherwise a path starting with "/" without query, fragment, dot
    /// segments or trailing "/".
    static func normalizedPathPrefix(_ input: String) -> String? {
        if input.isEmpty || input == "/" { return "" }
        guard input.hasPrefix("/"), !input.contains("?"), !input.contains("#"),
              !input.contains(" "), !input.contains("\\") else { return nil }
        let segments = input.split(separator: "/", omittingEmptySubsequences: false).dropFirst()
        guard !segments.contains(where: { $0 == "." || $0 == ".." }) else { return nil }
        var path = input
        while path.count > 1, path.hasSuffix("/") { path.removeLast() }
        return path == "/" ? "" : path
    }

    private static func isExactOnlyHost(_ host: String) -> Bool {
        host == "localhost" || host.hasPrefix("[") || host.allSatisfy { $0.isNumber || $0 == "." }
    }

    private static func stripTrailingDot(_ host: String) -> String {
        host.hasSuffix(".") ? String(host.dropLast()) : host
    }

    /// The URL's host close to GURL's spelling: lowercase, IDN as punycode,
    /// an IPv6 literal in brackets. Unlike GURL it does not rewrite a
    /// percent-encoded host, a short IPv4 form ("127.1") or an uncompressed
    /// IPv6 literal; such a link misses the rule and opens by the default.
    private static func urlHost(_ url: URL) -> String? {
        guard let host = URLComponents(url: url, resolvingAgainstBaseURL: false)?.encodedHost,
              !host.isEmpty else { return nil }
        let lowered = host.lowercased()
        return lowered.contains(":") && !lowered.hasPrefix("[") ? "[\(lowered)]" : lowered
    }

    /// GURL's path: escaped, "/" for an empty path, dot segments (also
    /// "%2e") resolved, as WebKit loads it.
    private static func urlPath(_ url: URL) -> String {
        let path = URLComponents(url: url, resolvingAgainstBaseURL: false)?.percentEncodedPath ?? ""
        guard !path.isEmpty else { return "/" }
        var output: [Substring] = []
        let segments = path.split(separator: "/", omittingEmptySubsequences: false).dropFirst()
        for (index, segment) in segments.enumerated() {
            let isLast = index == segments.count - 1
            switch segment.lowercased().replacingOccurrences(of: "%2e", with: ".") {
            case ".":
                if isLast { output.append("") }
            case "..":
                if !output.isEmpty { output.removeLast() }
                if isLast { output.append("") }
            default:
                output.append(segment)
            }
        }
        return "/" + output.joined(separator: "/")
    }
}

/// What the browser routes external links with: the settings and the
/// Workspaces this device has. `availableWorkspaces` names only Workspaces
/// a tab can open in as they are: a separated one only once its own data
/// store is registered, never one being retired. Set it before the session
/// loads, so a cold-start link is routed too.
public struct MobileLinkRoutingSource {
    public let settings: MobileLinkRoutingSettings
    public let availableWorkspaces: @MainActor () -> Set<UUID>

    public init(
        settings: MobileLinkRoutingSettings,
        availableWorkspaces: @escaping @MainActor () -> Set<UUID>
    ) {
        self.settings = settings
        self.availableWorkspaces = availableWorkspaces
    }
}

/// The Mac's routing as this device received it: the synchronized setting
/// (#23) and the Workspaces of the main snapshot it may open in.
public struct MobileSharedLinkRouting: Equatable, Sendable {
    public static let settingID = "ahoi.navigation.link_routing"

    public let settings: MobileLinkRoutingSettings
    public let workspaces: Set<UUID>

    /// Only a portable record of the catalog and only while the user shares
    /// browser settings; a reset (`null`) or no record routes nothing.
    public static func resolve(
        in snapshot: CompanionSnapshot, sharingEnabled: Bool
    ) -> Self? {
        guard sharingEnabled else { return nil }
        let recordID = CompanionBrowserSettingCatalog.recordID(for: settingID)
        guard let record = snapshot.productRecords.permittedSettings.first(where: {
            $0.id == recordID && CompanionBrowserSettingCatalog.isPortable($0)
        }), let value = try? JSONSerialization.jsonObject(
            with: Data(record.valueJSON.utf8), options: [.fragmentsAllowed]
        ), !(value is NSNull) else { return nil }
        return Self(
            settings: MobileLinkRoutingSettings(jsonObject: value),
            workspaces: Set(snapshot.visibleWorkspaces.map(\.id.rawValue))
        )
    }

    /// Separated Workspaces of their own zones are not in the main snapshot,
    /// so a rule naming one opens the link as before.
    public var source: MobileLinkRoutingSource {
        let workspaces = workspaces
        return MobileLinkRoutingSource(settings: settings) { workspaces }
    }
}
