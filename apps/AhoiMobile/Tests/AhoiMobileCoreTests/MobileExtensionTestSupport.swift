import Foundation
import Network
import zlib
import XCTest
@testable import AhoiMobileCore

/// Builds ZIP bytes by hand, including the hostile ones no archiver writes.
struct TestZip {
    struct File {
        var name: String
        var data: Data
        var deflate = false
        /// Unix mode, written as a Unix-made entry.
        var mode: UInt32 = 0o100644
        var declaredSize: Int?
        var flags: UInt16 = 0
    }

    static func make(_ files: [File]) -> Data {
        var body = Data()
        var directory = Data()
        for file in files {
            let name = Data(file.name.utf8)
            let payload = file.deflate
                // Apple's `.zlib` is a raw DEFLATE stream, as ZIP stores it.
                ? (try! (file.data as NSData).compressed(using: .zlib)) as Data
                : file.data
            let checksum = file.data.withUnsafeBytes {
                UInt32(truncatingIfNeeded: crc32(0, $0.bindMemory(to: Bytef.self).baseAddress, uInt($0.count)))
            }
            let offset = UInt32(body.count)
            let size = UInt32(file.declaredSize ?? file.data.count)
            body.append(le: UInt32(0x0403_4b50))
            for value: UInt16 in [20, file.flags, file.deflate ? 8 : 0, 0, 0] { body.append(le: value) }
            for value in [checksum, UInt32(payload.count), size] { body.append(le: value) }
            body.append(le: UInt16(name.count))
            body.append(le: UInt16(0))
            body.append(name)
            body.append(payload)

            directory.append(le: UInt32(0x0201_4b50))
            for value: UInt16 in [3 << 8 | 20, 20, file.flags, file.deflate ? 8 : 0, 0, 0] {
                directory.append(le: value)
            }
            for value in [checksum, UInt32(payload.count), size] { directory.append(le: value) }
            for value: UInt16 in [UInt16(name.count), 0, 0, 0, 0] { directory.append(le: value) }
            directory.append(le: file.mode << 16)
            directory.append(le: offset)
            directory.append(name)
        }
        var result = body
        result.append(directory)
        result.append(le: UInt32(0x0605_4b50))
        for value: UInt16 in [0, 0, UInt16(files.count), UInt16(files.count)] { result.append(le: value) }
        result.append(le: UInt32(directory.count))
        result.append(le: UInt32(body.count))
        result.append(le: UInt16(0))
        return result
    }
}

private extension Data {
    mutating func append<T: FixedWidthInteger>(le value: T) {
        Swift.withUnsafeBytes(of: value.littleEndian) { append(contentsOf: $0) }
    }
}

enum TestExtensionFixture {
    static let manifest = #"""
    {"manifest_version": 3, "name": "Ahoi Test Flag", "version": "1.0",
     "permissions": ["storage", "tabs"],
     "host_permissions": ["http://127.0.0.1/*"],
     "content_scripts": [{"matches": ["http://127.0.0.1/*"], "js": ["content.js"], "run_at": "document_end"}],
     "background": {"service_worker": "background.js"},
     "action": {"default_popup": "popup.html"}}
    """#

    static var files: [String: String] {
        [
            "manifest.json": manifest,
            "content.js": "document.documentElement.dataset.ahoiTestFlag = 'on';",
            "background.js": "browser.storage.local.set({installed: true});",
            "popup.html": "<!doctype html><meta charset=utf-8><p>Flag popup</p>",
        ]
    }

    static func zip(_ replacing: [String: String] = [:]) -> Data {
        TestZip.make(files.merging(replacing) { $1 }.sorted { $0.key < $1.key }
            .map { TestZip.File(name: $0.key, data: Data($0.value.utf8), deflate: true) })
    }
}

/// One fixed HTML page on 127.0.0.1.
final class TestPageServer: @unchecked Sendable {
    private let listener: NWListener

    init() throws {
        listener = try NWListener(using: .tcp, on: .any)
    }

    func start() async throws -> URL {
        listener.newConnectionHandler = { connection in
            connection.start(queue: .global())
            connection.receive(minimumIncompleteLength: 1, maximumLength: 8_192) { _, _, _, _ in
                let body = "<!doctype html><title>Flag page</title><p>Plain page</p>"
                let response = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
                    + "Content-Length: \(body.utf8.count)\r\nConnection: close\r\n\r\n\(body)"
                connection.send(content: Data(response.utf8), completion: .contentProcessed { _ in
                    connection.cancel()
                })
            }
        }
        return await withCheckedContinuation { continuation in
            listener.stateUpdateHandler = { [listener] state in
                if case .ready = state {
                    listener.stateUpdateHandler = nil
                    continuation.resume(returning: URL(string: "http://127.0.0.1:\(listener.port!.rawValue)/")!)
                }
            }
            listener.start(queue: .global())
        }
    }

    deinit { listener.cancel() }
}
