import Foundation
import zlib

/// ADR 0012 section 4, v1: reading a user-selected extension package (an
/// unpacked folder or a `.zip`) into a private staging folder. Everything a
/// package says about itself is untrusted: paths, sizes and types are checked
/// before a byte is written.
enum MobileExtensionPackageError: Error, Equatable {
    case unreadable
    case notAPackage
    case unsafePath(String)
    case symbolicLink(String)
    case tooLarge
    case tooManyFiles
    case unsupportedArchive
    case corrupted
    case missingManifest
}

struct MobileExtensionPackageLimits: Equatable, Sendable {
    var maximumFiles = 2_000
    var maximumFileBytes = 20 * 1_024 * 1_024
    var maximumTotalBytes = 50 * 1_024 * 1_024
    var maximumArchiveBytes = 50 * 1_024 * 1_024

    static let standard = MobileExtensionPackageLimits()
}

enum MobileExtensionPackage {
    static let manifestName = "manifest.json"

    /// Unpacks `source` into the new folder `staging` and returns the folder
    /// that holds `manifest.json`. On any failure `staging` is removed.
    static func stage(
        _ source: URL,
        into staging: URL,
        limits: MobileExtensionPackageLimits = .standard
    ) throws -> URL {
        let files = FileManager.default
        let values: URLResourceValues
        do {
            values = try source.resourceValues(
                forKeys: [.isDirectoryKey, .isSymbolicLinkKey, .fileSizeKey])
        } catch {
            throw MobileExtensionPackageError.unreadable
        }
        guard values.isSymbolicLink != true else {
            throw MobileExtensionPackageError.symbolicLink(source.lastPathComponent)
        }
        try files.createDirectory(at: staging, withIntermediateDirectories: true)
        do {
            if values.isDirectory == true {
                try copyFolder(source, into: staging, limits: limits)
            } else {
                guard (values.fileSize ?? 0) <= limits.maximumArchiveBytes else {
                    throw MobileExtensionPackageError.tooLarge
                }
                guard let data = try? Data(contentsOf: source, options: .mappedIfSafe) else {
                    throw MobileExtensionPackageError.unreadable
                }
                try MobileExtensionZip.extract(data, into: staging, limits: limits)
            }
            return try manifestRoot(in: staging)
        } catch {
            try? files.removeItem(at: staging)
            throw error
        }
    }

    /// A relative path that stays inside its root, or a thrown error.
    static func safeComponents(of path: String) throws -> [String] {
        let trimmed = path.hasSuffix("/") ? String(path.dropLast()) : path
        let parts = trimmed.split(separator: "/", omittingEmptySubsequences: false).map(String.init)
        guard !trimmed.isEmpty, trimmed.utf8.count <= 1_024, parts.count <= 32,
              !path.contains("\\"), !path.contains("\0"),
              parts.allSatisfy({ !$0.isEmpty && $0 != "." && $0 != ".." && $0.utf8.count <= 255 })
        else { throw MobileExtensionPackageError.unsafePath(path) }
        return parts
    }

    /// Archive housekeeping written by macOS, never part of an extension.
    static func isIgnored(_ components: [String]) -> Bool {
        components.first == "__MACOSX" || components.last == ".DS_Store"
    }

    private static func copyFolder(
        _ source: URL,
        into staging: URL,
        limits: MobileExtensionPackageLimits
    ) throws {
        let files = FileManager.default
        var count = 0
        var total = 0
        // A manual walk: every entry is inspected before it is entered.
        var pending: [(URL, [String])] = [(source, [])]
        while let (folder, prefix) = pending.popLast() {
            let entries: [URL]
            do {
                entries = try files.contentsOfDirectory(
                    at: folder,
                    includingPropertiesForKeys: [.isDirectoryKey, .isSymbolicLinkKey, .isRegularFileKey])
            } catch {
                throw MobileExtensionPackageError.unreadable
            }
            for entry in entries {
                let components = prefix + [entry.lastPathComponent]
                if isIgnored(components) { continue }
                let path = components.joined(separator: "/")
                _ = try safeComponents(of: path)
                let values = try entry.resourceValues(
                    forKeys: [.isDirectoryKey, .isSymbolicLinkKey, .isRegularFileKey])
                if values.isSymbolicLink == true {
                    throw MobileExtensionPackageError.symbolicLink(path)
                }
                count += 1
                guard count <= limits.maximumFiles else {
                    throw MobileExtensionPackageError.tooManyFiles
                }
                let target = staging.appending(path: path)
                if values.isDirectory == true {
                    try files.createDirectory(at: target, withIntermediateDirectories: true)
                    pending.append((entry, components))
                } else if values.isRegularFile == true {
                    let data = try boundedContents(of: entry, limit: limits.maximumFileBytes)
                    total += data.count
                    guard total <= limits.maximumTotalBytes else {
                        throw MobileExtensionPackageError.tooLarge
                    }
                    try data.write(to: target, options: .withoutOverwriting)
                } else {
                    throw MobileExtensionPackageError.unsafePath(path)
                }
            }
        }
    }

