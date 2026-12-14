import Combine
import CryptoKit
import Foundation
import WebKit

/// Adds one immutable, bundled WebKit rule list to page controllers. It never
/// downloads lists, records page requests or creates a site-specific rule list.
@MainActor
final class MobileContentBlocker: ObservableObject {
    enum Status: Equatable {
        case preparing
        case active
        case unavailable
    }

    static let resourceName = "AhoiContentBlocker"
    static let resourceExtension = "json"
    private static let normalExceptionsKey = "AhoiMobile.Device.ContentBlockerExceptions"
    private static let maximumExceptions = 64

    @Published private(set) var status: Status = .preparing
    @Published private(set) var revision: UInt64 = 0

    private let defaults: UserDefaults
    private var normalExceptions: Set<String>
    private var privateExceptions: Set<String> = []
    private var ruleList: WKContentRuleList?
    private let protectedControllers = NSHashTable<WKUserContentController>.weakObjects()
    private var preparationTask: Task<Void, Never>?

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        normalExceptions = Self.readNormalExceptions(from: defaults)
    }

    func prepare() async {
        if case .active = status { return }
        if let preparationTask {
            await preparationTask.value
            return
        }
        let task = Task { @MainActor [weak self] in
            guard let self else { return }
            defer { self.preparationTask = nil }
            guard let source = self.loadSource(),
                  let list = await self.cachedOrCompiledRuleList(source: source) else {
                self.status = .unavailable
                return
            }
            self.ruleList = list
            self.status = .active
            self.revision &+= 1
        }
        preparationTask = task
        await task.value
    }

    func configure(
        _ controller: WKUserContentController,
        host: String?,
        mode: MobileBrowsingMode
    ) {
        guard case .active = status, let ruleList else { return }
        let shouldBlock = isBlocking(host: host, mode: mode)
        guard protectedControllers.contains(controller) != shouldBlock else { return }
        if shouldBlock {
            controller.add(ruleList)
            protectedControllers.add(controller)
        } else {
            controller.remove(ruleList)
            protectedControllers.remove(controller)
        }
    }

    func isBlocking(host: String?, mode: MobileBrowsingMode) -> Bool {
        guard let host = Self.canonicalHost(host) else { return true }
        return !(mode == .privateBrowsing ? privateExceptions : normalExceptions).contains(host)
    }

    func setBlocking(_ isBlocking: Bool, for host: String, mode: MobileBrowsingMode) -> Bool {
        guard case .active = status, let host = Self.canonicalHost(host) else { return false }
        let current = mode == .privateBrowsing ? privateExceptions : normalExceptions
        guard let candidate = Self.updatedExceptions(current, host: host, blocking: isBlocking)
        else { return false }
        guard candidate != current else { return true }
        if mode == .privateBrowsing {
            privateExceptions = candidate
        } else {
            normalExceptions = candidate
            defaults.set(Array(candidate).sorted(), forKey: Self.normalExceptionsKey)
        }
        revision &+= 1
        return true
    }

    static func updatedExceptions(_ current: Set<String>, host: String, blocking: Bool) -> Set<String>? {
        var candidate = current
        if blocking {
            candidate.remove(host)
        } else {
            candidate.insert(host)
        }
        return candidate.count <= maximumExceptions ? candidate : nil
    }

    /// Exceptions of the normal tabs, for the settings. Private ones stay unlisted.
    var normalExceptionHosts: [String] { normalExceptions.sorted() }

    func endPrivateSession() {
        privateExceptions.removeAll()
        revision &+= 1
    }

    static func canApplyChange(
        host: String, committed: String?, loading: Bool, enabling: Bool
    ) -> Bool {
        host == canonicalHost(committed) && (enabling || !loading)
    }

    static func provisionalExceptionHost(committed: String?, destination: String?) -> String? {
        guard let host = canonicalHost(committed), host == canonicalHost(destination) else { return nil }
        return host
    }

    static func canonicalHost(_ host: String?) -> String? {
        guard let host = host?.lowercased(),
              !host.isEmpty,
              host.utf8.count <= 253,
              host.unicodeScalars.allSatisfy({ !CharacterSet.controlCharacters.contains($0) }) else {
            return nil
        }
        return host
    }

    private func loadSource() -> String? {
        guard let url = Self.resourceBundle.url(
            forResource: Self.resourceName,
            withExtension: Self.resourceExtension
        ), let source = try? String(contentsOf: url, encoding: .utf8),
              !source.isEmpty else { return nil }
        return source
    }

    private func cachedOrCompiledRuleList(source: String) async -> WKContentRuleList? {
        let digest = SHA256.hash(data: Data(source.utf8)).map { String(format: "%02x", $0) }.joined()
        let identifier = "ahoi-content-blocker-\(digest.prefix(24))"
        guard let store = WKContentRuleListStore.default() else { return nil }
        if let cached = try? await store.contentRuleList(forIdentifier: identifier) {
            return cached
        }
        return try? await store.compileContentRuleList(
            forIdentifier: identifier,
            encodedContentRuleList: source
        )
    }

    private static func readNormalExceptions(from defaults: UserDefaults) -> Set<String> {
        Set((defaults.array(forKey: normalExceptionsKey) as? [String] ?? [])
            .compactMap(canonicalHost)
            .prefix(maximumExceptions))
    }

    private final class BundleMarker {}
    private static var resourceBundle: Bundle { Bundle(for: BundleMarker.self) }
}
