import Foundation
import WebKit

@MainActor
public final class MobileDownloadCoordinator: NSObject, ObservableObject, WKDownloadDelegate {
    @Published public private(set) var downloads: [MobileDownloadRecord] = []
    @Published public private(set) var recoveryErrorMessage: String?

    private let directoryURL: URL
    private let recoveryWriter: MobileDownloadRecoveryWriter
    private var webViews: [UUID: WKWebView] = [:]
    private var activeDownloads: [UUID: WKDownload] = [:]
    private var recordIDByDownload: [ObjectIdentifier: UUID] = [:]
    private var progressObservations: [UUID: NSKeyValueObservation] = [:]
    private var persistedProgressBuckets: [UUID: Int] = [:]
    private var retryContexts: [UUID: MobileDownloadRetryContext] = [:]
    private var pendingRecoverySnapshot: [MobileDownloadRecord]?
    private var recoveryPersistenceTask: Task<Void, Never>?
    private var recoveryLoadTask: Task<[MobileDownloadRecord], Never>?
    private var didLoadRecoveryState = false

    public convenience init(directoryURL: URL) {
        let normalizedDirectory = directoryURL.standardizedFileURL
        self.init(
            directoryURL: normalizedDirectory,
            recoveryStore: MobileDownloadRecoveryStore(
                fileURL: normalizedDirectory.appendingPathComponent(
                    ".ahoi-download-recovery-v1.json",
                    isDirectory: false
                ),
                downloadDirectoryURL: normalizedDirectory
            )
        )
    }

    public convenience override init() {
        let fileManager = FileManager.default
        let documents = fileManager.urls(for: .documentDirectory, in: .userDomainMask)[0]
        let applicationSupport = fileManager.urls(
            for: .applicationSupportDirectory,
            in: .userDomainMask
        )[0]
        let directoryURL = documents.appendingPathComponent("Downloads", isDirectory: true)
        let recoveryURL = applicationSupport
            .appendingPathComponent("AhoiBrowser", isDirectory: true)
            .appendingPathComponent("DownloadRecovery", isDirectory: true)
            .appendingPathComponent("normal-v1.json", isDirectory: false)
        self.init(
            directoryURL: directoryURL,
            recoveryStore: MobileDownloadRecoveryStore(
                fileURL: recoveryURL,
                downloadDirectoryURL: directoryURL
            )
        )
    }

    init(directoryURL: URL, recoveryStore: MobileDownloadRecoveryStore) {
        self.directoryURL = directoryURL.standardizedFileURL
        self.recoveryWriter = MobileDownloadRecoveryWriter(store: recoveryStore)
        super.init()
    }

    /// Restores the bounded normal-download archive away from the main actor.
    /// Runtime records created before completion win by identifier, so a slow
    /// recovery read can never overwrite a newly initiated download.
    public func loadRecoveryState() async {
        guard !didLoadRecoveryState else { return }
        if recoveryLoadTask == nil {
            let writer = recoveryWriter
            recoveryLoadTask = Task {
                await writer.restoreRecords()
            }
        }
        guard let recoveryLoadTask else { return }
        let restored = await recoveryLoadTask.value
        guard !didLoadRecoveryState else { return }
        let runtimeIDs = Set(downloads.map(\.id))
        downloads = restored.filter { !runtimeIDs.contains($0.id) } + downloads
        didLoadRecoveryState = true
        self.recoveryLoadTask = nil
        persistRecoveryState()
    }

