import XCTest
@testable import AhoiMobileCore

/// The cases of the desktop's translate_segmenter_unittest.cc.
final class PageTranslationPlanTests: XCTestCase {
    private typealias Limits = PageTranslationPlan.Limits

    private func nodes(_ pairs: [(Int, String)]) -> [PageTextNode] {
        pairs.map { PageTextNode(id: $0.0, text: $0.1) }
    }

    /// Answers every text with "<text>" so a test sees what was translated.
    private func translateAll(_ plan: inout PageTranslationPlan) -> [PageTextNode] {
        (0..<plan.batchCount).flatMap { batch in
            plan.complete(batch: batch, translations: plan.batchTexts(batch).map { "<\($0)>" })
        }
    }

    func testLettersOfAnyScriptAreTranslatableAndSymbolsAreNot() {
        for text in ["Read more", "Über uns", "日本語", "Ελληνικά", "한국어", "12 items"] {
            XCTAssertTrue(PageTranslationPlan.hasTranslatableText(text), text)
        }
        for text in ["", "   ", "12,345.67", "→ • — … ×", "©2026", "😀👍", "\u{E900}"] {
            XCTAssertFalse(PageTranslationPlan.hasTranslatableText(text), text)
        }
    }

    func testKeepsSurroundingWhiteSpaceOfANode() {
        var plan = PageTranslationPlan(nodes: nodes([
            (1, "  Read more "), (2, "\n\tPrivacy\u{00A0}"), (3, "\u{3000}Next\u{200B}"),
        ]))
        XCTAssertEqual(plan.batchTexts(0), ["Read more", "Privacy", "Next"])
        XCTAssertEqual(translateAll(&plan), nodes([
            (1, "  <Read more> "), (2, "\n\t<Privacy>\u{00A0}"), (3, "\u{3000}<Next>\u{200B}"),
        ]))
    }

    func testLeavesOutNodesWithoutLettersAndTranslatesARepeatedTextOnce() {
        var empty = PageTranslationPlan(nodes: nodes([(1, "   "), (2, "42"), (3, "Home"), (4, " | ")]))
        XCTAssertEqual(empty.segments.count, 1)
        XCTAssertEqual(translateAll(&empty), nodes([(3, "<Home>")]))

        var repeated = PageTranslationPlan(nodes: nodes([
            (1, "Share"), (2, "Comment"), (3, " Share "), (4, "Share"),
        ]))
        XCTAssertEqual(repeated.batchTexts(0), ["Share", "Comment"])
        XCTAssertEqual(translateAll(&repeated), nodes([
            (1, "<Share>"), (2, "<Comment>"), (3, " <Share> "), (4, "<Share>"),
        ]))
    }

    func testFillsBatchesUpToTheSegmentAndByteLimits() {
        var segmentLimit = Limits()
        segmentLimit.maxBatchSegments = 2
        let bySegments = PageTranslationPlan(
            nodes: (1...5).map { PageTextNode(id: $0, text: "Text \(Character(UnicodeScalar(97 + $0)!))") },
            limits: segmentLimit
        )
        XCTAssertEqual(bySegments.batchCount, 3)
        XCTAssertEqual(bySegments.batchTexts(2), ["Text f"])
        XCTAssertEqual(bySegments.batchTexts(3), [])

        var byteLimit = Limits()
        byteLimit.maxBatchBytes = 20
        let byBytes = PageTranslationPlan(
            nodes: nodes([(1, "twelve bytes"), (2, "eleven byte"), (3, "short")]), limits: byteLimit
        )
        XCTAssertEqual(byBytes.batchCount, 2)
        XCTAssertEqual(byBytes.batchTexts(0), ["twelve bytes"])
        XCTAssertEqual(byBytes.batchTexts(1), ["eleven byte", "short"])
    }

