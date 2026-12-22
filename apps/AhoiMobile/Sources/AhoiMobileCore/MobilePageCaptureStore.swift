import Foundation
import Combine
import UIKit
import WebKit

struct MobileOfflinePage: Codable, Identifiable, Equatable {
    let id: UUID
    let title: String
    let sourceURL: URL
    let savedAt: Date

    var documentFilename: String { "\(id.uuidString.lowercased()).pdf" }
    var previewFilename: String { "\(id.uuidString.lowercased()).png" }
}

enum MobilePageCaptureScope: Sendable {
    case fullPage
    case viewport
}

@MainActor
final class MobilePageCaptureStore: ObservableObject {
    static let shared = MobilePageCaptureStore()
    static let maximumDocumentBytes = 32 * 1_024 * 1_024
    static let maximumImageBytes = 24 * 1_024 * 1_024

    @Published private(set) var offlinePages: [MobileOfflinePage] = []

    private let directory: URL
    private let archiveURL: URL
    private let fileManager: FileManager
    private let encoder = JSONEncoder()
    private let decoder = JSONDecoder()

    init(
        directory: URL? = nil,
        fileManager: FileManager = .default
    ) {
        self.fileManager = fileManager
        let base = directory ?? fileManager.urls(
            for: .applicationSupportDirectory, in: .userDomainMask
        )[0].appendingPathComponent("AhoiBrowser/OfflinePages", isDirectory: true)
        self.directory = base.standardizedFileURL
        archiveURL = base.appendingPathComponent("index-v1.json", isDirectory: false)
        encoder.outputFormatting = [.sortedKeys]
        encoder.dateEncodingStrategy = .millisecondsSince1970
        decoder.dateDecodingStrategy = .millisecondsSince1970
        load()
    }

    func saveOfflineCopy(from page: WebPage) async throws {
        guard let sourceURL = MobilePageLink.safeURL(page.url), !page.isLoading else {
            throw MobilePageCaptureError.unavailable
        }
        guard let pageHeight = try await page.callJavaScript(
            "return document.documentElement.scrollHeight", contentWorld: .world(name: "AhoiCapture")
        ) as? NSNumber, pageHeight.doubleValue > 0, pageHeight.doubleValue <= 24_000 else {
            throw MobilePageCaptureError.tooLarge
        }
        let pdf = try await page.exported(as: .pdf(region: .contents, allowTransparentBackground: false))
        guard pdf.count > 0, pdf.count <= Self.maximumDocumentBytes else {
            throw MobilePageCaptureError.tooLarge
        }
        let record = MobileOfflinePage(
            id: UUID(), title: Self.title(page.title, sourceURL: sourceURL),
            sourceURL: sourceURL, savedAt: .now
        )
        guard MobilePageLink.safeURL(page.url) == sourceURL, !page.isLoading else {
            throw MobilePageCaptureError.unavailable
        }
        try prepareDirectory()
        try pdf.write(to: documentURL(for: record), options: [.atomic])
        offlinePages.insert(record, at: 0)
        do {
            try persist()
        } catch {
            offlinePages.removeAll { $0.id == record.id }
            try? fileManager.removeItem(at: documentURL(for: record))
            throw error
        }
        if let preview = try? await imageData(from: page, scope: .viewport, targetWidth: 256),
           preview.count <= Self.maximumImageBytes, offlinePages.contains(record),
           MobilePageLink.safeURL(page.url) == sourceURL, !page.isLoading {
            try? preview.write(to: directory.appendingPathComponent(record.previewFilename), options: [.atomic])
            objectWillChange.send()
        }
    }

    func captureImage(from page: WebPage, scope: MobilePageCaptureScope) async throws -> UIImage {
        guard MobilePageLink.safeURL(page.url) != nil, !page.isLoading else {
            throw MobilePageCaptureError.unavailable
        }
        let data = try await imageData(from: page, scope: scope)
        guard data.count <= Self.maximumImageBytes, let image = UIImage(data: data) else {
            throw MobilePageCaptureError.tooLarge
        }
        return image
    }

