import Foundation

/// What Ahoi mobile can offer an extension, decided from its manifest before
/// installation. Nothing is dropped silently: whatever is not offered is
/// listed for the user.
struct MobileExtensionManifest: Equatable, Sendable {
    enum Failure: Error, Equatable {
        case unreadable
        case manifestVersion(Int?)
        case missingName
        case needsNativeApp
    }

    /// API permissions that work with a `WKWebExtensionController` and no
    /// tab adapter. Only these are ever granted.
    static let supportedPermissions: Set<String> = [
        "alarms", "declarativeNetRequest", "declarativeNetRequestFeedback",
        "declarativeNetRequestWithHostAccess", "storage", "unlimitedStorage",
    ]

    /// Manifest sections that have no counterpart in Ahoi mobile.
    private static let unsupportedKeys: [String] = [
        "chrome_settings_overrides", "chrome_url_overrides", "commands", "devtools_page",
        "omnibox", "options_page", "options_ui", "sidebar_action", "side_panel",
        "theme",
    ]

    let permissions: [String]
    let unsupportedPermissions: [String]
    let unsupportedFeatures: [String]
    /// Host patterns of content scripts and `host_permissions`.
    let siteAccess: [String]
    let hasActionPopup: Bool
    let hasAction: Bool
    /// Ahoi's copy runs the extension's service worker as a background page.
    let runsWorkerAsPage: Bool

    private static let adaptedKey = "ahoi_background_page"

    var blocksRequestsEverywhere: Bool { permissions.contains("declarativeNetRequest") }

    static func parse(_ data: Data) throws -> MobileExtensionManifest {
        guard data.count <= 1_024 * 1_024,
              // Chrome accepts comments and trailing commas in manifests.
              let object = try? JSONSerialization.jsonObject(with: data, options: [.json5Allowed]),
              let manifest = object as? [String: Any]
        else { throw Failure.unreadable }
        let version = (manifest["manifest_version"] as? NSNumber)?.intValue
        guard version == 3 else { throw Failure.manifestVersion(version) }
        guard let name = manifest["name"] as? String, !name.isEmpty else { throw Failure.missingName }

        let declared = (manifest["permissions"] as? [Any] ?? []).compactMap { $0 as? String }
        guard !declared.contains("nativeMessaging") else { throw Failure.needsNativeApp }
        var hosts = (manifest["host_permissions"] as? [Any] ?? []).compactMap { $0 as? String }
        hosts += declared.filter(isHostPattern)
        for script in manifest["content_scripts"] as? [[String: Any]] ?? [] {
            hosts += (script["matches"] as? [Any] ?? []).compactMap { $0 as? String }
        }
        let api = Set(declared.filter { !isHostPattern($0) })
        let action = manifest["action"] as? [String: Any]

        var features = unsupportedKeys.filter { manifest[$0] != nil }
        if manifest["optional_permissions"] != nil || manifest["optional_host_permissions"] != nil {
            features.append("optional_permissions")
        }
        return MobileExtensionManifest(
            permissions: api.intersection(supportedPermissions).sorted(),
            unsupportedPermissions: api.subtracting(supportedPermissions).sorted(),
            unsupportedFeatures: features.sorted(),
            siteAccess: Set(hosts).sorted(),
            hasActionPopup: action?["default_popup"] is String,
            hasAction: action != nil,
            runsWorkerAsPage: manifest[adaptedKey] as? Bool == true
        )
    }

    /// WebKit on iOS 27 fails to start an MV3 `service_worker` background
    /// (even an empty one), while the same file starts as a background page.
    /// Returns the manifest with that declaration added, or `nil` when the
    /// extension has nothing to adapt. The review sheet tells the user.
    static func runningWorkerAsPage(_ data: Data) -> Data? {
        guard var manifest = (try? JSONSerialization.jsonObject(with: data, options: [.json5Allowed]))
                as? [String: Any],
              var background = manifest["background"] as? [String: Any],
              let worker = background["service_worker"] as? String,
              (background["scripts"] as? [Any])?.isEmpty != false,
              background["page"] == nil
        else { return nil }
        background["scripts"] = [worker]
        background["persistent"] = false
        background["preferred_environment"] = ["document", "service_worker"]
        manifest["background"] = background
        manifest[adaptedKey] = true
        return try? JSONSerialization.data(withJSONObject: manifest, options: [.prettyPrinted, .sortedKeys])
    }

    private static func isHostPattern(_ value: String) -> Bool {
        value == "<all_urls>" || value.contains("://")
    }
}
