import Foundation
import UIKit
import XCTest
@testable import AhoiMobileCore

final class MobileSiteIconLoaderTests: XCTestCase {
    private var cacheDirectory: URL!

    override func setUp() {
        super.setUp()
        SiteIconStubProtocol.reset()
        cacheDirectory = FileManager.default.temporaryDirectory
            .appendingPathComponent("site-icon-tests-\(UUID().uuidString)", isDirectory: true)
    }

    override func tearDown() {
        try? FileManager.default.removeItem(at: cacheDirectory)
        SiteIconStubProtocol.reset()
        super.tearDown()
    }

    func testCandidatesUseOnlyThePageOriginAndKeepThePort() throws {
        let origin = try XCTUnwrap(MobileSiteIconOrigin(
            pageURL: URL(string: "https://Example.COM:8443/deep/page.html?q=secret#part")!
        ))
        XCTAssertEqual(origin.key, "https://example.com:8443")
        XCTAssertEqual(origin.candidates.map(\.absoluteString), [
            "https://example.com:8443/favicon.ico",
            "https://example.com:8443/apple-touch-icon.png",
        ])

        let defaultPort = try XCTUnwrap(MobileSiteIconOrigin(
            pageURL: URL(string: "http://example.org:80/a/b")!
        ))
        XCTAssertEqual(defaultPort.key, "http://example.org")
        XCTAssertEqual(defaultPort.candidates.first?.absoluteString, "http://example.org/favicon.ico")
        XCTAssertEqual(
            MobileSiteIconOrigin(pageURL: URL(string: "http://[::1]:8080/x?y")!)?
                .candidates.first?.absoluteString,
            "http://[::1]:8080/favicon.ico"
        )
        XCTAssertEqual(
            MobileSiteIconOrigin(pageURL: URL(string: "https://example.org/x")!)?.key,
            MobileSiteIconOrigin(pageURL: URL(string: "https://example.org:443/y?z")!)?.key
        )
    }

    func testNonWebAndCredentialedURLsHaveNoCandidates() {
        for value in [
            "ftp://example.com/file",
            "file:///etc/hosts",
            "data:text/html,hi",
            "javascript:alert(1)",
            "about:blank",
            "https://user@example.com/",
            "https://user:pass@example.com/",
            "https:///no-host",
        ] {
            guard let url = URL(string: value) else { continue }
            XCTAssertNil(MobileSiteIconOrigin(pageURL: url), value)
        }
        XCTAssertNil(MobileSiteIconOrigin(pageURL: "not a url"))
    }

    func testFetchesFaviconOnceAndRequestCarriesNoCookieOrReferrer() async throws {
        SiteIconStubProtocol.responses["https://icons.test/favicon.ico"] = .image(Self.pngData())
        let loader = makeLoader()
        let page = URL(string: "https://icons.test/article?id=1")!

        let first = await loader.icon(for: page)
        XCTAssertNotNil(first)
        XCTAssertNotNil(UIImage(data: try XCTUnwrap(first)))
        let second = await loader.icon(for: URL(string: "https://icons.test/other")!)
        XCTAssertEqual(first, second)

        let requests = SiteIconStubProtocol.requests
        XCTAssertEqual(requests.map { $0.url?.absoluteString }, ["https://icons.test/favicon.ico"])
        let request = try XCTUnwrap(requests.first)
        XCTAssertNil(request.value(forHTTPHeaderField: "Cookie"))
        XCTAssertNil(request.value(forHTTPHeaderField: "Referer"))
        XCTAssertNil(request.value(forHTTPHeaderField: "Authorization"))
        XCTAssertFalse(request.httpShouldHandleCookies)
    }

    func testFailedOriginIsAttemptedOnlyOnceAndFallsBackToTouchIcon() async {
        SiteIconStubProtocol.responses["https://missing.test/favicon.ico"] = .status(404)
        SiteIconStubProtocol.responses["https://missing.test/apple-touch-icon.png"] = .status(404)
        SiteIconStubProtocol.responses["https://touch.test/favicon.ico"] = .status(404)
        SiteIconStubProtocol.responses["https://touch.test/apple-touch-icon.png"] = .image(Self.pngData())
        let loader = makeLoader()

        let missingFirst = await loader.icon(for: URL(string: "https://missing.test/a")!)
        let missingSecond = await loader.icon(for: URL(string: "https://missing.test/b")!)
        XCTAssertNil(missingFirst)
        XCTAssertNil(missingSecond)
        let touch = await loader.icon(for: URL(string: "https://touch.test/")!)
        XCTAssertNotNil(touch)

        XCTAssertEqual(SiteIconStubProtocol.requests.map { $0.url?.absoluteString }, [
            "https://missing.test/favicon.ico",
            "https://missing.test/apple-touch-icon.png",
            "https://touch.test/favicon.ico",
            "https://touch.test/apple-touch-icon.png",
        ])
    }

    func testConcurrentCallersForOneOriginShareOneAttempt() async {
        SiteIconStubProtocol.responses["https://shared.test/favicon.ico"] = .image(Self.pngData())
        let loader = makeLoader()
        let results = await withTaskGroup(of: Data?.self) { group in
            for index in 0..<6 {
                group.addTask { await loader.icon(for: URL(string: "https://shared.test/\(index)")!) }
            }
            return await group.reduce(into: [Data?]()) { $0.append($1) }
        }
        XCTAssertEqual(results.compactMap { $0 }.count, 6)
        XCTAssertEqual(SiteIconStubProtocol.requests.count, 1)
    }

