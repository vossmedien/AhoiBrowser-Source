import Combine
import Foundation
import NaturalLanguage
import Translation
import WebKit

// Page translation on the device (#65), the iOS counterpart of the desktop's
// overlay/chromium/src/ahoi/browser/translate. Apple's Translation framework
// translates with the language models installed on the device; nothing in
// this directory makes a network request.
//
// One MobilePageTranslator per tab lives in MobileBrowserController (see
// MobileBrowserControllerTranslation.swift); a committed navigation resets it.
// The page action and the issue alert are MobilePageTranslationViews.swift.

/// Why a page was not translated.
enum PageTranslationIssue: Equatable {
    case noText
    case sameLanguage(Locale.Language)
    /// The system can load the pair; `PageTranslationLanguageDownload` asks.
    case languagePackMissing(source: Locale.Language, target: Locale.Language)
    case unsupportedLanguages(source: Locale.Language, target: Locale.Language)
    case failed
}

/// Translates the text of one tab's page and puts the original back. Only a
/// call of `translate` starts a translation; nothing translates by itself.
@MainActor
final class MobilePageTranslator: ObservableObject {
    enum State {
        case idle
        case working
        case translated
    }

    @Published private(set) var state: State = .idle
    @Published private(set) var issue: PageTranslationIssue?

    private weak var page: WebPage?
    private var run: Task<Void, Never>?

    deinit {
        run?.cancel()
    }

    /// Translates `page` into `target`, by default the device's language.
    func translate(_ page: WebPage, to target: Locale.Language = Locale.current.language) {
        guard state == .idle else { return }
        self.page = page
        state = .working
        issue = nil
        run = Task { [weak self] in
            let issue = await Self.translate(page, to: target)
            if issue != nil, !Task.isCancelled {
                _ = try? await Self.call(PageTextScript.restore, on: page)
            }
            // showOriginal() and reset() cancel: they have set the state.
            guard let self, !Task.isCancelled else { return }
            self.run = nil
            self.state = issue == nil ? .translated : .idle
            self.issue = issue
        }
    }

    /// Cancels a running translation and puts the page's own text back.
    func showOriginal() {
        guard state != .idle else { return }
        run?.cancel()
        run = nil
        state = .idle
        guard let page else { return }
        Task {
            _ = try? await Self.call(PageTextScript.restore, on: page)
        }
    }

    /// The tab shows another document: there is nothing to restore. A page
    /// that later returns from the back/forward cache restores itself.
    func reset() {
        run?.cancel()
        run = nil
        page = nil
        state = .idle
        issue = nil
    }

    func dismissIssue() {
        issue = nil
    }

    // MARK: - One translation

    private static let languageSampleBytes = 2000

    /// Nil when the whole page was translated.
    private static func translate(
        _ page: WebPage,
        to requestedTarget: Locale.Language
    ) async -> PageTranslationIssue? {
        // The framework knows languages, not regions: "de-CH" asks for "de".
        guard let target = PageTranslationLanguage.tag(requestedTarget.maximalIdentifier)
            .map(Locale.Language.init(identifier:)) else {
            return .failed
        }
        // Names this run inside the document it read, so that an answer never
        // counts as written in a document that was loaded since.
        let run = UUID().uuidString
        guard let extracted = try? await call(
            PageTextScript.extract,
            arguments: [
                "run": run,
                "maxNodes": PageTextScript.maximumNodes,
                "maxCharacters": PageTextScript.maximumCharacters,
            ],
            on: page
        ), let text = PageText(scriptResult: extracted) else {
            return .failed
        }
        var plan = PageTranslationPlan(nodes: text.nodes)
        guard plan.batchCount > 0 else { return .noText }
        guard let source = PageTranslationLanguage.detect(
            sample: plan.languageSample(maxBytes: languageSampleBytes),
            hint: text.languageHint
        ) else {
            return .failed
        }
        if PageTranslationLanguage.same(source, target) {
            return .sameLanguage(target)
        }
        switch await LanguageAvailability().status(from: source, to: target) {
        case .installed:
            break
        case .supported:
            return .languagePackMissing(source: source, target: target)
        case .unsupported:
            return .unsupportedLanguages(source: source, target: target)
        @unknown default:
            return .unsupportedLanguages(source: source, target: target)
        }

        // From the top of the page, each answer written as it arrives.
        for batch in 0..<plan.batchCount {
            guard !Task.isCancelled else { return .failed }
            let translated: [String]
            do {
                translated = try await translate(plan.batchTexts(batch), from: source, to: target)
            } catch TranslationError.notInstalled {
                return .languagePackMissing(source: source, target: target)
            } catch {
                return .failed
            }
            guard !Task.isCancelled else { return .failed }
            let updates = plan.complete(batch: batch, translations: translated)
            guard !updates.isEmpty else { continue }
            let written = try? await call(
                PageTextScript.apply,
                arguments: ["run": run, "updates": updates.map { [$0.id, $0.text] as [Any] }],
                on: page
            ) as? Int
            // Nil: the script failed. Negative: the page is another document.
            guard let written, written >= 0 else { return .failed }
        }
        return nil
    }

