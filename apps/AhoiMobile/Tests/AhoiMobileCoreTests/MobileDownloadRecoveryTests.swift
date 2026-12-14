import Foundation
import XCTest
@testable import AhoiMobileCore

final class MobileDownloadRecoveryTests: XCTestCase {
    func testSameProcessRetryAcceptsOnlySafeNormalRequests() throws {
        let url = try XCTUnwrap(URL(string: "https://downloads.example/archive.zip"))
        var get = URLRequest(url: url)
        get.httpMethod = "GET"
        XCTAssertTrue(MobileDownloadCoordinator.isSameProcessRetryEligible(
            get,
            isPrivate: false
        ))
        XCTAssertFalse(MobileDownloadCoordinator.isSameProcessRetryEligible(
            get,
            isPrivate: true
        ))

        var head = URLRequest(url: url)
        head.httpMethod = " head "
        XCTAssertTrue(MobileDownloadCoordinator.isSameProcessRetryEligible(
            head,
            isPrivate: false
        ))

        var post = URLRequest(url: url)
        post.httpMethod = "POST"
        XCTAssertFalse(MobileDownloadCoordinator.isSameProcessRetryEligible(
            post,
            isPrivate: false
        ))

        var body = URLRequest(url: url)
        body.httpMethod = "GET"
        body.httpBody = Data("sensitive".utf8)
        XCTAssertFalse(MobileDownloadCoordinator.isSameProcessRetryEligible(
            body,
            isPrivate: false
        ))
    }

    func testCookieHydrationIsOriginAndScopeBound() throws {
        let url = try XCTUnwrap(URL(string: "https://downloads.example/private/report.zip"))
        let origin = "https://downloads.example"
        XCTAssertTrue(MobileDownloadCookiePolicy.isSameOrigin(origin, as: url))
        XCTAssertTrue(MobileDownloadCookiePolicy.isSameOrigin(
            "https://downloads.example:443",
            as: url
        ))
        XCTAssertFalse(MobileDownloadCookiePolicy.isSameOrigin(
            "https://other.example",
            as: url
        ))
        XCTAssertFalse(MobileDownloadCookiePolicy.isSameOrigin(
            "http://downloads.example",
            as: url
        ))

        let scoped = try makeCookie(domain: "downloads.example", path: "/private")
        let sibling = try makeCookie(domain: "other.example", path: "/")
        let wrongPath = try makeCookie(domain: "downloads.example", path: "/public")
        let expired = try makeCookie(
            name: "expired",
            domain: "downloads.example",
            path: "/",
            expires: Date(timeIntervalSince1970: 1)
        )
        let prepared = MobileDownloadCookiePolicy.addingApplicableCookies(
            [scoped, sibling, wrongPath, expired],
            to: URLRequest(url: url),
            now: Date(timeIntervalSince1970: 2)
        )
        XCTAssertEqual(prepared.value(forHTTPHeaderField: "Cookie"), "session=synthetic")

        var existing = URLRequest(url: url)
        existing.setValue("caller=preserved", forHTTPHeaderField: "Cookie")
        XCTAssertEqual(
            MobileDownloadCookiePolicy.addingApplicableCookies([scoped], to: existing)
                .value(forHTTPHeaderField: "Cookie"),
            "caller=preserved"
        )
    }

    func testCookieHydrationHonorsSecureDomainPathAndPortBoundaries() throws {
        let secure = try makeCookie(domain: ".example", path: "/reports")
        let boundaryMiss = try makeCookie(
            name: "boundary",
            domain: ".example",
            path: "/report"
        )
        let portBound = try makeCookie(
            name: "port",
            domain: "downloads.example",
            path: "/",
            port: "8443"
        )
        let target = try XCTUnwrap(URL(string: "https://downloads.example:8443/reports/one"))
        let prepared = MobileDownloadCookiePolicy.addingApplicableCookies(
            [secure, boundaryMiss, portBound],
            to: URLRequest(url: target)
        )
        let header = try XCTUnwrap(prepared.value(forHTTPHeaderField: "Cookie"))
        XCTAssertTrue(header.contains("session=synthetic"))
        XCTAssertTrue(header.contains("port=synthetic"))
        XCTAssertFalse(header.contains("boundary="))

        let insecure = try XCTUnwrap(URL(string: "http://downloads.example:8443/reports/one"))
        XCTAssertNil(MobileDownloadCookiePolicy.addingApplicableCookies(
            [secure],
            to: URLRequest(url: insecure)
        ).value(forHTTPHeaderField: "Cookie"))
    }