    private static func boundedContents(of url: URL, limit: Int) throws -> Data {
        guard let handle = try? FileHandle(forReadingFrom: url) else {
            throw MobileExtensionPackageError.unreadable
        }
        defer { try? handle.close() }
        var data = Data()
        while let chunk = try handle.read(upToCount: 1 << 20), !chunk.isEmpty {
            data.append(chunk)
            guard data.count <= limit else { throw MobileExtensionPackageError.tooLarge }
        }
        return data
    }

    /// The staging folder itself, or its single subfolder: zipping a folder in
    /// Finder or Files wraps everything in one directory.
    private static func manifestRoot(in staging: URL) throws -> URL {
        let files = FileManager.default
        if files.fileExists(atPath: staging.appending(path: manifestName).path) { return staging }
        let entries = (try? files.contentsOfDirectory(at: staging, includingPropertiesForKeys: nil)) ?? []
        if entries.count == 1, let only = entries.first,
           files.fileExists(atPath: only.appending(path: manifestName).path) {
            return only
        }
        throw MobileExtensionPackageError.missingManifest
    }
}

/// A deliberately small ZIP reader: stored and deflated entries, no
/// encryption, no ZIP64, no links.
enum MobileExtensionZip {
    private struct Entry {
        let components: [String]
        let isDirectory: Bool
        let method: UInt16
        let crc: UInt32
        let compressedSize: Int
        let size: Int
        let localHeader: Int
    }

    static func extract(
        _ archive: Data,
        into root: URL,
        limits: MobileExtensionPackageLimits
    ) throws {
        let bytes = [UInt8](archive)
        let entries = try centralDirectory(bytes, limits: limits)
        let files = FileManager.default
        for entry in entries {
            let path = entry.components.joined(separator: "/")
            let target = root.appending(path: path)
            if entry.isDirectory {
                try files.createDirectory(at: target, withIntermediateDirectories: true)
                continue
            }
            let contents = try contents(of: entry, in: bytes)
            try files.createDirectory(at: target.deletingLastPathComponent(),
                                      withIntermediateDirectories: true)
            do {
                try contents.write(to: target, options: .withoutOverwriting)
            } catch {
                throw MobileExtensionPackageError.corrupted
            }
        }
    }