    /// `init(installedSource:target:)` needs no view and cannot ask for a
    /// download: a missing language is an error here, never a system prompt.
    private nonisolated static func translate(
        _ texts: [String],
        from source: Locale.Language,
        to target: Locale.Language
    ) async throws -> [String] {
        let session = TranslationSession(installedSource: source, target: target)
        let requests = texts.enumerated().map { index, text in
            TranslationSession.Request(sourceText: text, clientIdentifier: String(index))
        }
        // A text the framework leaves out keeps its original wording.
        var translated = texts
        for response in try await session.translations(from: requests) {
            if let identifier = response.clientIdentifier, let index = Int(identifier),
               translated.indices.contains(index) {
                translated[index] = response.targetText
            }
        }
        return translated
    }

    private static func call(
        _ functionBody: String,
        arguments: [String: Any] = [:],
        on page: WebPage
    ) async throws -> Any? {
        try await page.callJavaScript(
            functionBody,
            arguments: arguments,
            contentWorld: PageTextScript.contentWorld
        )
    }
}

enum PageTranslationLanguage {
    /// The language NaturalLanguage finds in `sample`. A page's own `lang`
    /// attribute is only the fallback: it is wrong often enough (an English
    /// template around German text) that the text itself decides when the
    /// recognizer is confident.
    static func detect(sample: String, hint: String) -> Locale.Language? {
        let recognizer = NLLanguageRecognizer()
        recognizer.processString(sample)
        if let language = recognizer.dominantLanguage, language != .undetermined {
            let confidence = recognizer.languageHypotheses(withMaximum: 1)[language] ?? 0
            if confidence >= 0.5 || tag(hint) == nil {
                return Locale.Language(identifier: language.rawValue)
            }
        }
        return tag(hint).map(Locale.Language.init(identifier:))
    }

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

extension PageTranslationIssue {
    /// The desktop's wording (translate_strings.cc), with "device" for "Mac".
    var message: String {
        let display = Locale.current
        func name(_ language: Locale.Language) -> String {
            display.localizedString(forIdentifier: language.minimalIdentifier)
                ?? language.minimalIdentifier
        }
        switch self {
        case .noText:
            return CompanionL10n.string(
                "browser.translate.issue.no_text",
                fallback: "No translatable text was found on this page."
            )
        case .sameLanguage(let language):
            return CompanionL10n.format(
                "browser.translate.issue.same_language",
                fallback: "This page is already in %@.",
                name(language)
            )
        case .languagePackMissing(let source, let target):
            return CompanionL10n.format(
                "browser.translate.issue.pack_missing",
                fallback: "No language pack for %1$@ to %2$@ is installed on this device. "
                    + "Load Language Pack asks iOS to download it; then choose Translate Page again.",
                name(source), name(target)
            )
        case .unsupportedLanguages(let source, let target):
            return CompanionL10n.format(
                "browser.translate.issue.unsupported",
                fallback: "This device cannot translate %1$@ to %2$@.",
                name(source), name(target)
            )
        case .failed:
            return CompanionL10n.string(
                "browser.translate.issue.failed", fallback: "The translation failed."
            )
        }
    }

    /// The pair the system can download, when that is what is missing.
    var missingLanguagePair: PageTranslationLanguagePair? {
        guard case .languagePackMissing(let source, let target) = self else { return nil }
        return PageTranslationLanguagePair(source: source, target: target)
    }
}