    func testConcurrentSameNameDestinationReservationsAreCollisionFree() throws {
        let fixture = try makeFixture()
        let first = MobileDownloadCoordinator.uniqueDestination(
            for: "report.pdf",
            directoryURL: fixture.downloadsURL,
            reservedPaths: []
        )
        let second = MobileDownloadCoordinator.uniqueDestination(
            for: "report.pdf",
            directoryURL: fixture.downloadsURL,
            reservedPaths: [first.standardizedFileURL.path]
        )

        XCTAssertEqual(first.lastPathComponent, "report.pdf")
        XCTAssertEqual(second.lastPathComponent, "report-2.pdf")
        XCTAssertNotEqual(first, second)
    }

    func testArchivePersistsOnlySanitizedNormalMetadata() throws {
        let fixture = try makeFixture()
        let secretError = "Authorization: Bearer header-secret; cookie-secret; body-secret"
        let normal = MobileDownloadRecord(
            sourceURL: try XCTUnwrap(URL(
                string: "https://user:password@downloads.example/private/report.pdf?token=query-secret"
            )),
            sourceOrigin: "https://user:password@downloads.example/private?token=origin-secret",
            suggestedFilename: "../../report.pdf",
            status: .downloading,
            errorMessage: secretError,
            bytesReceived: 512,
            totalBytesExpected: 1_024,
            progressFraction: 0.5,
            isPrivate: false
        )
        let privateRecord = MobileDownloadRecord(
            sourceURL: try XCTUnwrap(URL(string: "https://private.example/private-secret")),
            suggestedFilename: "private-secret.txt",
            status: .failed,
            errorMessage: "private-error-secret",
            isPrivate: true
        )

        try fixture.store.save(records: [normal, privateRecord])

        let archiveText = try String(contentsOf: fixture.recoveryURL, encoding: .utf8)
        XCTAssertTrue(archiveText.contains("downloads.example"))
        XCTAssertTrue(archiveText.contains("report.pdf"))
        for secret in [
            "user",
            "password",
            "/private",
            "query-secret",
            "origin-secret",
            "header-secret",
            "cookie-secret",
            "body-secret",
            "private.example",
            "private-secret",
            "private-error-secret",
        ] {
            XCTAssertFalse(archiveText.contains(secret), "Archive leaked \(secret)")
        }

        let restored = fixture.store.restoreRecords()
        XCTAssertEqual(restored.count, 1)
        XCTAssertEqual(restored[0].sourceOrigin, "https://downloads.example")
        XCTAssertEqual(restored[0].sourceURL.absoluteString, "https://downloads.example")
        XCTAssertEqual(restored[0].suggestedFilename, "report.pdf")
        XCTAssertEqual(restored[0].status, .failed)
        XCTAssertNil(restored[0].errorMessage)
        XCTAssertNil(restored[0].destinationURL)
        XCTAssertFalse(restored[0].isPrivate)
    }

    @MainActor
    func testInterruptedRestoreIsIdempotentAndNeverClaimsActiveOrCompleted() async throws {
        let fixture = try makeFixture()
        let active = MobileDownloadRecord(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/archive.zip")),
            suggestedFilename: "archive.zip",
            status: .downloading,
            bytesReceived: 2_048,
            totalBytesExpected: 8_192,
            progressFraction: 0.25,
            isPrivate: false
        )
        try fixture.store.save(records: [active])

        let firstLaunch = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        await firstLaunch.loadRecoveryState()
        XCTAssertEqual(firstLaunch.downloads.map(\.status), [.failed])
        XCTAssertNil(firstLaunch.downloads.first?.progressFraction)
        await firstLaunch.flushRecoveryState()

        let secondLaunch = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        await secondLaunch.loadRecoveryState()
        XCTAssertEqual(secondLaunch.downloads, firstLaunch.downloads)
        XCTAssertEqual(secondLaunch.downloads.map(\.status), [.failed])
        XCTAssertFalse(secondLaunch.canRetry(active.id))
    }

