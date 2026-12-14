import Foundation

struct MobileDownloadRecoveryStore: Sendable {
    private static let schemaVersion = 1
    private static let maximumArchiveBytes = 256 * 1_024
    private static let maximumRecords = 128

    let fileURL: URL
    let downloadDirectoryURL: URL

    func restoreRecords() -> [MobileDownloadRecord] {
        guard let data = boundedArchiveData(),
              let archive = try? JSONDecoder().decode(Archive.self, from: data),
              archive.schemaVersion == Self.schemaVersion else {
            return []
        }

        var seenIDs: Set<UUID> = []
        return archive.records.prefix(Self.maximumRecords).compactMap { entry in
            guard seenIDs.insert(entry.id).inserted else { return nil }
            return entry.restoredRecord(downloadDirectoryURL: downloadDirectoryURL)
        }
    }

    private func boundedArchiveData() -> Data? {
        let keys: Set<URLResourceKey> = [
            .fileSizeKey,
            .isRegularFileKey,
            .isSymbolicLinkKey,
        ]
        guard let values = try? fileURL.resourceValues(forKeys: keys),
              values.isRegularFile == true,
              values.isSymbolicLink != true,
              let fileSize = values.fileSize,
              fileSize <= Self.maximumArchiveBytes,
              let handle = try? FileHandle(forReadingFrom: fileURL) else {
            return nil
        }
        defer { try? handle.close() }
        guard let data = try? handle.read(upToCount: Self.maximumArchiveBytes + 1),
              data.count <= Self.maximumArchiveBytes else {
            return nil
        }
        return data
    }

    func save(records: [MobileDownloadRecord]) throws {
        let entries = Array(records.lazy.compactMap { record in
            RecoveryEntry(record: record, downloadDirectoryURL: downloadDirectoryURL)
        }.prefix(Self.maximumRecords))
        guard !entries.isEmpty else {
            if FileManager.default.fileExists(atPath: fileURL.path) {
                try FileManager.default.removeItem(at: fileURL)
            }
            return
        }

        let parentURL = fileURL.deletingLastPathComponent()
        try FileManager.default.createDirectory(
            at: parentURL,
            withIntermediateDirectories: true
        )
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys]
        let data = try encoder.encode(Archive(
            schemaVersion: Self.schemaVersion,
            records: entries
        ))
        guard data.count <= Self.maximumArchiveBytes else {
            throw RecoveryError.archiveTooLarge
        }
        try data.write(to: fileURL, options: [.atomic])
        try protectRecoveryFile()
    }

    private func protectRecoveryFile() throws {
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        var mutableURL = fileURL
        try mutableURL.setResourceValues(values)
#if os(iOS)
        try FileManager.default.setAttributes(
            [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication],
            ofItemAtPath: fileURL.path
        )
#endif
    }
}

private extension MobileDownloadRecoveryStore {
    enum RecoveryError: Error {
        case archiveTooLarge
    }

    struct Archive: Codable, Sendable {
        let schemaVersion: Int
        let records: [RecoveryEntry]
    }

    struct RecoveryEntry: Codable, Sendable {
        enum State: String, Codable, Sendable {
            case active
            case completed
            case failed
        }

        let id: UUID
        let sourceOrigin: String
        let suggestedFilename: String
        let destinationFilename: String?
        let state: State
        let bytesReceived: Int64
        let totalBytesExpected: Int64?

        init?(record: MobileDownloadRecord, downloadDirectoryURL: URL) {
            guard !record.isPrivate,
                  record.status != .cancelled,
                  let origin = Self.sanitizedOrigin(
                      record.sourceOrigin,
                      fallbackURL: record.sourceURL
                  ) else {
                return nil
            }
            id = record.id
            sourceOrigin = origin
            suggestedFilename = MobileDownloadCoordinator.safeFilename(
                record.suggestedFilename,
                fallback: "download"
            )
            destinationFilename = Self.safeDestinationFilename(
                record.destinationURL,
                downloadDirectoryURL: downloadDirectoryURL
            )
            switch record.status {
            case .starting, .downloading:
                state = .active
            case .completed:
                state = .completed
            case .failed:
                state = .failed
            case .cancelled:
                return nil
            }
            bytesReceived = max(record.bytesReceived, 0)
            totalBytesExpected = record.totalBytesExpected.flatMap { $0 >= 0 ? $0 : nil }
        }

