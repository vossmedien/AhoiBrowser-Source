import Foundation
import XCTest
@testable import AhoiMobileCore

final class MobileSessionFailureTests: XCTestCase {
    func testFileStoreRejectsCorruptUnsupportedAndOversizedSessions() async throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(
            "AhoiMobileSessionFailureTests-\(UUID())",
            isDirectory: true
        )
        try FileManager.default.createDirectory(
            at: directory,
            withIntermediateDirectories: true
        )
        defer { try? FileManager.default.removeItem(at: directory) }
        let fileURL = directory.appendingPathComponent("session.json")
        let store = FileMobileBrowserSessionStore(fileURL: fileURL)

        try Data("not-json".utf8).write(to: fileURL, options: .atomic)
        await assertLoadError(store, equals: .invalidSnapshot)

        let incompatible = MobileBrowserSessionSnapshot(
            schemaVersion: MobileBrowserSessionSnapshot.currentSchemaVersion + 1,
            tabs: [],
            selectedTabID: nil
        )
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .millisecondsSince1970
        try encoder.encode(incompatible).write(to: fileURL, options: .atomic)
        await assertLoadError(store, equals: .unsupportedSchema)

        FileManager.default.createFile(atPath: fileURL.path, contents: nil)
        let handle = try FileHandle(forWritingTo: fileURL)
        try handle.truncate(atOffset: 64 * 1_024 * 1_024 + 1)
        try handle.close()
        await assertLoadError(store, equals: .invalidSnapshot)
    }

    @MainActor
    func testHTTPChallengeCannotReplaceAnotherHostOrReuseCredentials() async {
        let coordinator = MobileHTTPAuthenticationCoordinator()
        let tab = UUID()
        let first = MobileHTTPAuthenticationRequest(
            tabID: tab, host: "one.example", realm: nil,
            isPrivate: true, isSecure: true, previousFailureCount: 0
        )
        let other = MobileHTTPAuthenticationRequest(
            tabID: tab, host: "two.example", realm: nil,
            isPrivate: true, isSecure: true, previousFailureCount: 0
        )
        let waiting = Task { await coordinator.request(first) }
        for _ in 0..<100 where coordinator.pendingRequest == nil { await Task.yield() }
        guard coordinator.pendingRequest == first else {
            waiting.cancel()
            return XCTFail("First challenge was not presented")
        }
        let rejected = await coordinator.request(other)
        XCTAssertEqual(rejected.0, .cancelAuthenticationChallenge)
        XCTAssertNil(rejected.1)
        coordinator.cancel(requestID: other.id)
        XCTAssertEqual(coordinator.pendingRequest, first)
        coordinator.cancelPending(forTabID: tab)
        let cancelled = await waiting.value
        XCTAssertEqual(cancelled.0, .cancelAuthenticationChallenge)
        XCTAssertNil(cancelled.1)
        XCTAssertNil(coordinator.pendingRequest)
    }

    @MainActor
    func testHTTPRetrySurvivesDismissalOfPreviousChallenge() async {
        let coordinator = MobileHTTPAuthenticationCoordinator()
        let tab = UUID()
        func challenge(failures: Int) -> MobileHTTPAuthenticationRequest {
            MobileHTTPAuthenticationRequest(
                tabID: tab, host: "retry.example", realm: nil,
                isPrivate: true, isSecure: true, previousFailureCount: failures
            )
        }
        let first = challenge(failures: 0)
        let initial = Task { await coordinator.request(first) }
        for _ in 0..<100 where coordinator.pendingRequest == nil { await Task.yield() }
        guard coordinator.pendingRequest == first else {
            initial.cancel()
            return XCTFail("First challenge was not presented")
        }
        coordinator.submit(requestID: first.id, username: "test", password: "example")
        let submitted = await initial.value
        XCTAssertEqual(submitted.0, .useCredential)
        XCTAssertEqual(submitted.1?.persistence, URLCredential.Persistence.none)

        let retry = challenge(failures: 1)
        let waiting = Task { await coordinator.request(retry) }
        for _ in 0..<100 where coordinator.pendingRequest == nil { await Task.yield() }
        defer { waiting.cancel() }
        coordinator.cancel(requestID: first.id)
        XCTAssertEqual(coordinator.pendingRequest, retry)
        coordinator.cancel(requestID: retry.id)
    }

    @MainActor
    func testFailedRestoreNeverReplacesSessionOrAcknowledgesIntents() async throws {
        let file = FileManager.default.temporaryDirectory
            .appendingPathComponent("AhoiUnreadable-\(UUID()).json")
        defer { try? FileManager.default.removeItem(at: file) }
        let original = Data("invalid session".utf8)
        try original.write(to: file, options: .atomic)
        let browser = MobileBrowserController(store: FileMobileBrowserSessionStore(fileURL: file))
        let beforeLoad = await browser.flushSessionForIntentAcknowledgment()
        XCTAssertNil(beforeLoad)
        await browser.load()
        XCTAssertEqual(browser.normalTabs.count, 1)
        browser.dismissError()
        _ = browser.createTab()
        let afterFailure = await browser.flushSessionForIntentAcknowledgment()
        XCTAssertNil(afterFailure)
        XCTAssertEqual(browser.sessionRevision, 0)
        XCTAssertEqual(try Data(contentsOf: file), original)
    }

    @MainActor
    func testControllerHidesRestoreAndSaveImplementationDetails() async {
        let secret = "/private/customer/session.json"
        let restoreBrowser = MobileBrowserController(
            store: FailingMobileSessionStore(failLoadWith: secret)
        )
        await restoreBrowser.load()

        XCTAssertEqual(
            restoreBrowser.lastError,
            MobileBrowserSessionFailurePresentation.restoreMessage
        )
        XCTAssertFalse(restoreBrowser.lastError?.contains(secret) == true)
        XCTAssertEqual(restoreBrowser.normalTabs.count, 1)

        let saveBrowser = MobileBrowserController(
            store: FailingMobileSessionStore(failSaveWith: secret)
        )
        await saveBrowser.load()
        _ = saveBrowser.createTab(url: URL(string: "https://example.com"))
        for _ in 0..<100 where saveBrowser.lastError == nil {
            try? await Task.sleep(for: .milliseconds(10))
        }

        XCTAssertEqual(
            saveBrowser.lastError,
            MobileBrowserSessionFailurePresentation.saveMessage
        )
        XCTAssertFalse(saveBrowser.lastError?.contains(secret) == true)
        XCTAssertEqual(saveBrowser.normalTabs.count, 2)

        saveBrowser.dismissError()
        await saveBrowser.flushSession()
        XCTAssertEqual(
            saveBrowser.lastError,
            MobileBrowserSessionFailurePresentation.saveMessage
        )
        XCTAssertFalse(saveBrowser.lastError?.contains(secret) == true)
    }

    private func assertLoadError(
        _ store: FileMobileBrowserSessionStore,
        equals expected: MobileBrowserSessionStoreError
    ) async {
        do {
            _ = try await store.load()
            XCTFail("Expected \(expected)")
        } catch {
            XCTAssertEqual(error as? MobileBrowserSessionStoreError, expected)
        }
    }
}

private actor FailingMobileSessionStore: MobileBrowserSessionStoring {
    private let loadError: NSError?
    private let saveError: NSError?

    init(failLoadWith detail: String) {
        loadError = NSError(
            domain: "AhoiMobileSessionTests",
            code: 1,
            userInfo: [NSLocalizedDescriptionKey: detail]
        )
        saveError = nil
    }

    init(failSaveWith detail: String) {
        loadError = nil
        saveError = NSError(
            domain: "AhoiMobileSessionTests",
            code: 2,
            userInfo: [NSLocalizedDescriptionKey: detail]
        )
    }

    func load() async throws -> MobileBrowserSessionSnapshot {
        if let loadError { throw loadError }
        return .empty
    }

    func save(_ snapshot: MobileBrowserSessionSnapshot) async throws {
        if let saveError { throw saveError }
    }
}
