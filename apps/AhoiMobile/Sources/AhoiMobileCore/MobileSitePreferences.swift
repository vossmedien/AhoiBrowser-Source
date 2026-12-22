import Foundation
import Observation
import WebKit

/// Device-local controls for normal browsing origins. These settings only ever
/// lower a site's capability: an unset camera or microphone setting still
/// reaches Ahoi's explicit permission prompt and is never an automatic grant.
@MainActor
@Observable
final class MobileSitePreferences {
    struct Values: Codable, Equatable {
        var zoom = 100
        var cameraBlocked = false
        var microphoneBlocked = false

        var isDefault: Bool { zoom == 100 && !cameraBlocked && !microphoneBlocked }
    }

    static let shared = MobileSitePreferences()
    static let zoomRange = 50...200
    private static let storageKey = "AhoiMobile.Device.SitePreferences.v1"

    private let defaults: UserDefaults
    private var valuesByOrigin: [String: Values]

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        guard let data = defaults.data(forKey: Self.storageKey),
              let decoded = try? JSONDecoder().decode([String: Values].self, from: data) else {
            valuesByOrigin = [:]
            return
        }
        valuesByOrigin = decoded.reduce(into: [:]) { result, entry in
            guard Self.canonicalOrigin(entry.key) == entry.key else { return }
            var value = entry.value
            value.zoom = min(Self.zoomRange.upperBound, max(Self.zoomRange.lowerBound, value.zoom))
            if !value.isDefault { result[entry.key] = value }
        }
    }

    func values(for url: URL?) -> Values {
        guard let origin = Self.origin(for: url) else { return Values() }
        return valuesByOrigin[origin] ?? Values()
    }

    func originLabel(for url: URL?) -> String? { Self.origin(for: url) }

    func setZoom(_ zoom: Int, for url: URL?) {
        mutate(for: url) { $0.zoom = min(Self.zoomRange.upperBound, max(Self.zoomRange.lowerBound, zoom)) }
    }

    func setCameraBlocked(_ blocked: Bool, for url: URL?) {
        mutate(for: url) { $0.cameraBlocked = blocked }
    }

    func setMicrophoneBlocked(_ blocked: Bool, for url: URL?) {
        mutate(for: url) { $0.microphoneBlocked = blocked }
    }

    func removeAll() {
        valuesByOrigin.removeAll()
        defaults.removeObject(forKey: Self.storageKey)
    }

    func blocks(
        permission: WebPage.DeviceSensorAuthorization.Permission,
        origin: WKSecurityOrigin,
        isPrivate: Bool
    ) -> Bool {
        guard !isPrivate, let key = Self.origin(for: origin), let values = valuesByOrigin[key] else {
            return false
        }
        switch permission {
        case .mediaCapture(.camera): return values.cameraBlocked
        case .mediaCapture(.microphone): return values.microphoneBlocked
        case .mediaCapture(.cameraAndMicrophone): return values.cameraBlocked || values.microphoneBlocked
        default: return false
        }
    }

    private func mutate(for url: URL?, _ update: (inout Values) -> Void) {
        guard let key = Self.origin(for: url) else { return }
        var values = valuesByOrigin[key] ?? Values()
        update(&values)
        if values.isDefault { valuesByOrigin.removeValue(forKey: key) }
        else { valuesByOrigin[key] = values }
        persist()
    }

    private func persist() {
        guard !valuesByOrigin.isEmpty else {
            defaults.removeObject(forKey: Self.storageKey)
            return
        }
        guard let data = try? JSONEncoder().encode(valuesByOrigin) else { return }
        defaults.set(data, forKey: Self.storageKey)
    }

    private static func origin(for url: URL?) -> String? {
        guard let safeURL = url, safeURL.user == nil, safeURL.password == nil else { return nil }
        return canonicalOrigin(safeURL.absoluteString)
    }

    private static func origin(for origin: WKSecurityOrigin) -> String? {
        let scheme = origin.protocol.lowercased()
        guard ["http", "https"].contains(scheme), !origin.host.isEmpty else { return nil }
        let port = origin.port > 0 ? ":\(origin.port)" : ""
        return canonicalOrigin("\(scheme)://\(origin.host)\(port)")
    }

    private static func canonicalOrigin(_ raw: String) -> String? {
        guard var components = URLComponents(string: raw),
              let scheme = components.scheme?.lowercased(), ["http", "https"].contains(scheme),
              let host = components.host?.lowercased(), !host.isEmpty,
              components.user == nil, components.password == nil else { return nil }
        components.scheme = scheme
        components.host = host
        components.path = ""
        components.query = nil
        components.fragment = nil
        if components.port == (scheme == "https" ? 443 : 80) { components.port = nil }
        return components.string
    }
}
