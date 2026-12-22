import Foundation
import XCTest
@testable import AhoiMobileCore

final class MobileAddressPresentationTests: XCTestCase {
    func testCommandCalculatorMatchesOperatorPrecedenceAndLocalizedFormatting() {
        XCTAssertEqual(MobileCommandCalculator.answer("2+2*3", german: false), "8")
        XCTAssertEqual(MobileCommandCalculator.answer("(2+2)*3", german: false), "12")
        XCTAssertEqual(MobileCommandCalculator.answer("2+2=", german: false), "4")
        XCTAssertEqual(MobileCommandCalculator.answer("6 × 7", german: false), "42")
        XCTAssertEqual(MobileCommandCalculator.answer("50 − 8", german: false), "42")
        XCTAssertEqual(MobileCommandCalculator.answer("1,5+2", german: false), "3,5")
        XCTAssertEqual(MobileCommandCalculator.answer("1.5+2", german: true), "3,5")
        XCTAssertEqual(MobileCommandCalculator.answer("1/3", german: false), "0.3333333333")
    }

    func testCommandCalculatorRefusesNonArithmeticAndUnsafeInputs() {
        for input in [
            "", "42", "(42)", "2+", "1.2.3+1", "1.000,5+1", "1/0",
            "2^3", "2+x", "https://example.test/1+2", "2+2==",
            String(repeating: "(", count: 40) + "1+1" + String(repeating: ")", count: 40),
            "999999999999999*100+1-999999999999999*100",
        ] {
            XCTAssertNil(MobileCommandCalculator.answer(input, german: false), input)
        }
    }

    func testExplicitSearchEncodesAddressLikeTermsAndLeavesSchemesAlone() throws {
        let template = "https://example.test/search?q=%@"
        let url = try MobileBrowserInputRouter.searchURL("1.5+2&x=#", searchTemplate: template)
        XCTAssertEqual(url.absoluteString, "https://example.test/search?q=1.5%2B2%26x%3D%23")
        XCTAssertTrue(MobileBrowserInputRouter.prefersSearch("example.org"))
        XCTAssertFalse(MobileBrowserInputRouter.prefersSearch("https://example.org"))
        XCTAssertFalse(MobileBrowserInputRouter.prefersSearch("javascript:alert(1.0)"))
        XCTAssertThrowsError(try MobileBrowserInputRouter.searchURL("x", searchTemplate: "file:///%@"))
    }

    func testFailedLoadPresentsTheTabsCommittedURL() {
        let committed = "https://committed.example/page"
        let live = URL(string: "https://live.example/other")
        XCTAssertEqual(
            MobileAddressPresentation.addressURL(pageFailed: true, tabURL: committed, pageURL: live),
            URL(string: committed)
        )
        XCTAssertEqual(
            MobileAddressPresentation.addressURL(pageFailed: false, tabURL: committed, pageURL: live),
            live
        )
        XCTAssertEqual(
            MobileAddressPresentation.addressURL(pageFailed: false, tabURL: committed, pageURL: nil),
            URL(string: committed)
        )
        XCTAssertNil(MobileAddressPresentation.addressURL(pageFailed: false, tabURL: nil, pageURL: nil))
    }

    func testNormalAddressShowsTheOriginWithItsPort() {
        let presentation = MobileAddressPresentation(
            isPrivate: false,
            url: URL(string: "https://example.test:8443/path?query=1")
        )
        XCTAssertEqual(presentation.originHost, "example.test:8443")
        XCTAssertEqual(presentation.label, "example.test:8443")
        XCTAssertEqual(presentation.accessibilityValue, "https://example.test:8443/path?query=1")
    }

    func testPrivateAddressNamesOnlyTheOrigin() {
        let presentation = MobileAddressPresentation(
            isPrivate: true,
            url: URL(string: "https://private.example/secret/path?token=abc")
        )
        for text in [presentation.label, presentation.accessibilityValue] {
            XCTAssertTrue(text.contains("private.example"), text)
            XCTAssertFalse(text.contains("secret"), text)
            XCTAssertFalse(text.contains("token"), text)
        }
    }

    func testOnlyHTTPSShowsTheLock() {
        XCTAssertEqual(
            MobileAddressPresentation(isPrivate: false, url: URL(string: "https://a.example")).securitySymbol,
            "lock.fill"
        )
        XCTAssertEqual(
            MobileAddressPresentation(isPrivate: false, url: URL(string: "http://a.example")).securitySymbol,
            "globe"
        )
        XCTAssertEqual(MobileAddressPresentation(isPrivate: false, url: nil).securitySymbol, "globe")
    }

    func testCommandHomepageUsesTheKnownOriginForADeepLinkPrefix() {
        let candidates = [
            "https://www.vossmedien.de/leistungen?q=a#web",
            "https://example.org/vossm",
        ]
        for input in ["vossm", "VOSM", "Voss"] {
            XCTAssertEqual(
                MobileCommandHomepage.match(input, candidates: candidates),
                URL(string: "https://www.vossmedien.de/")
            )
        }
    }

