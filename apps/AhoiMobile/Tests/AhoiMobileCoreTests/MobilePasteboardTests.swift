import UIKit
import XCTest
@testable import AhoiMobileCore

@MainActor
final class MobilePasteboardTests: XCTestCase {
    func testOnlyPrivateCopiesStayOnThisDevice() {
        XCTAssertEqual(MobilePasteboard.options(isPrivate: true)[.localOnly] as? Bool, true)
        XCTAssertTrue(MobilePasteboard.options(isPrivate: false).isEmpty)
    }

    /// Every write goes through the helper or states its own local-only option.
    func testNoSourceWritesTheSharedClipboardDirectly() throws {
        let sources = URL(filePath: #filePath).deletingLastPathComponent()
            .appending(path: "../../Sources/AhoiMobileCore").standardizedFileURL
        guard let files = try? FileManager.default.contentsOfDirectory(at: sources, includingPropertiesForKeys: nil) else {
            throw XCTSkip("Sources are not available on this device.")
        }
        for file in files where file.pathExtension == "swift" && file.lastPathComponent != "MobilePasteboard.swift" {
            let text = try String(contentsOf: file, encoding: .utf8)
            for line in text.split(separator: "\n") where line.contains("UIPasteboard.general") {
                let reads = line.contains("= UIPasteboard.general")
                XCTAssertTrue(reads || line.contains(".localOnly: true"), "\(file.lastPathComponent): \(line)")
            }
        }
    }
}
