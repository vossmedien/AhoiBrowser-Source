import Network
import UIKit
import WebKit
import XCTest
@testable import AhoiMobileCore

/// Loads a protected page with protected resources from a local server and
/// counts how often the person would be asked for the password.
@MainActor
final class MobileHTTPAuthenticationSessionTests: XCTestCase {
    func testNormalTabAsksOncePerSessionAndNeverSharesWithAnotherStore() async throws {
        let server = try await ProtectedServer.start()
        defer { server.stop() }
        let decider = SigningInDecider()
        let page = makePage(decider)
        try await load(server.url("/"), in: page)
        XCTAssertEqual(page.title, "/")
        try await load(server.url("/second"), in: page)
        XCTAssertEqual(page.title, "/second")
        XCTAssertEqual(decider.prompts, 1)

        // Clearing the website data signs out, also inside WebKit.
        decider.coordinator.forgetSignIns()
        try await load(server.url("/"), in: page)
        XCTAssertEqual(decider.prompts, 2)

        // Another website data store must ask itself.
        let otherDecider = SigningInDecider(coordinator: decider.coordinator, dataStoreID: UUID())
        try await load(server.url("/"), in: makePage(otherDecider))
        XCTAssertEqual(otherDecider.prompts, 1)
    }

    func testRejectedSignInIsForgottenAndPrivateTabsKeepNothing() async {
        let coordinator = MobileHTTPAuthenticationCoordinator()
        await signIn(coordinator)
        let hidden = await coordinator.request(request(), mayPrompt: false)
        XCTAssertEqual(hidden.1?.user, "test")
        XCTAssertEqual(hidden.1?.persistence, URLCredential.Persistence.none)

        let elsewhere = [request(port: 8443), request(isSecure: false), request(realm: "Other"),
                         request(isPrivate: true)]
        for other in elsewhere {
            let answer = await coordinator.request(other, mayPrompt: false)
            XCTAssertEqual(answer.0, .cancelAuthenticationChallenge)
        }

        // The site rejected the stored sign-in: ask again, also next time.
        for failures in [1, 0] {
            let answer = await coordinator.request(request(failures: failures), mayPrompt: false)
            XCTAssertEqual(answer.0, .cancelAuthenticationChallenge)
        }

        await signIn(coordinator, isPrivate: true)
        for isPrivate in [true, false] {
            let answer = await coordinator.request(request(isPrivate: isPrivate), mayPrompt: false)
            XCTAssertEqual(answer.0, .cancelAuthenticationChallenge)
        }
    }

    func testClearingWebsiteDataForgetsSignInsAndTabPictures() async {
        let browser = MobileBrowserController(
            store: InMemoryMobileBrowserSessionStore(), normalWebsiteDataStore: .nonPersistent()
        )
        await signIn(browser.httpAuthenticationCoordinator)
        let tab = MobileTabRecord(url: "https://example.com/")
        browser.tabPreviews.store(UIImage(), for: tab)
        XCTAssertNotNil(browser.tabPreviews.image(for: tab))

        await browser.clearWebsiteData()

        XCTAssertNil(browser.tabPreviews.image(for: tab))
        let answer = await browser.httpAuthenticationCoordinator.request(request(), mayPrompt: false)
        XCTAssertEqual(answer.0, .cancelAuthenticationChallenge)
    }

    private func request(
        port: Int = 443, isSecure: Bool = true, realm: String = "Test",
        isPrivate: Bool = false, failures: Int = 0
    ) -> MobileHTTPAuthenticationRequest {
        MobileHTTPAuthenticationRequest(
            tabID: UUID(), host: "example.com", realm: realm, isPrivate: isPrivate,
            isSecure: isSecure, previousFailureCount: failures, port: port
        )
    }

    private func signIn(
        _ coordinator: MobileHTTPAuthenticationCoordinator, isPrivate: Bool = false
    ) async {
        let request = request(isPrivate: isPrivate)
        let answer = Task { await coordinator.request(request) }
        while coordinator.pendingRequest == nil { await Task.yield() }
        coordinator.submit(requestID: request.id, username: "test", password: "example")
        _ = await answer.value
    }

