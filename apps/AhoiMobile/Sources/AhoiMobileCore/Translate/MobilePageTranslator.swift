import Foundation

// Locale normalization shared with the cross-platform script fixtures.
enum PageTranslationLanguage {
    /// Codes that stand for "no particular language".
    private static let placeholders: Set<Substring> = ["und", "mul", "mis", "zxx"]

    /// True when both name the same translation language: region and case do
    /// not matter, the two Chinese scripts do.
    static func same(_ left: Locale.Language, _ right: Locale.Language) -> Bool {
        guard let left = tag(left.maximalIdentifier) else { return false }
        return left == tag(right.maximalIdentifier)
    }

    /// A language tag reduced to what the framework tells apart ("en-US" is
    /// "en", "zh-TW" is "zh-Hant"), or nil when it names no language.
    static func tag(_ identifier: String) -> String? {
        let subtags = identifier.lowercased().split(
            omittingEmptySubsequences: false,
            whereSeparator: { $0 == "-" || $0 == "_" }
        )
        guard let language = subtags.first, (2...3).contains(language.count),
              language.allSatisfy({ $0.isASCII && $0.isLetter }),
              !placeholders.contains(language) else { return nil }
        guard language == "zh" else { return String(language) }
        if subtags.contains("hans") { return "zh-Hans" }
        if subtags.contains("hant") { return "zh-Hant" }
        let traditional = subtags.dropFirst().contains { ["tw", "hk", "mo"].contains($0) }
        return traditional ? "zh-Hant" : "zh-Hans"
    }
}
