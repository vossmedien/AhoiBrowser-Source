import UIKit
import XCTest
@testable import AhoiMobileCore

@MainActor
final class MobileTabPreviewStoreTests: XCTestCase {
    private let picture = UIGraphicsImageRenderer(size: CGSize(width: 4, height: 4)).image { _ in }

    func testPrivateTabsAndOtherPagesNeverShowAPicture() {
        let store = MobileTabPreviewStore()
        let privateTab = MobileTabRecord(url: "https://one.example/", mode: .privateBrowsing)
        store.store(picture, for: privateTab)
        XCTAssertNil(store.image(for: privateTab))

        var tab = MobileTabRecord(url: "https://one.example/", mode: .normal)
        store.store(picture, for: tab)
        XCTAssertNotNil(store.image(for: tab))
        tab.url = "https://two.example/"
        XCTAssertNil(store.image(for: tab), "An old picture must not stand for a new page.")
        tab.url = "https://one.example/"
        store.remove(tab.id)
        XCTAssertNil(store.image(for: tab))
    }

    func testOldestPictureLeavesWhenTheStoreIsFull() {
        let store = MobileTabPreviewStore()
        let tabs = (0...MobileTabPreviewStore.maximumCount).map {
            MobileTabRecord(url: "https://site\($0).example/", mode: .normal)
        }
        tabs.forEach { store.store(picture, for: $0) }
        XCTAssertNil(store.image(for: tabs[0]))
        XCTAssertTrue(tabs.dropFirst().allSatisfy { store.image(for: $0) != nil })
        store.removeAll()
        XCTAssertNil(store.image(for: tabs[1]))
    }

    func testCardImageKeepsTheTopAndTheCardShape() throws {
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        let page = UIGraphicsImageRenderer(size: CGSize(width: 1300, height: 4000), format: format)
            .image { context in
                UIColor.red.setFill()
                context.fill(CGRect(x: 0, y: 0, width: 1300, height: 1000))
                UIColor.blue.setFill()
                context.fill(CGRect(x: 0, y: 1000, width: 1300, height: 3000))
            }
        let card = try XCTUnwrap(MobileTabPreviewStore.cardImage(from: XCTUnwrap(page.pngData())))
        XCTAssertEqual(card.size.width, MobileTabPreviewStore.pixelWidth, accuracy: 1)
        XCTAssertEqual(
            card.size.width / card.size.height, MobileTabPreviewStore.aspectRatio, accuracy: 0.02
        )
        // A sidebar covers the first 30 percent. The card keeps its shape.
        let visible = try XCTUnwrap(MobileTabPreviewStore.cardImage(
            from: XCTUnwrap(page.pngData()), visibleOrigin: CGPoint(x: 0.3, y: 0.1)
        ))
        XCTAssertEqual(
            visible.size.width / visible.size.height, MobileTabPreviewStore.aspectRatio, accuracy: 0.02
        )
        XCTAssertNil(MobileTabPreviewStore.cardImage(from: Data("no picture".utf8)))
    }
}
