import Foundation

/// One link handed over by the share extension (#76).
public struct AhoiShareInboxEntry: Codable, Equatable, Sendable {
    public static let currentVersion = 1

    public let version: Int
    public let id: UUID
    public let url: URL
    public let createdAt: Date

    public init(id: UUID = UUID(), url: URL, createdAt: Date) {
        self.version = Self.currentVersion
        self.id = id
        self.url = url
        self.createdAt = createdAt
    }
}

/// The local hand-over buffer in the App Group container. The share extension
/// only appends; the app drains it and opens each link itself. One file per
/// entry, written atomically, so extension and app never need a shared lock:
/// the app sees a complete entry or none.
public struct AhoiShareInbox: Sendable {
    public static let maximumPendingEntries = 20
    public static let maximumEntryBytes = 12 * 1024
    /// Entries older than this were never picked up and are dropped unopened.
    public static let lifetime: TimeInterval = 7 * 24 * 60 * 60
    static let directoryName = "ShareInbox"

    public enum Failure: Error, Equatable, Sendable {
        case unsupportedURL
        case full
        case writeFailed
    }

    private let containerURL: URL

    public init(containerURL: URL) {
        self.containerURL = containerURL
    }

    var directoryURL: URL {
        containerURL.appendingPathComponent(Self.directoryName, isDirectory: true)
    }

    @discardableResult
    public func enqueue(_ url: URL, now: Date = Date()) throws -> AhoiShareInboxEntry {
        guard let safeURL = AhoiSystemAppGroup.acceptableWebURL(url) else {
            throw Failure.unsupportedURL
        }
        let directory: URL
        do {
            directory = try AhoiSystemAppGroup.directory(Self.directoryName, in: containerURL)
        } catch {
            throw Failure.writeFailed
        }
        // Links nobody opened within the lifetime no longer block new ones.
        let pending = entryFiles(in: directory).filter { _, file in
            guard let entry = Self.decode(file),
                  now.timeIntervalSince(entry.createdAt) <= Self.lifetime else {
                try? FileManager.default.removeItem(at: file)
                return false
            }
            return true
        }
        guard pending.count < Self.maximumPendingEntries else {
            throw Failure.full
        }
        let entry = AhoiShareInboxEntry(url: safeURL, createdAt: now)
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .millisecondsSince1970
        encoder.outputFormatting = [.withoutEscapingSlashes]
        guard let data = try? encoder.encode(entry), data.count <= Self.maximumEntryBytes else {
            throw Failure.writeFailed
        }
        do {
            try data.write(
                to: directory.appendingPathComponent(Self.fileName(for: entry.id)),
                options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication]
            )
        } catch {
            throw Failure.writeFailed
        }
        return entry
    }

    /// Reads and removes every pending entry, oldest first. Damaged, foreign,
    /// expired or future-dated files are removed without being acted on.
    public func drain(now: Date = Date()) -> [AhoiShareInboxEntry] {
        let files = entryFiles(in: directoryURL)
        guard !files.isEmpty else { return [] }
        var entries: [AhoiShareInboxEntry] = []
        for (id, file) in files {
            defer { try? FileManager.default.removeItem(at: file) }
            guard let entry = Self.decode(file),
                  entry.version == AhoiShareInboxEntry.currentVersion, entry.id == id,
                  AhoiSystemAppGroup.acceptableWebURL(entry.url) != nil,
                  entry.createdAt <= now.addingTimeInterval(5 * 60),
                  now.timeIntervalSince(entry.createdAt) <= Self.lifetime else { continue }
            entries.append(entry)
        }
        return Array(entries.sorted { $0.createdAt < $1.createdAt }
            .prefix(Self.maximumPendingEntries))
    }

    private static func decode(_ file: URL) -> AhoiShareInboxEntry? {
        guard let data = AhoiSystemAppGroup.boundedRead(file, maximumBytes: maximumEntryBytes) else {
            return nil
        }
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .millisecondsSince1970
        return try? decoder.decode(AhoiShareInboxEntry.self, from: data)
    }

    static func fileName(for id: UUID) -> String {
        id.uuidString.lowercased() + ".json"
    }

    /// Only `<lowercase uuid>.json`; the temporary files of an atomic write in
    /// progress and anything else in the folder are ignored.
    private func entryFiles(in directory: URL) -> [(UUID, URL)] {
        guard let names = try? FileManager.default.contentsOfDirectory(atPath: directory.path) else {
            return []
        }
        return names.compactMap { name in
            guard name.hasSuffix(".json"),
                  let id = UUID(uuidString: String(name.dropLast(5))),
                  Self.fileName(for: id) == name else { return nil }
            return (id, directory.appendingPathComponent(name))
        }
    }
}