    func testOversizedResponseIsRejected() async {
        let oversized = Self.pngData() + Data(count: MobileSiteIconLoader.maximumResponseBytes)
        SiteIconStubProtocol.responses["https://large.test/favicon.ico"] = .image(oversized)
        SiteIconStubProtocol.responses["https://large.test/apple-touch-icon.png"] = .status(404)
        SiteIconStubProtocol.responses["https://large-undeclared.test/favicon.ico"] =
            .image(oversized, declaresLength: false)
        SiteIconStubProtocol.responses["https://large-undeclared.test/apple-touch-icon.png"] = .status(404)
        let loader = makeLoader()

        let declared = await loader.icon(for: URL(string: "https://large.test/")!)
        let undeclared = await loader.icon(for: URL(string: "https://large-undeclared.test/")!)
        XCTAssertNil(declared)
        XCTAssertNil(undeclared)
    }

    func testNonImageBodyIsRejected() async {
        SiteIconStubProtocol.responses["https://html.test/favicon.ico"] =
            .image(Data("<html>nope</html>".utf8), mime: "text/html")
        SiteIconStubProtocol.responses["https://html.test/apple-touch-icon.png"] =
            .image(Data("not an image".utf8), mime: "image/png")
        let loader = makeLoader()
        let icon = await loader.icon(for: URL(string: "https://html.test/")!)
        XCTAssertNil(icon)
    }

    func testCacheHitAvoidsNetworkAcrossLoaders() async {
        SiteIconStubProtocol.responses["https://cached.test/favicon.ico"] = .image(Self.pngData())
        let first = makeLoader()
        let fetched = await first.icon(for: URL(string: "https://cached.test/page")!)
        XCTAssertNotNil(fetched)
        XCTAssertEqual(SiteIconStubProtocol.requests.count, 1)
        let memoryHit = await first.cachedIcon(for: URL(string: "https://cached.test/again")!)
        XCTAssertEqual(memoryHit, fetched)

        let second = makeLoader()
        let diskHit = await second.icon(for: URL(string: "https://cached.test/other")!)
        XCTAssertEqual(diskHit, fetched)
        XCTAssertEqual(SiteIconStubProtocol.requests.count, 1)
        let secondNetworkCount = await second.networkRequestCount
        XCTAssertEqual(secondNetworkCount, 0)
    }

    func testDiskCacheStaysWithinBudget() throws {
        let cache = MobileSiteIconDiskCache(directory: cacheDirectory)
        let entry = Data(count: 100 * 1_024)
        let count = MobileSiteIconDiskCache.maximumTotalBytes / entry.count + 8
        for index in 0..<count {
            cache.store(entry, for: "https://budget\(index).test")
        }
        let files = try FileManager.default.contentsOfDirectory(
            at: cacheDirectory,
            includingPropertiesForKeys: [.fileSizeKey]
        )
        let total = try files.reduce(0) {
            $0 + (try $1.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0)
        }
        XCTAssertLessThanOrEqual(total, MobileSiteIconDiskCache.maximumTotalBytes)
        XCTAssertNotNil(cache.load("https://budget\(count - 1).test"))
    }

    private func makeLoader() -> MobileSiteIconLoader {
        let configuration = URLSessionConfiguration.ephemeral
        configuration.protocolClasses = [SiteIconStubProtocol.self]
        return MobileSiteIconLoader(configuration: configuration, cacheDirectory: cacheDirectory)
    }

    private static func pngData() -> Data {
        UIGraphicsImageRenderer(size: CGSize(width: 16, height: 16)).pngData { context in
            UIColor.systemTeal.setFill()
            context.fill(CGRect(x: 0, y: 0, width: 16, height: 16))
        }
    }
}

private final class SiteIconStubProtocol: URLProtocol, @unchecked Sendable {
    enum Response {
        case status(Int)
        case image(Data, mime: String = "image/png", declaresLength: Bool = true)
    }

    private static let lock = NSLock()
    nonisolated(unsafe) private static var storedResponses: [String: Response] = [:]
    nonisolated(unsafe) private static var storedRequests: [URLRequest] = []

    static var responses: [String: Response] {
        get { lock.withLock { storedResponses } }
        set { lock.withLock { storedResponses = newValue } }
    }

    static var requests: [URLRequest] { lock.withLock { storedRequests } }

    static func reset() {
        lock.withLock {
            storedResponses = [:]
            storedRequests = []
        }
    }

    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }

    override func startLoading() {
        Self.lock.withLock { Self.storedRequests.append(request) }
        guard let url = request.url else { return }
        let response = Self.responses[url.absoluteString] ?? .status(404)
        switch response {
        case let .status(code):
            let http = HTTPURLResponse(url: url, statusCode: code, httpVersion: "HTTP/1.1", headerFields: [:])!
            client?.urlProtocol(self, didReceive: http, cacheStoragePolicy: .notAllowed)
            client?.urlProtocolDidFinishLoading(self)
        case let .image(data, mime, declaresLength):
            var headers = ["Content-Type": mime]
            if declaresLength { headers["Content-Length"] = String(data.count) }
            let http = HTTPURLResponse(url: url, statusCode: 200, httpVersion: "HTTP/1.1", headerFields: headers)!
            client?.urlProtocol(self, didReceive: http, cacheStoragePolicy: .notAllowed)
            var offset = 0
            while offset < data.count {
                let end = min(offset + 16 * 1_024, data.count)
                client?.urlProtocol(self, didLoad: data.subdata(in: offset..<end))
                offset = end
            }
            client?.urlProtocolDidFinishLoading(self)
        }
    }

    override func stopLoading() {}
}
