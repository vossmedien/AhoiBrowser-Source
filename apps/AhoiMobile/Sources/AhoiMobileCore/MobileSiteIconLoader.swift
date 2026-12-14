import CryptoKit
import Foundation

/// The icon locations a page's own origin publishes, keyed by that origin.
/// Only http(s) URLs without user info qualify; the port is kept, the path,
/// query and fragment are dropped. No third-party icon service is ever used.
struct MobileSiteIconOrigin: Hashable, Sendable {
    let key: String
    let candidates: [URL]

    init?(pageURL: URL) {
        guard var components = URLComponents(url: pageURL, resolvingAgainstBaseURL: false),
              let scheme = components.scheme?.lowercased(),
              scheme == "http" || scheme == "https",
              components.user == nil,
              components.password == nil,
              let host = components.host, !host.isEmpty else {
            return nil
        }
        components.scheme = scheme
        if !host.contains(":") { components.host = host.lowercased() }
        if components.port == (scheme == "https" ? 443 : 80) {
            components.port = nil
        }
        components.query = nil
        components.fragment = nil
        components.path = ""
        guard let origin = components.string else { return nil }
        let candidates = ["/favicon.ico", "/apple-touch-icon.png"].compactMap { path in
            components.path = path
            return components.url
        }
        guard candidates.count == 2 else { return nil }
        key = origin
        self.candidates = candidates
    }

    init?(pageURL: String) {
        guard let url = URL(string: pageURL) else { return nil }
        self.init(pageURL: url)
    }
}

/// Fetches the icon a site publishes itself for rows whose page has no local
/// favicon (saved pages, other devices' tabs). Requests carry no cookies,
/// credentials or referrer, are capped in size, time and concurrency, and each
/// origin is attempted at most once per loader. Found icons are normalized to
/// a small PNG and kept in memory and in a bounded cache directory.
actor MobileSiteIconLoader {
    static let maximumResponseBytes = 256 * 1_024
    static let maximumConcurrentFetches = 4
    static let requestTimeout: TimeInterval = 10

    private let session: URLSession
    private let diskCache: MobileSiteIconDiskCache?
    private var memory: [String: Data] = [:]
    private var attempted: Set<String> = []
    private var inFlight: [String: Task<Data?, Never>] = [:]
    private var running = 0
    private var waiters: [CheckedContinuation<Void, Never>] = []
    private(set) var networkRequestCount = 0

    init(
        configuration: URLSessionConfiguration = MobileSiteIconLoader.makeConfiguration(),
        cacheDirectory: URL? = MobileSiteIconLoader.defaultCacheDirectory
    ) {
        Self.harden(configuration)
        session = URLSession(
            configuration: configuration,
            delegate: MobileSiteIconSessionDelegate(),
            delegateQueue: nil
        )
        diskCache = cacheDirectory.map(MobileSiteIconDiskCache.init(directory:))
    }

    deinit { session.invalidateAndCancel() }

    static func makeConfiguration() -> URLSessionConfiguration {
        URLSessionConfiguration.ephemeral
    }

    static var defaultCacheDirectory: URL? {
        FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask).first?
            .appendingPathComponent("SiteIcons", isDirectory: true)
    }

    private static func harden(_ configuration: URLSessionConfiguration) {
        configuration.httpShouldSetCookies = false
        configuration.httpCookieAcceptPolicy = .never
        configuration.httpCookieStorage = nil
        configuration.urlCredentialStorage = nil
        configuration.urlCache = nil
        configuration.requestCachePolicy = .reloadIgnoringLocalCacheData
        configuration.timeoutIntervalForRequest = requestTimeout
        configuration.timeoutIntervalForResource = requestTimeout
        configuration.httpMaximumConnectionsPerHost = 1
        configuration.waitsForConnectivity = false
    }

    /// The cached icon without any network request.
    func cachedIcon(for pageURL: URL) -> Data? {
        guard let origin = MobileSiteIconOrigin(pageURL: pageURL) else { return nil }
        return cached(origin.key)
    }

    /// The cached icon, or the result of the single attempt for this origin.
    func icon(for pageURL: URL) async -> Data? {
        guard let origin = MobileSiteIconOrigin(pageURL: pageURL) else { return nil }
        if let data = cached(origin.key) { return data }
        if let task = inFlight[origin.key] { return await task.value }
        guard attempted.insert(origin.key).inserted else { return nil }
        let task = Task { await self.fetch(origin) }
        inFlight[origin.key] = task
        let data = await task.value
        inFlight.removeValue(forKey: origin.key)
        if let data {
            memory[origin.key] = data
            diskCache?.store(data, for: origin.key)
        }
        return data
    }

    private func cached(_ key: String) -> Data? {
        if let data = memory[key] { return data }
        guard let data = diskCache?.load(key) else { return nil }
        memory[key] = data
        return data
    }

    private func fetch(_ origin: MobileSiteIconOrigin) async -> Data? {
        await acquire()
        defer { release() }
        for candidate in origin.candidates {
            if Task.isCancelled { return nil }
            networkRequestCount += 1
            if let body = await download(candidate),
               let data = MobileFaviconNormalizer.normalizedPNG(
                   from: body,
                   maximumInputBytes: Self.maximumResponseBytes
               ) {
                return data
            }
        }
        return nil
    }

    private func download(_ url: URL) async -> Data? {
        var request = URLRequest(
            url: url,
            cachePolicy: .reloadIgnoringLocalCacheData,
            timeoutInterval: Self.requestTimeout
        )
        request.httpShouldHandleCookies = false
        request.setValue("image/*", forHTTPHeaderField: "Accept")
        do {
            let (bytes, response) = try await session.bytes(for: request)
            guard let http = response as? HTTPURLResponse,
                  (200..<300).contains(http.statusCode),
                  !(http.mimeType ?? "").lowercased().hasPrefix("text/"),
                  http.expectedContentLength <= Int64(Self.maximumResponseBytes) else {
                bytes.task.cancel()
                return nil
            }
            var body = Data()
            for try await byte in bytes {
                body.append(byte)
                if body.count > Self.maximumResponseBytes {
                    bytes.task.cancel()
                    return nil
                }
            }
            return body
        } catch {
            return nil
        }
    }

    private func acquire() async {
        if running < Self.maximumConcurrentFetches {
            running += 1
            return
        }
        await withCheckedContinuation { waiters.append($0) }
    }

    private func release() {
        if waiters.isEmpty {
            running -= 1
        } else {
            waiters.removeFirst().resume()
        }
    }
}