    private func makePage(_ decider: SigningInDecider) -> WebPage {
        var configuration = WebPage.Configuration()
        configuration.websiteDataStore = .nonPersistent()
        return WebPage(configuration: configuration, navigationDecider: decider)
    }

    private func load(_ url: URL, in page: WebPage) async throws {
        for try await event in page.load(URLRequest(url: url)) where event == .finished { break }
    }
}

/// Answers through the product's coordinator, as the sign-in sheet does.
@MainActor
private final class SigningInDecider: WebPage.NavigationDeciding {
    let coordinator: MobileHTTPAuthenticationCoordinator
    private let dataStoreID: UUID?
    private(set) var prompts = 0

    init(
        coordinator: MobileHTTPAuthenticationCoordinator = MobileHTTPAuthenticationCoordinator(),
        dataStoreID: UUID? = nil
    ) {
        self.coordinator = coordinator
        self.dataStoreID = dataStoreID
    }

    func decideAuthenticationChallengeDisposition(
        for challenge: URLAuthenticationChallenge
    ) async -> (URLSession.AuthChallengeDisposition, URLCredential?) {
        let space = challenge.protectionSpace
        let request = MobileHTTPAuthenticationRequest(
            tabID: UUID(), host: space.host, realm: space.realm,
            isPrivate: false, isSecure: false,
            previousFailureCount: challenge.previousFailureCount,
            port: space.port, dataStoreID: dataStoreID
        )
        let known = await coordinator.request(request, mayPrompt: false)
        if known.1 != nil { return known }
        prompts += 1
        let answer = Task { await coordinator.request(request) }
        while coordinator.pendingRequest == nil { await Task.yield() }
        coordinator.submit(requestID: request.id, username: "test", password: "example")
        return await answer.value
    }
}

private final class ProtectedServer: Sendable {
    private let listener: NWListener
    private let port: UInt16

    private init(listener: NWListener, port: UInt16) {
        self.listener = listener
        self.port = port
    }

    func url(_ path: String) -> URL { URL(string: "http://127.0.0.1:\(port)\(path)")! }
    func stop() { listener.cancel() }

    static func start() async throws -> ProtectedServer {
        let parameters = NWParameters.tcp
        parameters.requiredInterfaceType = .loopback
        let listener = try NWListener(using: parameters, on: .any)
        listener.newConnectionHandler = { connection in
            connection.start(queue: .global())
            connection.receive(minimumIncompleteLength: 1, maximumLength: 16_384) { data, _, _, _ in
                let request = String(decoding: data ?? Data(), as: UTF8.self)
                let allowed = request.lowercased().contains("authorization: basic ")
                let path = request.split(separator: " ").dropFirst().first.map(String.init) ?? "/"
                let isPage = path == "/" || path == "/second"
                let body = !allowed ? "denied" : isPage
                    ? "<title>\(path)</title><link rel=stylesheet href=/a.css><script src=/b.js></script><img src=/c.png>"
                    : "/* ok */"
                let type = isPage ? "text/html" : path.hasSuffix("css") ? "text/css" : "text/javascript"
                let head = (allowed ? "HTTP/1.1 200 OK\r\n"
                    : "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"Test\"\r\n")
                    + "Content-Type: \(type)\r\nCache-Control: no-store\r\nContent-Length: \(body.utf8.count)\r\nConnection: close\r\n\r\n"
                connection.send(content: Data((head + body).utf8), completion: .contentProcessed { _ in
                    connection.cancel()
                })
            }
        }
        let port: UInt16 = try await withCheckedThrowingContinuation { continuation in
            listener.stateUpdateHandler = { state in
                switch state {
                case .ready:
                    listener.stateUpdateHandler = nil
                    continuation.resume(returning: listener.port?.rawValue ?? 0)
                case let .failed(error):
                    listener.stateUpdateHandler = nil
                    continuation.resume(throwing: error)
                default: break
                }
            }
            listener.start(queue: .global())
        }
        return ProtectedServer(listener: listener, port: port)
    }
}
