import Foundation
import XCTest
@testable import AhoiMobileCore

final class MobileExtensionPackageTests: XCTestCase {
    private var root: URL!

    override func setUpWithError() throws {
        root = URL.temporaryDirectory.appending(path: "extpkg-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? FileManager.default.removeItem(at: root)
    }

    private var staging: URL { root.appending(path: "staging") }

    private func stageZip(
        _ data: Data, limits: MobileExtensionPackageLimits = .standard
    ) throws -> URL {
        let source = root.appending(path: "\(UUID().uuidString).zip")
        try data.write(to: source)
        return try MobileExtensionPackage.stage(source, into: staging, limits: limits)
    }

    private func assertRejected(
        _ files: [TestZip.File], _ expected: MobileExtensionPackageError,
        limits: MobileExtensionPackageLimits = .standard,
        file: StaticString = #filePath, line: UInt = #line
    ) {
        let manifest = TestZip.File(name: "manifest.json", data: Data(TestExtensionFixture.manifest.utf8))
        XCTAssertThrowsError(try stageZip(TestZip.make([manifest] + files), limits: limits),
                             file: file, line: line) {
            XCTAssertEqual($0 as? MobileExtensionPackageError, expected, file: file, line: line)
        }
        XCTAssertFalse(FileManager.default.fileExists(atPath: staging.path),
                       "A rejected package leaves nothing behind.", file: file, line: line)
    }

    func testDeflatedAndWrappedArchivesUnpack() throws {
        let unpacked = try stageZip(TestZip.make(TestExtensionFixture.files.map {
            TestZip.File(name: "flag/" + $0.key, data: Data($0.value.utf8), deflate: true)
        } + [TestZip.File(name: "__MACOSX/flag/._manifest.json", data: Data("x".utf8))]))
        XCTAssertEqual(unpacked.lastPathComponent, "flag")
        XCTAssertEqual(
            try String(contentsOf: unpacked.appending(path: "content.js"), encoding: .utf8),
            TestExtensionFixture.files["content.js"])
    }

    func testPathTraversalAndAbsolutePathsAreRejected() {
        for name in ["../evil.js", "a/../../evil.js", "/etc/evil.js", "a\\..\\evil.js", "a//b.js", "./b.js"] {
            assertRejected([.init(name: name, data: Data("x".utf8))], .unsafePath(name))
        }
        XCTAssertFalse(FileManager.default.fileExists(atPath: root.appending(path: "evil.js").path))
    }

    func testLinksEncryptionDuplicatesAndDamageAreRejected() {
        assertRejected([.init(name: "link", data: Data("/etc/passwd".utf8), mode: 0o120777)],
                       .symbolicLink("link"))
        assertRejected([.init(name: "secret.js", data: Data("x".utf8), flags: 1)], .unsupportedArchive)
        assertRejected([.init(name: "A.js", data: Data()), .init(name: "a.js", data: Data())],
                       .unsafePath("a.js"))
        // Declared smaller than the data: the inflate ceiling holds.
        assertRejected([.init(name: "bomb.js", data: Data(repeating: 0, count: 100_000),
                              deflate: true, declaredSize: 10)], .corrupted)
    }

    func testSizeAndCountLimits() {
        var limits = MobileExtensionPackageLimits.standard
        limits.maximumFileBytes = 1_024
        assertRejected([.init(name: "big.bin", data: Data(count: 1_025))], .tooLarge, limits: limits)
        limits.maximumFileBytes = 1_024
        limits.maximumTotalBytes = 1_500
        assertRejected([.init(name: "a", data: Data(count: 1_000)), .init(name: "b", data: Data(count: 1_000))],
                       .tooLarge, limits: limits)
        limits = .standard
        limits.maximumFiles = 3
        assertRejected((0..<3).map { .init(name: "f\($0)", data: Data()) }, .tooManyFiles, limits: limits)
    }

    func testNotAZipAndMissingManifest() throws {
        XCTAssertThrowsError(try stageZip(Data("not a zip file at all, sorry".utf8))) {
            XCTAssertEqual($0 as? MobileExtensionPackageError, .notAPackage)
        }
        XCTAssertThrowsError(try stageZip(TestZip.make([.init(name: "readme", data: Data())]))) {
            XCTAssertEqual($0 as? MobileExtensionPackageError, .missingManifest)
        }
    }

    func testFolderImportCopiesAndRejectsLinks() throws {
        let source = root.appending(path: "source")
        try FileManager.default.createDirectory(at: source, withIntermediateDirectories: true)
        for (name, text) in TestExtensionFixture.files {
            try Data(text.utf8).write(to: source.appending(path: name))
        }
        let unpacked = try MobileExtensionPackage.stage(source, into: staging)
        XCTAssertTrue(FileManager.default.fileExists(atPath: unpacked.appending(path: "popup.html").path))
        try FileManager.default.removeItem(at: staging)

        try FileManager.default.createSymbolicLink(
            at: source.appending(path: "outside"), withDestinationURL: root)
        XCTAssertThrowsError(try MobileExtensionPackage.stage(source, into: staging)) {
            XCTAssertEqual($0 as? MobileExtensionPackageError, .symbolicLink("outside"))
        }
        XCTAssertFalse(FileManager.default.fileExists(atPath: staging.path))
    }

    func testManifestSupportIsReportedNeverDropped() throws {
        let manifest = try MobileExtensionManifest.parse(Data(#"""
        {"manifest_version": 3, "name": "x", "options_page": "o.html",
         "permissions": ["storage", "tabs", "cookies", "https://a.example/*"],
         "optional_permissions": ["history"],
         "content_scripts": [{"matches": ["<all_urls>"], "js": ["c.js"]}],
         "action": {}}
        """#.utf8))
        XCTAssertEqual(manifest.permissions, ["storage"])
        XCTAssertEqual(manifest.unsupportedPermissions, ["cookies", "tabs"])
        XCTAssertEqual(manifest.unsupportedFeatures, ["optional_permissions", "options_page"])
        XCTAssertEqual(manifest.siteAccess, ["<all_urls>", "https://a.example/*"])
        XCTAssertTrue(manifest.hasAction)
        XCTAssertFalse(manifest.hasActionPopup)
    }

    func testUnsupportedManifestsFailClearly() {
        func failure(_ json: String) -> MobileExtensionManifest.Failure? {
            do { _ = try MobileExtensionManifest.parse(Data(json.utf8)); return nil }
            catch { return error as? MobileExtensionManifest.Failure }
        }
        XCTAssertEqual(failure(#"{"manifest_version": 2, "name": "x"}"#), .manifestVersion(2))
        XCTAssertEqual(failure(#"{"name": "x"}"#), .manifestVersion(nil))
        XCTAssertEqual(failure(#"{"manifest_version": 3}"#), .missingName)
        XCTAssertEqual(failure("nonsense"), .unreadable)
        XCTAssertEqual(failure(#"{"manifest_version": 3, "name": "x", "permissions": ["nativeMessaging"]}"#),
                       .needsNativeApp)
    }

    func testServiceWorkerIsDeclaredAsBackgroundPageAndSaysSo() throws {
        let adapted = try XCTUnwrap(MobileExtensionManifest.runningWorkerAsPage(
            Data(TestExtensionFixture.manifest.utf8)))
        XCTAssertTrue(try MobileExtensionManifest.parse(adapted).runsWorkerAsPage)
        XCTAssertNil(MobileExtensionManifest.runningWorkerAsPage(adapted), "Only once.")
        XCTAssertNil(MobileExtensionManifest.runningWorkerAsPage(Data(
            #"{"manifest_version": 3, "name": "x", "background": {"scripts": ["a.js"]}}"#.utf8)))
    }

    func testOnlyWebPagesHaveASite() {
        XCTAssertEqual(MobileExtensionRecord.site(for: URL(string: "https://Example.com:8443/a?b")), "example.com")
        XCTAssertEqual(MobileExtensionRecord.site(for: URL(string: "http://127.0.0.1:81/")), "127.0.0.1")
        for value in ["about:blank", "file:///etc/hosts", "data:text/html,x", "ahoi://settings",
                      "webkit-extension://abc/popup.html", "https://user:pw@example.com/"] {
            XCTAssertNil(MobileExtensionRecord.site(for: URL(string: value)), value)
        }
    }
}
