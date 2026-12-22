import Foundation

public enum MobileBrowserPreferences {
    static let harborHapticsKey = "browser.harbor.haptics.enabled"
    public static let searchEngineKey = "AhoiMobile.Browser.SearchEngine"
    public static let globalPrivacyControlKey = "AhoiMobile.Device.GlobalPrivacyControlEnabled"
    /// Off until switched on; a display choice of this device, never synced.
    public static let unreadTabBadgeKey = "AhoiMobile.Device.UnreadTabBadgeEnabled"

    /// Device-local privacy choice, shared by Settings and every page policy.
    /// Deliberately independent of the library/account defaults used by search sync.
    static var standardDeviceDefaults: UserDefaults { .standard }
}

/// A deliberately small local evaluator for the address command sheet.
/// It has no symbols, variables, network access, or expression runtime.
enum MobileCommandCalculator {
    private static let maximumLength = 128
    private static let maximumNesting = 32
    private static let maximumDigits = 15
    private static let maximumDecimals = 10
    private static let maximumMagnitude = 1_000_000_000_000_000.0

    static func answer(_ input: String, german: Bool) -> String? {
        // Bound before materializing unicode scalars. Pasted text may be much
        // larger than the calculator's intentionally tiny grammar.
        guard !input.isEmpty, input.utf16.count <= maximumLength else { return nil }
        var text = Array(input.unicodeScalars)
        trim(&text)
        guard !text.isEmpty else { return nil }
        if text.last == "=" {
            text.removeLast()
        }
        guard !text.isEmpty else { return nil }

        var parser = Parser(text)
        guard let result = parser.parse(), parser.finished else { return nil }
        return format(result, decimalComma: german || parser.usesDecimalComma)
    }

    private static func trim(_ text: inout [UnicodeScalar]) {
        while text.first.map(isSpace) == true { text.removeFirst() }
        while text.last.map(isSpace) == true { text.removeLast() }
    }

    private static func isSpace(_ scalar: UnicodeScalar) -> Bool {
        scalar == " " || scalar == "\t" || scalar.value == 0x00A0
    }

    private static func inRange(_ value: Double) -> Double? {
        value.isFinite && abs(value) < maximumMagnitude ? value : nil
    }

    private static func powerOfTen(_ exponent: Int) -> Double {
        (0..<exponent).reduce(1.0) { value, _ in value * 10.0 }
    }

    private static func format(_ value: Double, decimalComma: Bool) -> String? {
        guard let value = inRange(value) else { return nil }
        let magnitude = abs(value)
        var whole = UInt64(floor(magnitude))
        let wholeDigits = String(whole).count
        let decimals = whole == 0
            ? maximumDecimals
            : min(maximumDecimals, maximumDigits - wholeDigits)
        guard decimals >= 0 else { return nil }

        let scale = powerOfTen(decimals)
        var fraction = UInt64(((magnitude - Double(whole)) * scale).rounded())
        if fraction >= UInt64(scale) {
            fraction = 0
            whole += 1
        }

        var answer = String(whole)
        if fraction != 0 {
            var digits = String(fraction)
            if digits.count < decimals {
                digits = String(repeating: "0", count: decimals - digits.count) + digits
            }
            while digits.last == "0" { digits.removeLast() }
            answer += decimalComma ? "," : "."
            answer += digits
        }
        return value < 0 && (whole != 0 || fraction != 0) ? "-" + answer : answer
    }

    private struct Parser {
        let text: [UnicodeScalar]
        var position = 0
        var binaryOperations = 0
        var usesDecimalComma = false

        init(_ text: [UnicodeScalar]) { self.text = text }

        var finished: Bool {
            var copy = self
            copy.skipSpaces()
            return copy.position == copy.text.count && binaryOperations > 0
        }

        mutating func parse() -> Double? { expression(depth: 0) }

        private mutating func skipSpaces() {
            while position < text.count && MobileCommandCalculator.isSpace(text[position]) {
                position += 1
            }
        }

        private mutating func peek() -> UnicodeScalar? {
            skipSpaces()
            return position < text.count ? text[position] : nil
        }

        private mutating func expression(depth: Int) -> Double? {
            guard var value = term(depth: depth) else { return nil }
            while let next = peek(), next == "+" || next == "-" || next.value == 0x2212 {
                position += 1
                guard let right = term(depth: depth) else { return nil }
                binaryOperations += 1
                guard let result = MobileCommandCalculator.inRange(
                    next == "+" ? value + right : value - right
                ) else { return nil }
                value = result
            }
            return value
        }

        private mutating func term(depth: Int) -> Double? {
            guard var value = factor(depth: depth) else { return nil }
            while let next = peek(), next == "*" || next == "/" || next.value == 0x00D7 || next.value == 0x00F7 {
                position += 1
                guard let right = factor(depth: depth) else { return nil }
                let divides = next == "/" || next.value == 0x00F7
                guard !divides || right != 0 else { return nil }
                binaryOperations += 1
                guard let result = MobileCommandCalculator.inRange(
                    divides ? value / right : value * right
                ) else { return nil }
                value = result
            }
            return value
        }