    func documentURL(for record: MobileOfflinePage) -> URL {
        directory.appendingPathComponent(record.documentFilename, isDirectory: false)
    }

    func previewURL(for record: MobileOfflinePage) -> URL? {
        let url = directory.appendingPathComponent(record.previewFilename, isDirectory: false)
        return fileManager.fileExists(atPath: url.path) ? url : nil
    }

    func delete(_ record: MobileOfflinePage) throws {
        guard offlinePages.contains(record) else { return }
        for url in [documentURL(for: record), directory.appendingPathComponent(record.previewFilename)] {
            if fileManager.fileExists(atPath: url.path) { try fileManager.removeItem(at: url) }
        }
        offlinePages.removeAll { $0.id == record.id }
        try persist()
    }

    private func imageData(from page: WebPage, scope: MobilePageCaptureScope, targetWidth: CGFloat = 1_440) async throws -> Data {
        let metrics = try await page.callJavaScript(
            "return ({x:scrollX,y:scrollY,width:innerWidth,height:innerHeight,fullHeight:document.documentElement.scrollHeight})",
            contentWorld: .world(name: "AhoiCapture")
        ) as? [String: Any]
        guard let metrics, let width = (metrics["width"] as? NSNumber)?.doubleValue, width > 0 else {
            throw MobilePageCaptureError.unavailable
        }
        let rectangle: CGRect
        switch scope {
        case .fullPage:
            guard let height = (metrics["fullHeight"] as? NSNumber)?.doubleValue, height > 0 else {
                throw MobilePageCaptureError.unavailable
            }
            rectangle = CGRect(x: 0, y: 0, width: width, height: height)
        case .viewport:
            guard let x = (metrics["x"] as? NSNumber)?.doubleValue,
                  let y = (metrics["y"] as? NSNumber)?.doubleValue,
                  let height = (metrics["height"] as? NSNumber)?.doubleValue, height > 0 else {
                throw MobilePageCaptureError.unavailable
            }
            rectangle = CGRect(x: x, y: y, width: width, height: height)
        }
        // Exporting a 1,440 pt bitmap above this limit causes avoidable memory
        // pressure on long documents; the user can capture the viewport instead.
        let snapshotWidth = min(targetWidth, (12_000_000 * rectangle.width / rectangle.height).squareRoot().rounded(.down))
        guard snapshotWidth.isFinite, snapshotWidth >= min(targetWidth, 480) else {
            throw MobilePageCaptureError.tooLarge
        }
        return try await page.exported(as: .image(
            region: .rect(rectangle), allowTransparentBackground: false,
            snapshotWidth: snapshotWidth, afterScreenUpdates: true
        ))
    }

    private func load() {
        guard let data = AhoiSystemAppGroup.boundedRead(archiveURL, maximumBytes: 512 * 1_024),
              let records = try? decoder.decode([MobileOfflinePage].self, from: data) else { return }
        offlinePages = records.sorted { $0.savedAt > $1.savedAt }
    }

    private func prepareDirectory() throws {
        try fileManager.createDirectory(at: directory, withIntermediateDirectories: true)
        try fileManager.setAttributes(
            [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication],
            ofItemAtPath: directory.path
        )
    }

    private func persist() throws {
        try prepareDirectory()
        let data = try encoder.encode(offlinePages)
        guard data.count <= 512 * 1_024 else { throw MobilePageCaptureError.tooLarge }
        try data.write(to: archiveURL, options: [.atomic])
    }

    private static func title(_ title: String, sourceURL: URL) -> String {
        let normalized = MobileTabRecord.normalizedTitle(title)
        return normalized.isEmpty ? (sourceURL.host() ?? sourceURL.absoluteString) : normalized
    }
}

enum MobilePageCaptureError: Error {
    case unavailable
    case tooLarge
}
