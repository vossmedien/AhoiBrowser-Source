import XCTest
@testable import AhoiMobileCore

final class MobilePageCaptureStoreTests: XCTestCase {
    func testOfflineRecordUsesOnlyItsUUIDForLocalFilenames() {
        let id = UUID(uuidString: "6EDCFA8E-95FD-4F12-8AA8-16E4ED6AB3E0")!
        let record = MobileOfflinePage(
            id: id,
            title: "Untrusted / title",
            sourceURL: URL(string: "https://example.test/a/../b")!,
            savedAt: .distantPast
        )

        XCTAssertEqual(record.documentFilename, "6edcfa8e-95fd-4f12-8aa8-16e4ed6ab3e0.pdf")
        XCTAssertEqual(record.previewFilename, "6edcfa8e-95fd-4f12-8aa8-16e4ed6ab3e0.png")
        XCTAssertFalse(record.documentFilename.contains("/"))
        XCTAssertFalse(record.previewFilename.contains("/"))
    }

    @MainActor
    func testDeletingUnlistedRecordDoesNotTouchItsPaths() throws {
        let directory = FileManager.default.temporaryDirectory
            .appendingPathComponent("capture-test-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = MobilePageCaptureStore(directory: directory)
        let record = MobileOfflinePage(
            id: UUID(), title: "Page", sourceURL: URL(string: "https://example.test")!, savedAt: .now
        )

        try store.delete(record)
        XCTAssertFalse(FileManager.default.fileExists(atPath: directory.path))
    }
}