    private static func centralDirectory(
        _ bytes: [UInt8],
        limits: MobileExtensionPackageLimits
    ) throws -> [Entry] {
        // End of central directory: 22 bytes plus a comment of at most 64 KiB.
        guard bytes.count >= 22 else { throw MobileExtensionPackageError.notAPackage }
        var end = bytes.count - 22
        let lowest = max(0, bytes.count - 22 - 65_535)
        while end >= lowest, u32(bytes, end) != 0x0605_4b50 { end -= 1 }
        guard end >= lowest else { throw MobileExtensionPackageError.notAPackage }
        let count = Int(u16(bytes, end + 10))
        var offset = Int(u32(bytes, end + 16))
        guard count != 0xFFFF, offset != 0xFFFF_FFFF, u16(bytes, end + 4) == 0 else {
            throw MobileExtensionPackageError.unsupportedArchive
        }
        guard count <= limits.maximumFiles else { throw MobileExtensionPackageError.tooManyFiles }

        var entries: [Entry] = []
        var seen: Set<String> = []
        var total = 0
        for _ in 0..<count {
            guard offset + 46 <= bytes.count, u32(bytes, offset) == 0x0201_4b50 else {
                throw MobileExtensionPackageError.corrupted
            }
            let base = offset
            let madeBy = u16(bytes, offset + 4) >> 8
            let flags = u16(bytes, offset + 8)
            let method = u16(bytes, offset + 10)
            let compressed = Int(u32(bytes, offset + 20))
            let size = Int(u32(bytes, offset + 24))
            let nameLength = Int(u16(bytes, offset + 28))
            let skip = Int(u16(bytes, offset + 30)) + Int(u16(bytes, offset + 32))
            let attributes = u32(bytes, offset + 38)
            let localHeader = Int(u32(bytes, offset + 42))
            guard offset + 46 + nameLength <= bytes.count,
                  let name = String(bytes: bytes[(offset + 46)..<(offset + 46 + nameLength)],
                                    encoding: .utf8)
            else { throw MobileExtensionPackageError.corrupted }
            offset += 46 + nameLength + skip

            guard flags & 0x1 == 0, method == 0 || method == 8 else {
                throw MobileExtensionPackageError.unsupportedArchive
            }
            // Unix mode in the upper half: only plain files and folders.
            let kind = (attributes >> 16) & 0o170000
            if madeBy == 3 || madeBy == 19 {
                if kind == 0o120000 { throw MobileExtensionPackageError.symbolicLink(name) }
                guard kind == 0 || kind == 0o100000 || kind == 0o040000 else {
                    throw MobileExtensionPackageError.unsafePath(name)
                }
            }
            let components = try MobileExtensionPackage.safeComponents(of: name)
            if MobileExtensionPackage.isIgnored(components) { continue }
            guard seen.insert(components.joined(separator: "/").lowercased()).inserted else {
                throw MobileExtensionPackageError.unsafePath(name)
            }
            guard size <= limits.maximumFileBytes else { throw MobileExtensionPackageError.tooLarge }
            total += size
            guard total <= limits.maximumTotalBytes else { throw MobileExtensionPackageError.tooLarge }
            entries.append(Entry(
                components: components, isDirectory: name.hasSuffix("/"), method: method,
                crc: u32(bytes, base + 16),
                compressedSize: compressed, size: size, localHeader: localHeader))
        }
        return entries
    }

    private static func contents(of entry: Entry, in bytes: [UInt8]) throws -> Data {
        let header = entry.localHeader
        guard header + 30 <= bytes.count, u32(bytes, header) == 0x0403_4b50 else {
            throw MobileExtensionPackageError.corrupted
        }
        let start = header + 30 + Int(u16(bytes, header + 26)) + Int(u16(bytes, header + 28))
        guard start + entry.compressedSize <= bytes.count else {
            throw MobileExtensionPackageError.corrupted
        }
        let payload = Array(bytes[start..<(start + entry.compressedSize)])
        let output: [UInt8]
        if entry.method == 0 {
            guard payload.count == entry.size else { throw MobileExtensionPackageError.corrupted }
            output = payload
        } else {
            output = try inflateRaw(payload, expected: entry.size)
        }
        let checksum = output.withUnsafeBufferPointer {
            UInt32(truncatingIfNeeded: crc32(0, $0.baseAddress, uInt($0.count)))
        }
        guard checksum == entry.crc else { throw MobileExtensionPackageError.corrupted }
        return Data(output)
    }

    /// Inflates at most `expected` bytes: a declared size is a hard ceiling,
    /// so a bomb cannot grow past what the limits already admitted.
    private static func inflateRaw(_ input: [UInt8], expected: Int) throws -> [UInt8] {
        var stream = z_stream()
        guard inflateInit2_(&stream, -MAX_WBITS, ZLIB_VERSION,
                            Int32(MemoryLayout<z_stream>.size)) == Z_OK else {
            throw MobileExtensionPackageError.corrupted
        }
        defer { inflateEnd(&stream) }
        var output = [UInt8](repeating: 0, count: expected + 1)
        var input = input
        let status = input.withUnsafeMutableBufferPointer { source in
            output.withUnsafeMutableBufferPointer { destination in
                stream.next_in = source.baseAddress
                stream.avail_in = uInt(source.count)
                stream.next_out = destination.baseAddress
                stream.avail_out = uInt(destination.count)
                return inflate(&stream, Z_FINISH)
            }
        }
        guard status == Z_STREAM_END, Int(stream.total_out) == expected else {
            throw MobileExtensionPackageError.corrupted
        }
        output.removeLast()
        return output
    }

    private static func u16(_ bytes: [UInt8], _ offset: Int) -> UInt16 {
        UInt16(bytes[offset]) | UInt16(bytes[offset + 1]) << 8
    }

    private static func u32(_ bytes: [UInt8], _ offset: Int) -> UInt32 {
        UInt32(u16(bytes, offset)) | UInt32(u16(bytes, offset + 2)) << 16
    }
}