        private mutating func factor(depth: Int) -> Double? {
            guard depth <= MobileCommandCalculator.maximumNesting else { return nil }
            guard let next = peek() else { return nil }
            if next == "+" || next == "-" || next.value == 0x2212 {
                position += 1
                guard let value = factor(depth: depth + 1) else { return nil }
                return next == "+" ? value : -value
            }
            if next == "(" {
                position += 1
                guard let value = expression(depth: depth + 1), peek() == ")" else { return nil }
                position += 1
                return value
            }
            return number()
        }

        private mutating func number() -> Double? {
            skipSpaces()
            var mantissa: UInt64 = 0
            var digits = 0
            var decimals = 0
            var sawSeparator = false
            while position < text.count {
                let scalar = text[position]
                if scalar.value >= 48 && scalar.value <= 57 {
                    digits += 1
                    guard digits <= MobileCommandCalculator.maximumDigits else { return nil }
                    mantissa = mantissa * 10 + UInt64(scalar.value - 48)
                    if sawSeparator { decimals += 1 }
                    position += 1
                    continue
                }
                guard scalar == "." || scalar == "," else { break }
                guard !sawSeparator else { return nil }
                sawSeparator = true
                usesDecimalComma = usesDecimalComma || scalar == ","
                position += 1
            }
            guard digits > 0, (!sawSeparator || decimals > 0) else { return nil }
            return Double(mantissa) / MobileCommandCalculator.powerOfTen(decimals)
        }
    }
}

public enum MobileSearchEngine: String, CaseIterable, Identifiable, Sendable {
    case duckDuckGo
    case google
    case bing

    public var id: String { rawValue }

    public var searchTemplate: String {
#if DEBUG
        if let fixtureProvider = MobileSearchProviderFixtureOverride.active {
            return fixtureProvider.template
        }
#endif
        switch self {
        case .duckDuckGo:
            return "https://duckduckgo.com/?q=%@"
        case .google:
            return "https://www.google.com/search?q=%@"
        case .bing:
            return "https://www.bing.com/search?q=%@"
        }
    }

    public var localizedName: String {
#if DEBUG
        if let fixtureProvider = MobileSearchProviderFixtureOverride.active {
            return fixtureProvider.name
        }
#endif
        switch self {
        case .duckDuckGo:
            return "DuckDuckGo"
        case .google:
            return "Google"
        case .bing:
            return "Bing"
        }
    }

    public static func resolved(from rawValue: String) -> Self {
        Self(rawValue: rawValue) ?? .duckDuckGo
    }
}

#if DEBUG
private struct MobileSearchProviderFixtureOverride {
    private static let templateArgument = "-AhoiUITestSearchProviderTemplate"
    private static let nameArgument = "-AhoiUITestSearchProviderName"

    let name: String
    let template: String

    static var active: Self? {
        let arguments = ProcessInfo.processInfo.arguments
        guard let template = singleValue(after: templateArgument, in: arguments),
              let name = singleValue(after: nameArgument, in: arguments),
              isValid(name: name),
              isValid(template: template) else {
            return nil
        }
        return Self(name: name, template: template)
    }

    private static func singleValue(after key: String, in arguments: [String]) -> String? {
        let indices = arguments.indices.filter { arguments[$0] == key }
        guard indices.count == 1,
              let index = indices.first,
              arguments.indices.contains(index + 1) else {
            return nil
        }
        return arguments[index + 1]
    }

    private static func isValid(name: String) -> Bool {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        return !trimmed.isEmpty &&
            trimmed == name &&
            name.utf8.count <= 48 &&
            name.unicodeScalars.allSatisfy {
                !CharacterSet.controlCharacters.contains($0)
            }
    }

    private static func isValid(template: String) -> Bool {
        guard template.utf8.count <= 2_048,
              template.components(separatedBy: "%@").count == 2 else {
            return false
        }
        let candidate = template.replacingOccurrences(of: "%@", with: "ahoi-fixture-query")
        guard let components = URLComponents(string: candidate),
              components.scheme?.lowercased() == "https",
              let host = components.host?.lowercased(),
              host == "localhost" || host.hasSuffix(".localhost"),
              components.user == nil,
              components.password == nil,
              components.fragment == nil else {
            return false
        }
        return components.url != nil
    }
}
#endif

extension MobileBrowserInputRouter {
    /// An explicit web search must never infer a destination from dots in the query.
    static func searchURL(_ value: String, searchTemplate: String) throws -> URL {
        guard !value.isEmpty else { throw MobileBrowserInputError.empty }
        guard searchTemplate.contains("%@") else {
            throw MobileBrowserInputError.invalidSearchTemplate
        }
        let allowed = CharacterSet.urlQueryAllowed.subtracting(CharacterSet(charactersIn: "+&=#%"))
        guard let encoded = value.addingPercentEncoding(withAllowedCharacters: allowed),
              let searchURL = URL(string: searchTemplate.replacingOccurrences(of: "%@", with: encoded)) else {
            throw MobileBrowserInputError.invalidSearchTemplate
        }
        return try validateWebURL(searchURL)
    }
    static func prefersSearch(_ term: String) -> Bool {
        !term.contains(where: { $0.isWhitespace }) && URL(string: term)?.scheme == nil &&
            (term.contains(".") || term.lowercased() == "localhost")
    }
}