    func testCutsALongNodeAtSentenceEndsThenSpacesThenCharacters() {
        var sentenceLimit = Limits()
        sentenceLimit.maxSegmentBytes = 24
        var sentences = PageTranslationPlan(
            nodes: nodes([(7, " First sentence here. Second sentence here! Third one? Last words\n")]),
            limits: sentenceLimit
        )
        XCTAssertEqual(sentences.batchTexts(0),
                       ["First sentence here.", "Second sentence here!", "Third one? Last words"])
        XCTAssertEqual(translateAll(&sentences), nodes([
            (7, " <First sentence here.> <Second sentence here!> <Third one? Last words>\n"),
        ]))

        var shortLimit = Limits()
        shortLimit.maxSegmentBytes = 16
        let fullStop = PageTranslationPlan(
            nodes: nodes([(1, "Sixteen bytes a. Then more.")]), limits: shortLimit
        )
        XCTAssertEqual(fullStop.batchTexts(0), ["Sixteen bytes a.", "Then more."])
        let ideographic = PageTranslationPlan(nodes: nodes([(1, "これは文。次の文だ。")]), limits: shortLimit)
        XCTAssertEqual(ideographic.batchTexts(0), ["これは文。", "次の文だ。"])
        let words = PageTranslationPlan(
            nodes: nodes([(1, "alpha beta gamma delta epsilon")]), limits: shortLimit
        )
        XCTAssertEqual(words.batchTexts(0), ["alpha beta gamma", "delta epsilon"])
        let kana = PageTranslationPlan(nodes: nodes([(2, "あいうえおかき")]), limits: shortLimit)
        XCTAssertEqual(kana.batchTexts(0), ["あいうえお", "かき"])
    }

    func testANodeIsCompleteOnlyWithAllItsBatchesInAnyOrder() {
        var limits = Limits()
        limits.maxSegmentBytes = 16
        limits.maxBatchSegments = 1
        var plan = PageTranslationPlan(
            nodes: nodes([(1, "One sentence. Two sentence."), (2, "Solo")]), limits: limits
        )
        XCTAssertEqual(plan.batchCount, 3)
        XCTAssertEqual(plan.complete(batch: 0, translations: ["Eins."]), [])
        XCTAssertEqual(plan.complete(batch: 1, translations: ["Zwei."]), nodes([(1, "Eins. Zwei.")]))
        XCTAssertEqual(plan.complete(batch: 2, translations: ["Allein"]), nodes([(2, "Allein")]))
        XCTAssertEqual(plan.complete(batch: 1, translations: ["Anders."]), [])

        var single = Limits()
        single.maxBatchSegments = 1
        var anyOrder = PageTranslationPlan(nodes: nodes([(1, "Yes"), (2, "No"), (3, "Yes")]), limits: single)
        XCTAssertEqual(anyOrder.complete(batch: 1, translations: ["Nein"]), nodes([(2, "Nein")]))
        XCTAssertEqual(anyOrder.complete(batch: 0, translations: ["Ja"]), nodes([(1, "Ja"), (3, "Ja")]))
    }

    func testAnswersKeepTheOriginalWhereTheyAreMissingEmptyOrUnchanged() {
        var plan = PageTranslationPlan(nodes: nodes([
            (1, "Alpha"), (2, " Beta "), (3, "Gamma"), (4, "Delta"),
        ]))
        XCTAssertEqual(plan.complete(batch: 0, translations: ["Eins", "", "  "]), nodes([(1, "Eins")]))
        XCTAssertEqual(plan.complete(batch: 9, translations: ["x"]), [])

        var spaced = PageTranslationPlan(nodes: nodes([(1, " Hello ")]))
        XCTAssertEqual(spaced.complete(batch: 0, translations: ["  Hallo\n"]), nodes([(1, " Hallo ")]))

        var unchanged = PageTranslationPlan(nodes: nodes([(1, "OK"), (2, "Cancel")]))
        XCTAssertEqual(unchanged.complete(batch: 0, translations: ["OK", "Abbrechen"]),
                       nodes([(2, "Abbrechen")]))

        var emptyPage = PageTranslationPlan(nodes: nodes([(1, " "), (2, "2026")]))
        XCTAssertEqual(emptyPage.batchCount, 0)
        XCTAssertEqual(emptyPage.languageSample(maxBytes: 100), "")
        XCTAssertEqual(emptyPage.complete(batch: 0, translations: []), [])
    }