    @MainActor
    func testClearRemovesRecoveryMetadataWithoutDeletingCompletedFile() async throws {
        let fixture = try makeFixture()
        try FileManager.default.createDirectory(
            at: fixture.downloadsURL,
            withIntermediateDirectories: true
        )
        let downloadedFile = fixture.downloadsURL.appendingPathComponent("report.pdf")
        try Data("complete".utf8).write(to: downloadedFile)
        let completed = MobileDownloadRecord(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/report.pdf")),
            suggestedFilename: "report.pdf",
            destinationURL: downloadedFile,
            status: .completed,
            bytesReceived: 8,
            totalBytesExpected: 8,
            progressFraction: 1,
            isPrivate: false
        )
        try fixture.store.save(records: [completed])

        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )
        await coordinator.loadRecoveryState()
        XCTAssertEqual(coordinator.downloads.first?.status, .completed)
        coordinator.removeFinished(isPrivate: false)
        await coordinator.flushRecoveryState()

        XCTAssertTrue(coordinator.downloads.isEmpty)
        XCTAssertFalse(FileManager.default.fileExists(atPath: fixture.recoveryURL.path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: downloadedFile.path))
    }

    func testCompletedRestoreRejectsMissingAndOutOfDirectoryDestinations() throws {
        let fixture = try makeFixture()
        let outsideURL = fixture.rootURL.appendingPathComponent("outside.pdf")
        try Data("outside".utf8).write(to: outsideURL)
        let missingInsideURL = fixture.downloadsURL.appendingPathComponent("missing.pdf")
        let records = [
            MobileDownloadRecord(
                sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/outside.pdf")),
                suggestedFilename: "outside.pdf",
                destinationURL: outsideURL,
                status: .completed,
                isPrivate: false
            ),
            MobileDownloadRecord(
                sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/missing.pdf")),
                suggestedFilename: "missing.pdf",
                destinationURL: missingInsideURL,
                status: .completed,
                isPrivate: false
            ),
        ]
        try fixture.store.save(records: records)

        let restored = fixture.store.restoreRecords()
        XCTAssertEqual(restored.count, 2)
        XCTAssertEqual(restored.map(\.status), [.failed, .failed])
        XCTAssertTrue(restored.allSatisfy { $0.destinationURL == nil })
    }

    func testHandWrittenTraversalArchiveCannotEscapeDownloadDirectory() throws {
        let fixture = try makeFixture()
        let outsideURL = fixture.rootURL.appendingPathComponent("outside.pdf")
        try Data("outside".utf8).write(to: outsideURL)
        try FileManager.default.createDirectory(
            at: fixture.recoveryURL.deletingLastPathComponent(),
            withIntermediateDirectories: true
        )
        let id = UUID()
        let archive = """
        {"schemaVersion":1,"records":[{
          "id":"\(id.uuidString)",
          "sourceOrigin":"https://downloads.example",
          "suggestedFilename":"../evil.pdf",
          "destinationFilename":"../outside.pdf",
          "state":"completed",
          "bytesReceived":7,
          "totalBytesExpected":7
        }]}
        """
        try Data(archive.utf8).write(to: fixture.recoveryURL)

        let restored = fixture.store.restoreRecords()

        XCTAssertEqual(restored.count, 1)
        XCTAssertEqual(restored[0].id, id)
        XCTAssertEqual(restored[0].suggestedFilename, "evil.pdf")
        XCTAssertEqual(restored[0].status, .failed)
        XCTAssertNil(restored[0].destinationURL)
        XCTAssertNotEqual(restored[0].destinationURL, outsideURL)
    }

    func testCompletedRestoreRejectsSymlinkToOutsideFile() throws {
        let fixture = try makeFixture()
        try FileManager.default.createDirectory(
            at: fixture.downloadsURL,
            withIntermediateDirectories: true
        )
        let outsideURL = fixture.rootURL.appendingPathComponent("outside.pdf")
        let symlinkURL = fixture.downloadsURL.appendingPathComponent("linked.pdf")
        try Data("outside".utf8).write(to: outsideURL)
        try FileManager.default.createSymbolicLink(
            at: symlinkURL,
            withDestinationURL: outsideURL
        )
        try FileManager.default.createDirectory(
            at: fixture.recoveryURL.deletingLastPathComponent(),
            withIntermediateDirectories: true
        )
        let archive = """
        {"schemaVersion":1,"records":[{
          "id":"\(UUID().uuidString)",
          "sourceOrigin":"https://downloads.example",
          "suggestedFilename":"linked.pdf",
          "destinationFilename":"linked.pdf",
          "state":"completed",
          "bytesReceived":7,
          "totalBytesExpected":7
        }]}
        """
        try Data(archive.utf8).write(to: fixture.recoveryURL)

        let restored = fixture.store.restoreRecords()

        XCTAssertEqual(restored.map(\.status), [.failed])
        XCTAssertNil(restored.first?.destinationURL)
    }

    func testPrivateAndCancelledRecordsNeverCreateRecoveryArchive() throws {
        let fixture = try makeFixture()
        let url = try XCTUnwrap(URL(string: "https://downloads.example/file.zip"))
        let privateRecord = MobileDownloadRecord(
            sourceURL: url,
            suggestedFilename: "private.zip",
            status: .downloading,
            isPrivate: true
        )
        let cancelled = MobileDownloadRecord(
            sourceURL: url,
            suggestedFilename: "cancelled.zip",
            status: .cancelled,
            isPrivate: false
        )

        try fixture.store.save(records: [privateRecord, cancelled])

        XCTAssertFalse(FileManager.default.fileExists(atPath: fixture.recoveryURL.path))
        XCTAssertTrue(fixture.store.restoreRecords().isEmpty)
    }

    func testLateRuntimeUpdatesCannotOverwriteCancelledOrTerminalDownload() throws {
        let sourceURL = try XCTUnwrap(URL(string: "https://downloads.example/file.zip"))
        let destinationURL = try XCTUnwrap(URL(string: "file:///tmp/file.zip"))

        for terminalStatus in [
            MobileDownloadStatus.cancelled,
            .completed,
            .failed,
        ] {
            var record = MobileDownloadRecord(
                sourceURL: sourceURL,
                suggestedFilename: "file.zip",
                status: terminalStatus,
                errorMessage: terminalStatus == .failed ? "Existing failure" : nil,
                bytesReceived: terminalStatus == .completed ? 8 : 0,
                totalBytesExpected: terminalStatus == .completed ? 8 : nil,
                progressFraction: terminalStatus == .completed ? 1 : nil,
                isPrivate: false
            )
            let terminalRecord = record

            XCTAssertFalse(record.applyRuntimeUpdate(.destination(
                filename: "late.zip",
                url: destinationURL,
                expectedContentLength: 32
            )))
            XCTAssertEqual(record, terminalRecord)
            XCTAssertFalse(record.applyRuntimeUpdate(.finished))
            XCTAssertEqual(record, terminalRecord)
            XCTAssertFalse(record.applyRuntimeUpdate(.failed(message: "Late failure")))
            XCTAssertEqual(record, terminalRecord)
        }
    }

    func testActiveDownloadRuntimeUpdatesAdvanceMonotonically() throws {
        let sourceURL = try XCTUnwrap(URL(string: "https://downloads.example/file.zip"))
        let destinationURL = try XCTUnwrap(URL(string: "file:///tmp/file.zip"))

        for activeStatus in [
            MobileDownloadStatus.starting,
            .downloading,
        ] {
            var completed = MobileDownloadRecord(
                sourceURL: sourceURL,
                suggestedFilename: "file.zip",
                status: activeStatus,
                bytesReceived: 4,
                isPrivate: false
            )
            XCTAssertTrue(completed.applyRuntimeUpdate(.destination(
                filename: "safe.zip",
                url: destinationURL,
                expectedContentLength: 8
            )))
            XCTAssertEqual(completed.destinationURL, destinationURL)
            XCTAssertEqual(completed.totalBytesExpected, 8)
            XCTAssertTrue(completed.applyRuntimeUpdate(.finished))
            XCTAssertEqual(completed.status, .completed)
            XCTAssertEqual(completed.bytesReceived, 8)
            XCTAssertEqual(completed.progressFraction, 1)
            let completedRecord = completed
            XCTAssertFalse(completed.applyRuntimeUpdate(.failed(message: "Late failure")))
            XCTAssertEqual(completed, completedRecord)

            var failed = MobileDownloadRecord(
                sourceURL: sourceURL,
                suggestedFilename: "file.zip",
                status: activeStatus,
                isPrivate: false
            )
            XCTAssertTrue(failed.applyRuntimeUpdate(.failed(message: "Transfer failed")))
            XCTAssertEqual(failed.status, .failed)
            XCTAssertEqual(failed.errorMessage, "Transfer failed")
            let failedRecord = failed
            XCTAssertFalse(failed.applyRuntimeUpdate(.finished))
            XCTAssertEqual(failed, failedRecord)
        }
    }

    func testFinishedCallbackWithoutDestinationFailsClosed() throws {
        let sourceURL = try XCTUnwrap(URL(string: "https://downloads.example/file.zip"))
        var record = MobileDownloadRecord(
            sourceURL: sourceURL,
            suggestedFilename: "file.zip",
            status: .downloading,
            bytesReceived: 8,
            totalBytesExpected: 8,
            progressFraction: 0.9,
            isPrivate: false
        )

        XCTAssertTrue(record.applyRuntimeUpdate(.finished))
        XCTAssertEqual(record.status, .failed)
        XCTAssertNotNil(record.errorMessage)
        XCTAssertNil(record.destinationURL)
        XCTAssertNil(record.progressFraction)
    }

    @MainActor
    func testOversizedArchiveIsRejectedBeforeCoordinatorPublication() async throws {
        let fixture = try makeFixture()
        try FileManager.default.createDirectory(
            at: fixture.recoveryURL.deletingLastPathComponent(),
            withIntermediateDirectories: true
        )
        try Data(repeating: 0x41, count: 300 * 1_024).write(to: fixture.recoveryURL)
        let coordinator = MobileDownloadCoordinator(
            directoryURL: fixture.downloadsURL,
            recoveryStore: fixture.store
        )

        await coordinator.loadRecoveryState()
        await coordinator.flushRecoveryState()

        XCTAssertTrue(coordinator.downloads.isEmpty)
        XCTAssertFalse(FileManager.default.fileExists(atPath: fixture.recoveryURL.path))
    }

    func testPrivateRecordFloodCannotEvictOlderNormalRecovery() throws {
        let fixture = try makeFixture()
        let privateRecords = try (0..<140).map { index in
            MobileDownloadRecord(
                sourceURL: try XCTUnwrap(URL(string: "https://private.example/\(index)")),
                suggestedFilename: "private-\(index).zip",
                status: .downloading,
                isPrivate: true
            )
        }
        let normal = MobileDownloadRecord(
            sourceURL: try XCTUnwrap(URL(string: "https://downloads.example/normal.zip")),
            suggestedFilename: "normal.zip",
            status: .downloading,
            isPrivate: false
        )

        try fixture.store.save(records: privateRecords + [normal])

        XCTAssertEqual(fixture.store.restoreRecords().map(\.suggestedFilename), ["normal.zip"])
    }

    private func makeCookie(
        name: String = "session",
        domain: String,
        path: String,
        expires: Date? = nil,
        port: String? = nil
    ) throws -> HTTPCookie {
        var properties: [HTTPCookiePropertyKey: Any] = [
            .name: name,
            .value: "synthetic",
            .domain: domain,
            .path: path,
            .secure: "TRUE",
        ]
        properties[.expires] = expires
        properties[.port] = port
        return try XCTUnwrap(HTTPCookie(properties: properties))
    }

    func makeFixture() throws -> Fixture {
        let rootURL = FileManager.default.temporaryDirectory
            .appendingPathComponent("AhoiMobileDownloadRecoveryTests-\(UUID().uuidString)")
        let downloadsURL = rootURL.appendingPathComponent("Downloads", isDirectory: true)
        let recoveryURL = rootURL
            .appendingPathComponent("ApplicationSupport", isDirectory: true)
            .appendingPathComponent("normal-v1.json")
        try FileManager.default.createDirectory(at: rootURL, withIntermediateDirectories: true)
        addTeardownBlock {
            try? FileManager.default.removeItem(at: rootURL)
        }
        return Fixture(
            rootURL: rootURL,
            downloadsURL: downloadsURL,
            recoveryURL: recoveryURL,
            store: MobileDownloadRecoveryStore(
                fileURL: recoveryURL,
                downloadDirectoryURL: downloadsURL
            )
        )
    }

    struct Fixture {
        let rootURL: URL
        let downloadsURL: URL
        let recoveryURL: URL
        let store: MobileDownloadRecoveryStore
    }
}