    func testCommandHomepageRetainsTheFirstKnownExactMatch() {
        XCTAssertEqual(
            MobileCommandHomepage.match("docs", candidates: [
                "http://docs.example.org:8000/read",
                "https://docs.other.example/guide",
            ]),
            URL(string: "http://docs.example.org:8000/")
        )
    }

    func testCommandHomepageDoesNotHijackLiteralOrUnsafeInput() {
        let candidates = [
            "https://vossmedien.de/news",
            "https://vossmarketing.example/info",
            "https://user:pass@private.example/hidden",
        ]
        for input in ["", "vosm", "voss medien", "vossmedien.de", "vossmedien.de/news",
                      "https://vossmedien.de", "@history", "!voss", ">voss", "private"] {
            XCTAssertNil(MobileCommandHomepage.match(input, candidates: candidates), input)
        }
    }

    func testCommandHomepageRejectsAmbiguousRepeatedLetterTypo() {
        XCTAssertNil(MobileCommandHomepage.match("vosm", candidates: [
            "https://vossmedien.de/leistungen",
            "https://vossmart.example/",
        ]))
    }

    func testCommandHomepageLetsALaterExactPrefixWinOverFuzzyAmbiguity() {
        XCTAssertEqual(MobileCommandHomepage.match("vosm", candidates: [
            "https://vossmedien.de/leistungen",
            "https://vossmart.example/",
            "https://vosm.example/deep",
        ]), URL(string: "https://vosm.example/"))
    }

    func testCommandHomepageIgnoresLocalhost() {
        XCTAssertNil(MobileCommandHomepage.match("local", candidates: ["https://localhost/deep"]))
    }

    func testCommandShortcutResolvesBangWithEncodedTermsAndGermanWikipedia() throws {
        let youtube = try XCTUnwrap(MobileCommandShortcut.match(
            "!yt  ostsee wellen ", german: false, bangs: true, documents: true
        ))
        XCTAssertEqual(youtube.title, "ostsee wellen")
        XCTAssertEqual(youtube.url, URL(string: "https://www.youtube.com/results?search_query=ostsee+wellen"))
        let wikipedia = try XCTUnwrap(MobileCommandShortcut.match(
            "C++ & Rust !W", german: true, bangs: true, documents: true
        ))
        XCTAssertEqual(wikipedia.title, "C++ & Rust")
        XCTAssertEqual(wikipedia.url, URL(string: "https://de.wikipedia.org/w/index.php?search=C%2B%2B+%26+Rust"))
    }

    func testCommandShortcutHonorsBothFeatureSwitchesAndDesktopDocumentNames() throws {
        XCTAssertNil(MobileCommandShortcut.match("!g Ahoi", german: false, bangs: false, documents: true))
        XCTAssertNil(MobileCommandShortcut.match("doc.new", german: false, bangs: true, documents: false))
        let document = try XCTUnwrap(MobileCommandShortcut.match(
            " HTTPS://DOC.NEW/ ", german: true, bangs: true, documents: true
        ))
        XCTAssertEqual(document.title, "Neues Google-Dokument")
        XCTAssertEqual(document.url, URL(string: "https://doc.new/"))
    }

    func testCommandShortcutRejectsUnknownBangAndUnsafeDocumentForms() {
        for input in ["!nope ostsee", "! w ostsee", "doc.new/path", "doc.new?x=1", "ftp://doc.new"] {
            XCTAssertNil(MobileCommandShortcut.match(input, german: false, bangs: true, documents: true), input)
        }
    }

    func testCommandInputResolvesUnitsAndCurrencyOnlyFromDatedLocalRates() {
        let length = MobileCommandInput.resolve("15 km in meilen", german: true, bangs: true, documents: true, currency: nil)
        guard case let .conversion(result) = length else { return XCTFail("expected conversion") }
        XCTAssertEqual(result.outputUnit, "mi")
        XCTAssertEqual(NSDecimalNumber(decimal: result.output).doubleValue, 9.3206, accuracy: 0.0001)

        let rates = MobileCommandCurrencySnapshot(date: "2026-12-21", rates: ["USD": Decimal(string: "1.2")!])
        let currency = MobileCommandInput.resolve("12 USD to EUR", german: false, bangs: true, documents: true, currency: rates)
        guard case let .conversion(converted) = currency else { return XCTFail("expected currency") }
        XCTAssertEqual(converted.output, 10)
        XCTAssertEqual(converted.outputUnit, "EUR")
        XCTAssertEqual(MobileCommandInput.resolve("12 USD to EUR", german: false, bangs: true, documents: true, currency: nil), .none)
    }

    func testCommandInputKeepsCommandsAndWorkspacesLocal() {
        XCTAssertEqual(
            MobileCommandInput.resolve(">downloads", german: false, bangs: true, documents: true, currency: nil),
            .directive(.command("downloads"))
        )
        XCTAssertEqual(
            MobileCommandInput.resolve("@ Studio", german: false, bangs: true, documents: true, currency: nil),
            .directive(.workspace("Studio"))
        )
    }
}