/// Refuses authentication challenges and redirects away from http(s) or to
/// URLs carrying user info; server trust keeps the system evaluation.
private final class MobileSiteIconSessionDelegate: NSObject, URLSessionTaskDelegate, Sendable {
    func urlSession(
        _ session: URLSession,
        task: URLSessionTask,
        willPerformHTTPRedirection response: HTTPURLResponse,
        newRequest request: URLRequest
    ) async -> URLRequest? {
        guard let url = request.url, MobileSiteIconOrigin(pageURL: url) != nil else {
            return nil
        }
        var redirected = request
        redirected.setValue(nil, forHTTPHeaderField: "Referer")
        redirected.httpShouldHandleCookies = false
        return redirected
    }

    func urlSession(
        _ session: URLSession,
        task: URLSessionTask,
        didReceive challenge: URLAuthenticationChallenge
    ) async -> (URLSession.AuthChallengeDisposition, URLCredential?) {
        if challenge.protectionSpace.authenticationMethod == NSURLAuthenticationMethodServerTrust {
            return (.performDefaultHandling, nil)
        }
        return (.cancelAuthenticationChallenge, nil)
    }
}

/// Normalized icons keyed by a hash of the origin, bounded like the session
/// snapshot's favicon budget; the oldest files are evicted first.
struct MobileSiteIconDiskCache: Sendable {
    static let maximumTotalBytes = MobileBrowserSessionSnapshot.maximumTotalFaviconBytes
    static let maximumAge: TimeInterval = 30 * 24 * 60 * 60

    let directory: URL

    func load(_ key: String) -> Data? {
        let url = fileURL(key)
        guard let values = try? url.resourceValues(forKeys: [
            .contentModificationDateKey, .fileSizeKey,
        ]),
              let size = values.fileSize,
              size > 0,
              size <= MobileFaviconNormalizer.maximumNormalizedBytes else {
            return nil
        }
        if let modified = values.contentModificationDate,
           Date().timeIntervalSince(modified) > Self.maximumAge {
            try? FileManager.default.removeItem(at: url)
            return nil
        }
        return try? Data(contentsOf: url)
    }

    func store(_ data: Data, for key: String) {
        guard data.count <= MobileFaviconNormalizer.maximumNormalizedBytes else { return }
        let manager = FileManager.default
        do {
            try manager.createDirectory(at: directory, withIntermediateDirectories: true)
            try data.write(to: fileURL(key), options: .atomic)
        } catch {
            return
        }
        evictOverBudget(manager)
    }

    private func evictOverBudget(_ manager: FileManager) {
        let keys: [URLResourceKey] = [.contentModificationDateKey, .fileSizeKey]
        guard let files = try? manager.contentsOfDirectory(
            at: directory,
            includingPropertiesForKeys: keys
        ) else { return }
        var entries = files.compactMap { url -> (URL, Date, Int)? in
            guard let values = try? url.resourceValues(forKeys: Set(keys)) else { return nil }
            return (url, values.contentModificationDate ?? .distantPast, values.fileSize ?? 0)
        }
        var total = entries.reduce(0) { $0 + $1.2 }
        entries.sort { $0.1 < $1.1 }
        for entry in entries where total > Self.maximumTotalBytes {
            try? manager.removeItem(at: entry.0)
            total -= entry.2
        }
    }

    private func fileURL(_ key: String) -> URL {
        let digest = SHA256.hash(data: Data(key.utf8))
            .map { String(format: "%02x", $0) }
            .joined()
        return directory.appendingPathComponent(digest).appendingPathExtension("png")
    }
}
