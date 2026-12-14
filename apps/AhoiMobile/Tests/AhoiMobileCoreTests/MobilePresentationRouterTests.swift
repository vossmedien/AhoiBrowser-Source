import XCTest
@testable import AhoiMobileCore

final class MobilePresentationRouterTests: XCTestCase {
    func testIdleRouterPresentsImmediately() {
        let router = MobilePresentationRouter()
        router.present(.address)
        XCTAssertEqual(router.presentation, .address)
        XCTAssertNil(router.queued)
    }

    func testPresentingTheSamePresentationTwiceIsIdempotent() {
        let router = MobilePresentationRouter(presentation: .tabs)
        router.present(.tabs)
        XCTAssertEqual(router.presentation, .tabs)
        XCTAssertNil(router.queued)
    }

    func testSheetHandoverQueuesTheSuccessorUntilDismissal() {
        let router = MobilePresentationRouter(presentation: .browserActions)
        router.present(.library)
        XCTAssertNil(router.presentation, "the first sheet must dismiss first")
        XCTAssertEqual(router.queued, .library)
        router.completeDismissal()
        XCTAssertEqual(router.presentation, .library)
        XCTAssertNil(router.queued)
    }

    func testHandoverKeepsExactlyOnePresentation() {
        let router = MobilePresentationRouter(presentation: .address)
        router.present(.tabs)
        XCTAssertNil(router.presentation)
        router.completeDismissal()
        XCTAssertEqual(router.presentation, .tabs)
        XCTAssertNil(router.queued)
        XCTAssertTrue(router.hasPresentation)
    }

    func testDialogReplacementDoesNotWaitForASheetDismissal() {
        let router = MobilePresentationRouter(presentation: .clearPrivateTabs)
        router.present(.address)
        XCTAssertEqual(router.presentation, .address)
        XCTAssertNil(router.queued)
    }

    func testDismissMatchesOnlyTheActivePresentation() {
        let router = MobilePresentationRouter(presentation: .settings)
        router.dismiss(.downloads)
        XCTAssertEqual(router.presentation, .settings)
        router.dismiss(.settings)
        XCTAssertNil(router.presentation)
    }

    func testSecondRequestDuringDismissalReplacesTheQueuedSuccessor() {
        let router = MobilePresentationRouter(presentation: .browserActions)
        router.present(.history)
        // A second request arrives while the first sheet is still dismissing.
        router.present(.settings)
        XCTAssertNil(router.presentation,
                     "the sheet slot must stay empty during the dismissal animation")
        XCTAssertEqual(router.queued, .settings)
        router.completeDismissal()
        XCTAssertEqual(router.presentation, .settings)
        XCTAssertNil(router.queued)
    }

    func testRepeatedRequestDuringDismissalIsIdempotent() {
        let router = MobilePresentationRouter(presentation: .tabs)
        router.present(.library)
        router.present(.library)
        XCTAssertNil(router.presentation)
        XCTAssertEqual(router.queued, .library)
        router.completeDismissal()
        XCTAssertEqual(router.presentation, .library)
    }

    func testDismissKeepsAQueuedSuccessor() {
        let router = MobilePresentationRouter(presentation: .browserActions)
        router.present(.history)
        XCTAssertEqual(router.queued, .history)
        // A late `false` from the dismissed sheet's own binding must not cancel
        // the handover that is already in flight.
        router.dismiss(.browserActions)
        XCTAssertNil(router.presentation)
        XCTAssertEqual(router.queued, .history)
        router.completeDismissal()
        XCTAssertEqual(router.presentation, .history)
    }

    func testCompleteDismissalWithoutQueueDoesNothing() {
        let router = MobilePresentationRouter(presentation: .address)
        router.dismiss(.address)
        router.completeDismissal()
        XCTAssertNil(router.presentation)
    }

    func testDismissAllClearsQueueAndPresentation() {
        let router = MobilePresentationRouter(presentation: .browserActions)
        router.present(.settings)
        router.dismissAll()
        XCTAssertNil(router.presentation)
        XCTAssertNil(router.queued)
        router.completeDismissal()
        XCTAssertNil(router.presentation)
    }

    func testSheetPresentationOnlyReportsSheetBackedCases() {
        XCTAssertEqual(MobilePresentationRouter(presentation: .library).sheetPresentation, .library)
        XCTAssertNil(MobilePresentationRouter(presentation: .clearWebsiteData).sheetRequest)
        XCTAssertTrue(MobilePresentation.allCases.filter(\.isSheet).allSatisfy {
            MobilePresentationRouter(presentation: $0).sheetPresentation == $0
        })
    }

    func testEveryActivationCarriesAFreshSheetIdentity() {
        let router = MobilePresentationRouter()
        router.present(.tabs)
        let first = router.sheetRequest
        XCTAssertNotNil(first)
        router.dismiss(.tabs)
        router.present(.tabs)
        let second = router.sheetRequest
        XCTAssertNotNil(second)
        XCTAssertEqual(first?.presentation, second?.presentation)
        XCTAssertNotEqual(first?.id, second?.id,
                          "a re-opened sheet needs a new identity after a forced dismissal")
    }

    func testDialogActivationsAlsoGetANewIdentity() {
        let router = MobilePresentationRouter(presentation: .clearPrivateTabs)
        let first = router.requestID
        router.present(.address)
        XCTAssertGreaterThan(router.requestID, first)
    }

    func testEveryPresentationHasAStableIdentifier() {
        XCTAssertEqual(Set(MobilePresentation.allCases.map(\.id)).count,
                       MobilePresentation.allCases.count)
    }
}