    func testTheLanguageSamplePrefersRunningTextAndCutsBetweenCharacters() {
        let plan = PageTranslationPlan(nodes: nodes([
            (1, "Home"), (2, "A long paragraph of running text."), (3, "Login"), (4, "Another sentence."),
        ]))
        XCTAssertEqual(plan.languageSample(maxBytes: 57),
                       "A long paragraph of running text.\nAnother sentence.\nLogin")
        XCTAssertEqual(plan.languageSample(maxBytes: 40), "A long paragraph of running text.\nLogin")

        let kana = PageTranslationPlan(nodes: nodes([(1, "あいうえお")]))
        XCTAssertEqual(kana.languageSample(maxBytes: 8), "あい")
        XCTAssertEqual(kana.languageSample(maxBytes: 0), "")
    }

    func testLanguageTagsDropTheRegionButKeepTheChineseScript() {
        XCTAssertEqual(PageTranslationLanguage.tag("en-US"), "en")
        XCTAssertEqual(PageTranslationLanguage.tag("de_CH"), "de")
        XCTAssertEqual(PageTranslationLanguage.tag("zh-TW"), "zh-Hant")
        XCTAssertEqual(PageTranslationLanguage.tag("zh-Hans-HK"), "zh-Hans")
        XCTAssertEqual(PageTranslationLanguage.tag("zh"), "zh-Hans")
        XCTAssertNil(PageTranslationLanguage.tag("und"))
        XCTAssertNil(PageTranslationLanguage.tag(""))
        XCTAssertTrue(PageTranslationLanguage.same(
            Locale.Language(identifier: "de-AT"), Locale.Language(identifier: "de")
        ))
        XCTAssertFalse(PageTranslationLanguage.same(
            Locale.Language(identifier: "zh-Hans"), Locale.Language(identifier: "zh-Hant")
        ))
    }

    func testTheScriptResultParsesOnlyItsOwnShape() {
        let text = PageText(scriptResult: [
            "lang": "en", "nodes": [[0, "Title"] as [Any], [1, "Body"] as [Any]], "truncated": true,
        ] as [String: Any])
        XCTAssertEqual(text?.nodes, nodes([(0, "Title"), (1, "Body")]))
        XCTAssertEqual(text?.languageHint, "en")
        XCTAssertEqual(text?.truncated, true)
        XCTAssertNil(PageText(scriptResult: ["nodes": [[-1, "x"] as [Any]]] as [String: Any]))
        XCTAssertNil(PageText(scriptResult: ["nodes": [["1", "x"]]] as [String: Any]))
        XCTAssertNil(PageText(scriptResult: "nodes"))
    }

    /// The page script is the desktop's, character for character.
    func testThePageScriptIsTheDesktopsScript() throws {
        // Tests run on the Mac host, so the repository file is readable directly.
        var url = URL(fileURLWithPath: #filePath)
        for _ in 0..<5 { url.deleteLastPathComponent() }
        url.appendPathComponent("overlay/chromium/src/ahoi/browser/translate/page_text_script.cc")
        let source = try String(contentsOf: url, encoding: .utf8)
        let opening = "R\"js(\n"
        let start = try XCTUnwrap(source.range(of: opening)).upperBound
        let end = try XCTUnwrap(source.range(of: "\n)js\"", range: start..<source.endIndex)).lowerBound
        XCTAssertEqual(String(source[start..<end]), PageTextScript.library)
    }
}
