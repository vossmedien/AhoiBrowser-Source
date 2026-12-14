import Foundation
import XCTest
@testable import AhoiMobileCore

extension MobileDownloadRecoveryTests {
    @MainActor
    func testEndingPrivateSessionDropsPrivateRuntimeStateAndKeepsNormalHistory() async throws {
        let fixture = try makeFixture()
        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        let normalURL = try XCTUnwrap(URL(string: "https://downloads.example/normal.pdf"))
        let privateURL = try XCTUnwrap(URL(string: "https://private.example/secret.pdf"))
        coordinator.recordFailure(
            sourceURL: normalURL,
            isPrivate: false,
            message: "normal failure"
        )
        coordinator.recordFailure(
            sourceURL: privateURL,
            isPrivate: true,
            message: "private failure"
        )
        coordinator.start(
            request: URLRequest(url: privateURL),
            websiteDataStore: .nonPersistent(),
            initiatingOrigin: "https://private.example",
            isPrivate: true
        )

        XCTAssertEqual(coordinator.downloads.filter(\.isPrivate).count, 2)
        XCTAssertTrue(coordinator.downloads.filter(\.isPrivate).allSatisfy {
            !coordinator.canRetry($0.id)
        })
        coordinator.endPrivateSession()
        await coordinator.flushRecoveryState()

        XCTAssertFalse(coordinator.downloads.contains(where: \.isPrivate))
        XCTAssertEqual(coordinator.downloads.map(\.sourceURL), [normalURL])
        let archive = try String(contentsOf: fixture.recoveryURL, encoding: .utf8)
        XCTAssertFalse(archive.contains("private.example"))
        XCTAssertFalse(archive.contains("secret.pdf"))
    }

    @MainActor
    func testClosingFinalPrivateTabEndsPrivateDownloadSession() async throws {
        let fixture = try makeFixture()
        let downloads = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        let browser = MobileBrowserController(
            store: InMemoryMobileBrowserSessionStore(),
            downloadCoordinator: downloads
        )
        await browser.load()
        let privateTabID = browser.createTab(mode: .privateBrowsing)
        downloads.recordFailure(
            sourceURL: try XCTUnwrap(URL(string: "https://private.example/closed.pdf")),
            isPrivate: true,
            message: "private failure"
        )

        browser.close(privateTabID)

        XCTAssertTrue(browser.privateTabs.isEmpty)
        XCTAssertFalse(downloads.downloads.contains(where: \.isPrivate))
    }

    @MainActor
    func testClearingAllPrivateTabsEndsPrivateDownloadSession() async throws {
        let fixture = try makeFixture()
        let downloads = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        let browser = MobileBrowserController(
            store: InMemoryMobileBrowserSessionStore(),
            downloadCoordinator: downloads
        )
        await browser.load()
        _ = browser.createTab(mode: .privateBrowsing)
        _ = browser.createTab(mode: .privateBrowsing)
        downloads.recordFailure(
            sourceURL: try XCTUnwrap(URL(string: "https://private.example/clear.pdf")),
            isPrivate: true,
            message: "private failure"
        )

        browser.clearPrivateTabs()

        XCTAssertTrue(browser.privateTabs.isEmpty)
        XCTAssertFalse(downloads.downloads.contains(where: \.isPrivate))
    }

    @MainActor
    func testCorruptArchiveFailsClosedAndIsRemovedDuringCoordinatorRestore() async throws {
        let fixture = try makeFixture()
        try FileManager.default.createDirectory(
            at: fixture.recoveryURL.deletingLastPathComponent(),
            withIntermediateDirectories: true
        )
        try Data("not-json-and-not-a-request".utf8).write(to: fixture.recoveryURL)

        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        await coordinator.loadRecoveryState()
        await coordinator.flushRecoveryState()

        XCTAssertTrue(coordinator.downloads.isEmpty)
        XCTAssertFalse(FileManager.default.fileExists(atPath: fixture.recoveryURL.path))
    }

    @MainActor
    func testRecoveryWriteFailureIsVisibleWithoutLeakingFilesystemDetails() async throws {
        let fixture = try makeFixture()
        let blockedParent = fixture.rootURL.appendingPathComponent("blocked-parent")
        try Data("not-a-directory".utf8).write(to: blockedParent)
        let blockedStore = MobileDownloadRecoveryStore(
            fileURL: blockedParent.appendingPathComponent("normal-v1.json"),
            downloadDirectoryURL: fixture.downloadsURL
        )
        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: blockedStore
        )

        coordinator.recordFailure(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/file.pdf")),
            isPrivate: false,
            message: "network failure"
        )
        await coordinator.flushRecoveryState()

        let message = try XCTUnwrap(coordinator.recoveryErrorMessage)
        XCTAssertFalse(message.contains(blockedParent.path))
        XCTAssertFalse(message.contains("normal-v1.json"))
    }

    @MainActor
    func testRuntimeDownloadFailuresNeverProjectUnderlyingDetails() throws {
        let secret = NSError(
            domain: "secret.webkit.internal",
            code: 7,
            userInfo: [
                NSLocalizedDescriptionKey:
                    "Authorization token-secret at /Users/person/private/report.pdf",
            ]
        )
        for kind in [
            MobileDownloadFailureKind.policy,
            .destination,
            .transfer,
        ] {
            let message = MobileDownloadFailurePresentation.message(
                for: kind,
                underlyingError: secret
            )
            XCTAssertFalse(message.contains("token-secret"))
            XCTAssertFalse(message.contains("/Users/person"))
            XCTAssertFalse(message.contains("secret.webkit.internal"))
        }

        let fixture = try makeFixture()
        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        coordinator.recordFailure(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/file.pdf")),
            isPrivate: false,
            message: secret.localizedDescription
        )
        let projected = try XCTUnwrap(coordinator.downloads.first?.errorMessage)
        XCTAssertFalse(projected.contains("token-secret"))
        XCTAssertFalse(projected.contains("/Users/person"))
    }

    @MainActor
    func testDismissTerminalDownloadRemovesOnlyTheSelectedFailure() throws {
        let fixture = try makeFixture()
        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        coordinator.recordFailure(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/file.pdf")),
            isPrivate: false,
            message: "interrupted"
        )
        let failure = try XCTUnwrap(coordinator.downloads.first)

        coordinator.dismissTerminalDownload(failure.id)

        XCTAssertFalse(coordinator.downloads.contains { $0.id == failure.id })
    }
}
