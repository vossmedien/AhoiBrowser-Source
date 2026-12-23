import Foundation

/// One installed extension as this device remembers it. Extensions are never
/// synchronized.
struct MobileExtensionRecord: Codable, Identifiable, Equatable, Sendable {
    let id: UUID
    var name: String
    var version: String
    var summary: String
    var isEnabled: Bool
    /// Off until the user switches it on for this extension.
    var allowsPrivate: Bool
    var allowedSites: Set<String>
    var deniedSites: Set<String>
}

enum MobileExtensionSiteDecision: Equatable, Sendable {
    case undecided, allowed, denied
}

extension MobileExtensionRecord {
    func decision(for site: String) -> MobileExtensionSiteDecision {
        if deniedSites.contains(site) { return .denied }
        return allowedSites.contains(site) ? .allowed : .undecided
    }

    mutating func set(_ decision: MobileExtensionSiteDecision, for site: String) {
        allowedSites.remove(site)
        deniedSites.remove(site)
        if decision == .allowed { allowedSites.insert(site) }
        if decision == .denied { deniedSites.insert(site) }
    }

    /// The unit of a site permission: the exact host of an `http(s)` page,
    /// for both schemes and every port and path. Everything else (Ahoi's own
    /// surfaces, files, data and extension pages) has no site and can never
    /// be granted.
    static func site(for url: URL?) -> String? {
        guard let url, let scheme = url.scheme?.lowercased(), scheme == "http" || scheme == "https",
              let host = url.host(percentEncoded: true)?.lowercased(), !host.isEmpty,
              !host.contains("*"), url.user == nil, url.password == nil
        else { return nil }
        return host
    }
}

/// The registry and the unpacked files below one private folder.
@MainActor
final class MobileExtensionStore {
    private struct Registry: Codable {
        var version = 1
        var extensions: [MobileExtensionRecord]
    }

    let root: URL
    private(set) var records: [MobileExtensionRecord] = []
    /// A registry this build cannot read is never overwritten.
    private(set) var isReadOnly = false
    private let files = FileManager.default

    init(root: URL) {
        self.root = root
    }

    private var registryURL: URL { root.appending(path: "registry.json") }
    private var stagingRoot: URL { root.appending(path: "Staging", directoryHint: .isDirectory) }

    func folder(for id: UUID) -> URL {
        root.appending(path: "Installed/\(id.uuidString)", directoryHint: .isDirectory)
    }

    func load() {
        // Staging left by an interrupted installation is never reused.
        try? files.removeItem(at: stagingRoot)
        guard files.fileExists(atPath: registryURL.path) else { return }
        guard let data = try? Data(contentsOf: registryURL),
              let registry = try? JSONDecoder().decode(Registry.self, from: data),
              registry.version == 1
        else { isReadOnly = true; return }
        records = registry.extensions
    }

    func newStagingFolder() -> URL {
        stagingRoot.appending(path: UUID().uuidString, directoryHint: .isDirectory)
    }

    func record(_ id: UUID) -> MobileExtensionRecord? {
        records.first { $0.id == id }
    }

    /// Moves a staged package into place and registers it.
    func install(_ record: MobileExtensionRecord, from packageRoot: URL) throws {
        guard !isReadOnly else { throw CocoaError(.fileWriteNoPermission) }
        let target = folder(for: record.id)
        try files.createDirectory(at: target.deletingLastPathComponent(),
                                  withIntermediateDirectories: true)
        try files.moveItem(at: packageRoot, to: target)
        do {
            try save(records + [record])
        } catch {
            try? files.removeItem(at: target)
            throw error
        }
    }

    func update(_ record: MobileExtensionRecord) throws {
        guard let index = records.firstIndex(where: { $0.id == record.id }) else { return }
        var next = records
        next[index] = record
        try save(next)
    }

    func remove(_ id: UUID) throws {
        try save(records.filter { $0.id != id })
        let target = folder(for: id)
        if files.fileExists(atPath: target.path) { try files.removeItem(at: target) }
    }

    private func save(_ next: [MobileExtensionRecord]) throws {
        guard !isReadOnly else { throw CocoaError(.fileWriteNoPermission) }
        try files.createDirectory(at: root, withIntermediateDirectories: true)
        let data = try JSONEncoder().encode(Registry(extensions: next))
        try data.write(to: registryURL, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
        records = next
    }
}