        func restoredRecord(downloadDirectoryURL: URL) -> MobileDownloadRecord? {
            guard let sourceURL = URL(string: sourceOrigin),
                  (try? MobileBrowserInputRouter.validateWebURL(sourceURL)) != nil else {
                return nil
            }
            let safeSuggestedFilename = MobileDownloadCoordinator.safeFilename(
                suggestedFilename,
                fallback: "download"
            )
            let destination = Self.safeRestoredDestination(
                destinationFilename,
                downloadDirectoryURL: downloadDirectoryURL
            )
            let hasSafeCompletedFile = state == .completed && destination.map {
                Self.isRegularNonSymbolicFile($0)
            } == true
            let restoredStatus: MobileDownloadStatus = hasSafeCompletedFile ? .completed : .failed
            return MobileDownloadRecord(
                id: id,
                sourceURL: sourceURL,
                sourceOrigin: sourceOrigin,
                suggestedFilename: safeSuggestedFilename,
                destinationURL: hasSafeCompletedFile ? destination : nil,
                status: restoredStatus,
                errorMessage: nil,
                bytesReceived: bytesReceived,
                totalBytesExpected: totalBytesExpected,
                progressFraction: hasSafeCompletedFile ? 1 : nil,
                isPrivate: false
            )
        }

        private static func sanitizedOrigin(_ value: String, fallbackURL: URL) -> String? {
            for candidate in [URL(string: value), fallbackURL] {
                guard let candidate,
                      let components = URLComponents(
                          url: candidate,
                          resolvingAgainstBaseURL: false
                      ),
                      let scheme = components.scheme?.lowercased(),
                      scheme == "https" || scheme == "http",
                      let host = components.host,
                      !host.isEmpty else {
                    continue
                }
                var origin = URLComponents()
                origin.scheme = scheme
                origin.host = host
                origin.port = components.port
                return origin.url?.absoluteString
            }
            return nil
        }

        private static func safeDestinationFilename(
            _ destinationURL: URL?,
            downloadDirectoryURL: URL
        ) -> String? {
            guard let destinationURL, destinationURL.isFileURL else {
                return nil
            }
            let lexicalBase = downloadDirectoryURL.standardizedFileURL
            guard destinationURL.deletingLastPathComponent().standardizedFileURL
                    == lexicalBase else {
                return nil
            }
            let safeName = MobileDownloadCoordinator.safeFilename(
                destinationURL.lastPathComponent,
                fallback: ""
            )
            guard !safeName.isEmpty,
                  safeName == destinationURL.lastPathComponent,
                  safeRestoredDestination(
                      safeName,
                      downloadDirectoryURL: downloadDirectoryURL,
                      requiresRegularFile: false
                  ) != nil else {
                return nil
            }
            return safeName
        }

        private static func safeRestoredDestination(
            _ rawFilename: String?,
            downloadDirectoryURL: URL,
            requiresRegularFile: Bool = true
        ) -> URL? {
            guard let rawFilename, !rawFilename.isEmpty else { return nil }
            let safeName = MobileDownloadCoordinator.safeFilename(
                rawFilename,
                fallback: ""
            )
            guard safeName == rawFilename else { return nil }

            let lexicalBase = downloadDirectoryURL.standardizedFileURL
            let candidate = lexicalBase
                .appendingPathComponent(safeName, isDirectory: false)
                .standardizedFileURL
            guard candidate.deletingLastPathComponent() == lexicalBase else {
                return nil
            }

            let resolvedBase = lexicalBase.resolvingSymlinksInPath()
            let resolvedCandidate = candidate.resolvingSymlinksInPath()
            guard resolvedCandidate.deletingLastPathComponent() == resolvedBase else {
                return nil
            }
            guard !requiresRegularFile || isRegularNonSymbolicFile(candidate) else {
                return nil
            }
            return candidate
        }

        private static func isRegularNonSymbolicFile(_ url: URL) -> Bool {
            guard let values = try? url.resourceValues(forKeys: [
                .isRegularFileKey,
                .isSymbolicLinkKey,
            ]) else {
                return false
            }
            return values.isRegularFile == true && values.isSymbolicLink != true
        }
    }
}
