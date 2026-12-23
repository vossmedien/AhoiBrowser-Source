import Foundation
import WebKit
import XCTest
@testable import AhoiMobileCore

/// ADR 0012 section 4, v1 against real WebKit: nothing is granted silently,
/// private browsing stays off until switched on, and removal removes.
@MainActor
final class MobileExtensionCenterTests: XCTestCase {
    private var root: URL!
    private var configuration: WKWebExtensionController.Configuration!

    override func setUp() async throws {
        root = URL.temporaryDirectory.appending(path: "extcenter-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        configuration = .nonPersistent()
    }

    override func tearDown() async throws {
        try? FileManager.default.removeItem(at: root)
    }

    private func makeCenter() async -> MobileExtensionCenter {
        let center = MobileExtensionCenter(root: root.appending(path: "store"), configuration: configuration)
        await center.prepare()
        return center
    }

    private func install(_ center: MobileExtensionCenter) async throws -> UUID {
        let source = root.appending(path: "flag.zip")
        try TestExtensionFixture.zip().write(to: source)
        let candidate = try await center.inspect(source)
        XCTAssertEqual(candidate.name, "Ahoi Test Flag")
        XCTAssertEqual(candidate.manifest.unsupportedPermissions, ["tabs"])
        XCTAssertTrue(center.records.isEmpty, "Inspection alone installs nothing.")
        try await center.install(candidate)
        return try XCTUnwrap(center.records.first?.id)
    }

    /// What the content script did on a fresh page with this configuration.
    private func flag(
        _ center: MobileExtensionCenter, at url: URL, mode: MobileBrowsingMode = .normal,
        usesDefaultStore: Bool = true
    ) async throws -> String {
        var configuration = WebPage.Configuration()
        // WebKit treats every non-persistent store as private browsing.
        configuration.websiteDataStore = mode == .privateBrowsing ? .nonPersistent() : .default()
        center.attach(to: &configuration, mode: mode, usesDefaultWebsiteDataStore: usesDefaultStore)
        let page = WebPage(configuration: configuration)
        for try await _ in page.load(url) {}
        // `document_end` scripts run around the load event.
        try await Task.sleep(for: .milliseconds(400))
        let value = try await page.callJavaScript(
            "return document.documentElement.dataset.ahoiTestFlag || 'off'")
        return try XCTUnwrap(value as? String)
    }

    func testInstallGrantsNoSiteAndPrivateStaysOff() async throws {
        let server = try TestPageServer()
        let url = try await server.start()
        let center = await makeCenter()
        let id = try await install(center)
        let context = try XCTUnwrap(center.contexts[id])
        XCTAssertTrue(context.grantedPermissionMatchPatterns.isEmpty)
        XCTAssertFalse(context.hasAccess(to: url))
        XCTAssertFalse(context.hasAccessToPrivateData)
        XCTAssertTrue(context.hasPermission(.storage))
        XCTAssertFalse(context.hasPermission(.tabs))
        XCTAssertTrue(center.privateContexts.isEmpty)
        XCTAssertEqual(center.records.first?.allowsPrivate, false)
        let undecided = try await flag(center, at: url)
        XCTAssertEqual(undecided, "off")

        center.updatePrompt(url: url, isPrivate: false)
        XCTAssertEqual(center.sitePrompt?.site, "127.0.0.1")
        center.updatePrompt(url: url, isPrivate: true)
        XCTAssertNil(center.sitePrompt, "No question for an extension that is off in private browsing.")
        center.updatePrompt(url: URL(string: "https://example.com/"), isPrivate: false)
        XCTAssertNil(center.sitePrompt, "No question for a site the extension never asked for.")
    }

    func testDenyAllowPersistDisableAndEnable() async throws {
        let server = try TestPageServer()
        let url = try await server.start()
        var center = await makeCenter()
        let id = try await install(center)

        center.updatePrompt(url: url, isPrivate: false)
        let reloads = center.reloadRequest
        center.answer(try XCTUnwrap(center.sitePrompt), .denied)
        XCTAssertEqual(center.reloadRequest, reloads, "A refusal leaves the page as it is.")
        let denied = try await flag(center, at: url)
        XCTAssertEqual(denied, "off")
        center.updatePrompt(url: url, isPrivate: false)
        XCTAssertNil(center.sitePrompt)

        try center.setDecision(.allowed, for: id, site: "127.0.0.1", isPrivate: false)
        XCTAssertGreaterThan(center.reloadRequest, reloads)
        let allowed = try await flag(center, at: url)
        XCTAssertEqual(allowed, "on")
        let separated = try await flag(center, at: url, usesDefaultStore: false)
        XCTAssertEqual(separated, "off", "Separated Workspaces never get extensions.")

        center = await makeCenter()
        XCTAssertEqual(center.records.first?.allowedSites, ["127.0.0.1"])
        let relaunched = try await flag(center, at: url)
        XCTAssertEqual(relaunched, "on")

        try await center.setEnabled(false, for: id)
        XCTAssertTrue(center.contexts.isEmpty)
        let disabled = try await flag(center, at: url)
        XCTAssertEqual(disabled, "off")
        try await center.setEnabled(true, for: id)
        let enabled = try await flag(center, at: url)
        XCTAssertEqual(enabled, "on")
    }

    func testPrivateBrowsingNeedsItsOwnSwitchAndKeepsNoHosts() async throws {
        let server = try TestPageServer()
        let url = try await server.start()
        let center = await makeCenter()
        let id = try await install(center)
        try center.setDecision(.allowed, for: id, site: "127.0.0.1", isPrivate: false)
        let off = try await flag(center, at: url, mode: .privateBrowsing)
        XCTAssertEqual(off, "off")

        try await center.setAllowsPrivate(true, for: id)
        XCTAssertEqual(center.privateContexts[id]?.hasAccessToPrivateData, true)
        let on = try await flag(center, at: url, mode: .privateBrowsing)
        XCTAssertEqual(on, "on")

        try center.setDecision(.allowed, for: id, site: "private.example", isPrivate: true)
        let registry = try String(
            contentsOf: center.store.root.appending(path: "registry.json"), encoding: .utf8)
        XCTAssertFalse(registry.contains("private.example"))
        center.endPrivateSession()
        XCTAssertEqual(center.decision(for: id, site: "private.example", isPrivate: true), .undecided)

        try await center.setAllowsPrivate(false, for: id)
        XCTAssertTrue(center.privateContexts.isEmpty)
        let again = try await flag(center, at: url, mode: .privateBrowsing)
        XCTAssertEqual(again, "off")
    }

    func testRemovalDeletesFilesPermissionsAndStoredData() async throws {
        configuration = .init(identifier: UUID())
        let center = await makeCenter()
        let id = try await install(center)
        try center.setDecision(.allowed, for: id, site: "127.0.0.1", isPrivate: false)
        let context = try XCTUnwrap(center.contexts[id])
        XCTAssertEqual(center.manifest(for: id)?.runsWorkerAsPage, true)
        let started = expectation(description: "The service worker's script runs as a background page.")
        context.loadBackgroundContent { error in
            XCTAssertNil(error)
            started.fulfill()
        }
        await fulfillment(of: [started], timeout: 15)
        try await Task.sleep(for: .seconds(1))
        let types = WKWebExtensionController.allExtensionDataTypes
        let before = await center.controller.dataRecord(ofTypes: types, for: context)
        XCTAssertGreaterThan(before?.totalSizeInBytes ?? 0, 0, "The fixture stored something.")

        // Also from the switched-off state.
        try await center.setEnabled(false, for: id)
        try await center.remove(id)

        XCTAssertTrue(center.records.isEmpty)
        XCTAssertTrue(center.contexts.isEmpty)
        XCTAssertFalse(FileManager.default.fileExists(atPath: center.store.folder(for: id).path))
        let left = await center.controller.dataRecords(ofTypes: types)
        XCTAssertFalse(left.contains {
            $0.uniqueIdentifier == id.uuidString.lowercased() && $0.totalSizeInBytes > 0
        })
    }

    func testDiscardedCandidateLeavesNothingAndUnreadableRegistryIsKept() async throws {
        let center = await makeCenter()
        let source = root.appending(path: "flag.zip")
        try TestExtensionFixture.zip().write(to: source)
        let candidate = try await center.inspect(source)
        center.discard(candidate)
        let staging = center.store.root.appending(path: "Staging")
        XCTAssertEqual((try? FileManager.default.contentsOfDirectory(atPath: staging.path))?.count ?? 0, 0)

        try FileManager.default.createDirectory(at: center.store.root, withIntermediateDirectories: true)
        let registry = center.store.root.appending(path: "registry.json")
        try Data("{\"version\":99}".utf8).write(to: registry)
        let newer = await makeCenter()
        XCTAssertTrue(newer.isReadOnly)
        XCTAssertEqual(try String(contentsOf: registry, encoding: .utf8), "{\"version\":99}")
    }
}