    public func start(
        request: URLRequest,
        websiteDataStore: WKWebsiteDataStore,
        initiatingOrigin: String? = nil,
        isPrivate: Bool
    ) {
        guard let url = request.url,
              (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { return }
        let id = UUID()
        downloads.insert(MobileDownloadRecord(
            id: id,
            sourceURL: url,
            sourceOrigin: initiatingOrigin,
            suggestedFilename: Self.safeFilename(url.lastPathComponent, fallback: "download"),
            isPrivate: isPrivate
        ), at: 0)
        if let retryContext = MobileDownloadRetryContext(
            request: request,
            websiteDataStore: websiteDataStore,
            initiatingOrigin: initiatingOrigin,
            isPrivate: isPrivate
        ) {
            retryContexts[id] = retryContext
        }
        persistRecoveryState()

        MobileDownloadCookiePolicy.prepare(
            request,
            websiteDataStore: websiteDataStore,
            initiatingOrigin: initiatingOrigin
        ) { [weak self] preparedRequest in
            guard let self else { return }
            guard self.downloads.contains(where: {
                $0.id == id && $0.status == .starting
            }) else { return }
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = websiteDataStore
            let webView = WKWebView(frame: .zero, configuration: configuration)
            self.webViews[id] = webView
            webView.startDownload(using: preparedRequest) { [weak self] download in
                guard let self else { return }
                self.activeDownloads[id] = download
                self.recordIDByDownload[ObjectIdentifier(download)] = id
                guard self.downloads.contains(where: {
                    $0.id == id && $0.status != .cancelled
                }) else {
                    download.cancel { [weak self] _ in
                        Task { @MainActor in
                            self?.finish(id: id, download: download)
                        }
                    }
                    return
                }
                download.delegate = self
                self.update(id) { $0.status = .downloading }
                self.observeProgress(of: download, id: id)
            }
        }
    }

    /// A failed normal download can be attempted again only while its original
    /// request and WebKit data store still exist in this process. No request
    /// descriptor or opaque resume data is written to the recovery archive.
    public func canRetry(_ id: UUID) -> Bool {
        guard let record = downloads.first(where: { $0.id == id }) else { return false }
        return record.status == .failed && !record.isPrivate && retryContexts[id] != nil
    }

    /// Starts a fresh WebKit download with the original safe request and data
    /// store. This deliberately creates a new attempt instead of reusing
    /// opaque `WKDownload` resume data or claiming byte-range continuation.
    @discardableResult
    public func retry(_ id: UUID) -> Bool {
        guard canRetry(id), let context = retryContexts[id] else { return false }
        discardRuntimeAttempt(id)
        retryContexts.removeValue(forKey: id)
        downloads.removeAll { $0.id == id }
        start(
            request: context.request,
            websiteDataStore: context.websiteDataStore,
            initiatingOrigin: context.initiatingOrigin,
            isPrivate: false
        )
        return true
    }

    public func recordFailure(
        sourceURL: URL,
        initiatingOrigin: String? = nil,
        isPrivate: Bool,
        message: String
    ) {
        guard (try? MobileBrowserInputRouter.validateWebURL(sourceURL)) != nil else {
            return
        }
        _ = message
        downloads.insert(MobileDownloadRecord(
            sourceURL: sourceURL,
            sourceOrigin: initiatingOrigin,
            suggestedFilename: Self.safeFilename(
                sourceURL.lastPathComponent,
                fallback: "download"
            ),
            status: .failed,
            errorMessage: MobileDownloadFailurePresentation.message(for: .policy),
            isPrivate: isPrivate
        ), at: 0)
        persistRecoveryState()
    }

    public func cancel(_ id: UUID) {
        guard downloads.contains(where: {
            $0.id == id && ($0.status == .starting || $0.status == .downloading)
        }) else { return }
        update(id) { $0.status = .cancelled }
        retryContexts.removeValue(forKey: id)
        guard let download = activeDownloads[id] else {
            progressObservations.removeValue(forKey: id)?.invalidate()
            persistedProgressBuckets.removeValue(forKey: id)
            webViews.removeValue(forKey: id)
            return
        }
        download.cancel { [weak self] _ in
            Task { @MainActor in
                self?.finish(id: id, download: download)
            }
        }
    }

    public func removeFinished() {
        let removedIDs = Set(downloads.lazy.filter {
            [.completed, .failed, .cancelled].contains($0.status)
        }.map(\.id))
        downloads.removeAll { removedIDs.contains($0.id) }
        retryContexts = retryContexts.filter { !removedIDs.contains($0.key) }
        persistRecoveryState()
    }

    public func removeFinished(isPrivate: Bool) {
        let removedIDs = Set(downloads.lazy.filter {
            $0.isPrivate == isPrivate &&
                [.completed, .failed, .cancelled].contains($0.status)
        }.map(\.id))
        downloads.removeAll { removedIDs.contains($0.id) }
        retryContexts = retryContexts.filter { !removedIDs.contains($0.key) }
        persistRecoveryState()
    }

    /// Removes one terminal download from the visible failure card. The
    /// underlying partial file is never presented as a completed download.
    public func dismissTerminalDownload(_ id: UUID) {
        guard let record = downloads.first(where: { $0.id == id }),
              [.failed, .cancelled].contains(record.status) else { return }
        downloads.removeAll { $0.id == id }
        retryContexts.removeValue(forKey: id)
        persistRecoveryState()
    }

    /// Ends the in-memory private-download lifetime with the private browsing
    /// session. Completed files remain user-owned, but no private request,
    /// progress, error, WebView, or download object may be projected into a
    /// later private session.
    public func endPrivateSession() {
        let privateIDs = Set(downloads.lazy.filter(\.isPrivate).map(\.id))
        guard !privateIDs.isEmpty else { return }

        let downloadsToCancel = privateIDs.compactMap { activeDownloads[$0] }
        for id in privateIDs {
            progressObservations.removeValue(forKey: id)?.invalidate()
            persistedProgressBuckets.removeValue(forKey: id)
            activeDownloads.removeValue(forKey: id)
            webViews.removeValue(forKey: id)
            retryContexts.removeValue(forKey: id)
        }
        recordIDByDownload = recordIDByDownload.filter {
            !privateIDs.contains($0.value)
        }
        downloads.removeAll { $0.isPrivate }
        persistRecoveryState()

        // WKDownload resume data is intentionally discarded: it can contain
        // cookies, credentials, headers, or other request material.
        for download in downloadsToCancel {
            download.cancel { _ in }
        }
    }

    /// Drains the coalesced recovery writer before a background transition or
    /// an exact-candidate test exits. File I/O remains off the main actor.
    public func flushRecoveryState() async {
        await loadRecoveryState()
        persistRecoveryState()
        while let task = recoveryPersistenceTask {
            await task.value
        }
    }

    public func download(
        _ download: WKDownload,
        decideDestinationUsing response: URLResponse,
        suggestedFilename: String
    ) async -> URL? {
        guard let id = recordIDByDownload[ObjectIdentifier(download)] else { return nil }
        guard downloads.first(where: { $0.id == id }).map({
            $0.status == .starting || $0.status == .downloading
        }) == true else { return nil }
        do {
            try FileManager.default.createDirectory(
                at: directoryURL,
                withIntermediateDirectories: true
            )
            let safeName = Self.safeFilename(suggestedFilename, fallback: "download")
            let destination = uniqueDestination(for: safeName)
            let accepted = applyRuntimeUpdate(
                .destination(
                    filename: destination.lastPathComponent,
                    url: destination,
                    expectedContentLength: response.expectedContentLength
                ),
                to: id
            )
            return accepted ? destination : nil
        } catch {
            _ = applyRuntimeUpdate(
                .failed(message: MobileDownloadFailurePresentation.message(
                    for: .destination,
                    underlyingError: error
                )),
                to: id
            )
            return nil
        }
    }

    public func downloadDidFinish(_ download: WKDownload) {
        guard let id = recordIDByDownload[ObjectIdentifier(download)] else { return }
        _ = applyRuntimeUpdate(.finished, to: id)
        finish(id: id, download: download)
    }

    public func download(
        _ download: WKDownload,
        didFailWithError error: any Error,
        resumeData: Data?
    ) {
        guard let id = recordIDByDownload[ObjectIdentifier(download)] else { return }
        // WebKit resume data is an opaque request archive and can contain
        // credentials, cookies or headers. Keep it memory-only and deliberately
        // discard it rather than claiming a resumable download after relaunch.
        _ = resumeData
        _ = applyRuntimeUpdate(
            .failed(message: MobileDownloadFailurePresentation.message(
                for: .transfer,
                underlyingError: error
            )),
            to: id
        )
        finish(id: id, download: download)
    }

    @discardableResult
    private func applyRuntimeUpdate(
        _ update: MobileDownloadRuntimeUpdate,
        to id: UUID
    ) -> Bool {
        guard let index = downloads.firstIndex(where: { $0.id == id }),
              downloads[index].applyRuntimeUpdate(update) else {
            return false
        }
        persistRecoveryState()
        return true
    }

    private func update(
        _ id: UUID,
        persist: Bool = true,
        mutation: (inout MobileDownloadRecord) -> Void
    ) {
        guard let index = downloads.firstIndex(where: { $0.id == id }) else { return }
        mutation(&downloads[index])
        if persist { persistRecoveryState() }
    }

    private func observeProgress(of download: WKDownload, id: UUID) {
        let observation = download.progress.observe(
            \.fractionCompleted,
            options: [.initial, .new]
        ) { [weak self] progress, _ in
            let completedUnitCount = progress.completedUnitCount
            let totalUnitCount = progress.totalUnitCount
            let fractionCompleted = progress.isIndeterminate || totalUnitCount <= 0
                ? nil
                : progress.fractionCompleted
            Task { @MainActor [weak self] in
                self?.updateProgress(
                    id: id,
                    completedUnitCount: completedUnitCount,
                    totalUnitCount: totalUnitCount,
                    fractionCompleted: fractionCompleted
                )
            }
        }
        progressObservations[id] = observation
    }

    private func updateProgress(
        id: UUID,
        completedUnitCount: Int64,
        totalUnitCount: Int64,
        fractionCompleted: Double?
    ) {
        var shouldPersist = false
        update(id, persist: false) {
            guard $0.status == .starting || $0.status == .downloading else { return }
            $0.bytesReceived = max(completedUnitCount, 0)
            if totalUnitCount > 0 {
                $0.totalBytesExpected = totalUnitCount
            }
            $0.progressFraction = fractionCompleted.flatMap { fraction in
                fraction.isFinite ? min(max(fraction, 0), 1) : nil
            }
            let nextBucket = Self.progressPersistenceBucket(for: $0)
            if nextBucket > (persistedProgressBuckets[id] ?? -1) {
                persistedProgressBuckets[id] = nextBucket
                shouldPersist = true
            }
        }
        if shouldPersist { persistRecoveryState() }
    }

    private func finish(id: UUID, download: WKDownload) {
        progressObservations.removeValue(forKey: id)?.invalidate()
        persistedProgressBuckets.removeValue(forKey: id)
        activeDownloads.removeValue(forKey: id)
        webViews.removeValue(forKey: id)
        recordIDByDownload.removeValue(forKey: ObjectIdentifier(download))
        if downloads.first(where: { $0.id == id })?.status != .failed {
            retryContexts.removeValue(forKey: id)
        }
    }

    private func discardRuntimeAttempt(_ id: UUID) {
        progressObservations.removeValue(forKey: id)?.invalidate()
        persistedProgressBuckets.removeValue(forKey: id)
        webViews.removeValue(forKey: id)
        guard let download = activeDownloads.removeValue(forKey: id) else { return }
        recordIDByDownload.removeValue(forKey: ObjectIdentifier(download))
        download.cancel { _ in }
    }

    private func persistRecoveryState() {
        pendingRecoverySnapshot = downloads
        guard recoveryPersistenceTask == nil else { return }
        recoveryPersistenceTask = Task { [weak self] in
            await self?.drainRecoveryPersistenceQueue()
        }
    }

    private func drainRecoveryPersistenceQueue() async {
        while let snapshot = pendingRecoverySnapshot {
            pendingRecoverySnapshot = nil
            do {
                try await recoveryWriter.save(records: snapshot)
                recoveryErrorMessage = nil
            } catch {
                // Never surface file paths, request metadata, or platform error
                // details from this privacy-sensitive archive.
                recoveryErrorMessage = CompanionL10n.string(
                    "browser.download.recovery.failed",
                    fallback: "Download recovery could not be saved."
                )
            }
        }
        recoveryPersistenceTask = nil
    }

    private func uniqueDestination(for filename: String) -> URL {
        let reservedPaths = Set(downloads.compactMap(\.destinationURL).map {
            $0.standardizedFileURL.path
        })
        return Self.uniqueDestination(
            for: filename,
            directoryURL: directoryURL,
            reservedPaths: reservedPaths
        )
    }

    nonisolated static func uniqueDestination(
        for filename: String,
        directoryURL: URL,
        reservedPaths: Set<String>,
        fileExists: (String) -> Bool = FileManager.default.fileExists(atPath:)
    ) -> URL {
        let source = URL(fileURLWithPath: filename)
        let stem = source.deletingPathExtension().lastPathComponent
        let ext = source.pathExtension
        var candidate = directoryURL.appendingPathComponent(filename)
        var suffix = 2
        while reservedPaths.contains(candidate.standardizedFileURL.path) ||
                fileExists(candidate.path) {
            let nextName = ext.isEmpty ? "\(stem)-\(suffix)" : "\(stem)-\(suffix).\(ext)"
            candidate = directoryURL.appendingPathComponent(nextName)
            suffix += 1
        }
        return candidate
    }

    private static func progressPersistenceBucket(for record: MobileDownloadRecord) -> Int {
        if let fraction = record.progressFraction {
            return Int((min(max(fraction, 0), 1) * 20).rounded(.down))
        }
        return Int(min(record.bytesReceived / (5 * 1_024 * 1_024), Int64(Int.max)))
    }

    nonisolated public static func safeFilename(_ value: String, fallback: String) -> String {
        let normalized = value.replacingOccurrences(of: "\\", with: "/")
        let rawLeaf = normalized
            .split(separator: "/", omittingEmptySubsequences: true)
            .last
            .map(String.init) ?? ""
        let leaf = rawLeaf
            .replacingOccurrences(of: ":", with: "-")
            .unicodeScalars
            .filter { !CharacterSet.controlCharacters.contains($0) }
            .map(String.init)
            .joined()
            .trimmingCharacters(in: .whitespacesAndNewlines)
        guard !leaf.isEmpty, leaf != ".", leaf != ".." else { return fallback }
        return String(leaf.prefix(180))
    }
}

private actor MobileDownloadRecoveryWriter {
    private let store: MobileDownloadRecoveryStore

    init(store: MobileDownloadRecoveryStore) {
        self.store = store
    }

    func restoreRecords() -> [MobileDownloadRecord] {
        store.restoreRecords()
    }

    func save(records: [MobileDownloadRecord]) throws {
        try store.save(records: records)
    }
}
