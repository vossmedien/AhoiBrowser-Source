import CoreFoundation
import CryptoKit
import Foundation

/// Pure metadata recognition matching Common's browser_setting_catalog.cc.
/// Membership does not grant consent, apply an iOS preference, or authorize upload.
public enum CompanionBrowserSettingCatalog {
    public static let searchEngineSettingID = "ahoi.browser.default_search_engine"
    public static var recordIDs: Set<UUID> {
        Set(rules.keys.map { recordID(for: $0) })
    }
    private enum Rule: Sendable {
        case boolean
        case sidebarDensity
        case sidebarPosition
        case privacyGlobalMode
        case startupMode
        case autoHideDelay
        case charset
        case fontScale
        case readingColor
        case readingSpacing
        case networkPrediction
        case searchEngine
        case linkRouting
        case shortcutBindings
    }

    // Keep this positive set and its bounds equal to the C++ descriptors.
    // No generic strings, paths, URLs, dictionaries, account or permission data;
    // the two navigation dictionaries (#23) only in their exact native shape.
    private static let rules: [String: Rule] = [
        searchEngineSettingID: .searchEngine,
        "ahoi.appearance.glass_enabled": .boolean,
        "ahoi.appearance.sidebar_page_tint_enabled": .boolean,
        "ahoi.appearance.sidebar_density": .sidebarDensity,
        "ahoi.appearance.bookmark_shelf_visible": .boolean,
        "ahoi.appearance.favorites_visible": .boolean,
        "ahoi.appearance.sidebar_unread_badge_enabled": .boolean,
        "ahoi.appearance.sidebar_position": .sidebarPosition,
        "ahoi.navigation.floating_auto_hide_enabled": .boolean,
        "ahoi.navigation.floating_reveal_notch_enabled": .boolean,
        "ahoi.navigation.floating_auto_hide_delay_ms": .autoHideDelay,
        "ahoi.navigation.workspace_swipe.enabled": .boolean,
        "ahoi.navigation.workspace_swipe.reverse_direction": .boolean,
        "ahoi.navigation.cmd_scroll.enabled": .boolean,
        "ahoi.navigation.middle_click_autoscroll.enabled": .boolean,
        "ahoi.navigation.close_activates_last_used_tab": .boolean,
        "ahoi.peek.auto_from_saved_pages": .boolean,
        "ahoi.peek.shift_click": .boolean,
        "ahoi.command_bar.calculator_enabled": .boolean,
        "ahoi.command_bar.new_document_shortcuts_enabled": .boolean,
        "ahoi.command_bar.bangs_enabled": .boolean,
        "ahoi.command_bar.search_first": .boolean,
        "ahoi.privacy.global_mode": .privacyGlobalMode,
        "ahoi.privacy.clean_copied_links": .boolean,
        "ahoi.session.startup_mode": .startupMode,
        "ahoi.developer_toolkit.enabled": .boolean,
        "ahoi.developer_toolbar.show_cookie_button": .boolean,
        "ahoi.developer_toolbar.show_cache_button": .boolean,
        "ahoi.developer_toolbar.show_toolkit_button": .boolean,
        "browser.show_home_button": .boolean,
        "browser.show_forward_button": .boolean,
        "browser.pin_split_tab_button": .boolean,
        "browser.split_view_drag_and_drop_enabled": .boolean,
        "download.prompt_for_download": .boolean,
        "plugins.always_open_pdf_externally": .boolean,
        "browser.enable_spellchecking": .boolean,
        "translate.enabled": .boolean,
        "intl.charset_default": .charset,
        "settings.a11y.read_anything.font_scale": .fontScale,
        "settings.a11y.read_anything.color_info": .readingColor,
        "settings.a11y.read_anything.line_spacing": .readingSpacing,
        "settings.a11y.read_anything.letter_spacing": .readingSpacing,
        "settings.a11y.read_anything.links_enabled": .boolean,
        "settings.a11y.read_anything.images_enabled": .boolean,
        "enable_do_not_track": .boolean,
        "search.suggest_enabled": .boolean,
        "net.network_prediction_options": .networkPrediction,
        "ahoi.navigation.link_routing": .linkRouting,
        "ahoi.shortcuts.bindings": .shortcutBindings,
    ]

    /// Byte-for-byte identity from browser_settings_sync_types.cc, not UUIDv5.
    public static func recordID(for settingID: String) -> UUID {
        var bytes = Array(SHA256.hash(data: Data(("setting:" + settingID).utf8)).prefix(16))
        bytes[6] = (bytes[6] & 0x0f) | 0x40
        // Common overwrites the entire hex[16] nibble with '8'. Using the usual
        // RFC variant mask 0x3f here would produce different record identities.
        bytes[8] = (bytes[8] & 0x0f) | 0x80
        return UUID(uuid: (
            bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5],
            bytes[6], bytes[7], bytes[8], bytes[9], bytes[10], bytes[11],
            bytes[12], bytes[13], bytes[14], bytes[15]
        ))
    }

    public static func isPortable(_ record: CompanionPermittedSettingRecord) -> Bool {
        !record.isDeleted && record.id == recordID(for: record.settingID) &&
            validatesValue(settingID: record.settingID, valueJSON: record.valueJSON)
    }

    /// Value-only recognition deliberately does not enforce record identity:
    /// shape-only wire fixtures may use their existing arbitrary record UUIDs.
    public static func validatesValue(settingID: String, valueJSON: String) -> Bool {
        guard let rule = rules[settingID],
              let value = try? JSONSerialization.jsonObject(
                with: Data(valueJSON.utf8), options: [.fragmentsAllowed]
              ) else { return false }
        if value is NSNull { return true } // Explicit reset for a known ID only.
        if case .boolean = rule {
            guard let number = value as? NSNumber else { return false }
            return CFGetTypeID(number) == CFBooleanGetTypeID()
        }
        if case .charset = rule {
            guard let charset = value as? String else { return false }
            return charset == "UTF-8" || charset == "windows-1252"
        }
        if case .privacyGlobalMode = rule {
            guard let mode = value as? String else { return false }
            return mode == "strict" || mode == "chromium-compatible"
        }
        if case .startupMode = rule {
            guard let mode = value as? String else { return false }
            return mode == "ask" || mode == "continue" || mode == "empty"
        }
        if case .searchEngine = rule {
            guard let engine = value as? String else { return false }
            return MobileSearchEngine(rawValue: engine) != nil
        }
        if case .linkRouting = rule { return CompanionNavigationSettingValues.isLinkRouting(value) }
        if case .shortcutBindings = rule {
            return CompanionNavigationSettingValues.isShortcutBindings(value)
        }
        guard let number = value as? NSNumber,
              CFGetTypeID(number) != CFBooleanGetTypeID() else { return false }
        let numeric = number.doubleValue
        guard numeric.isFinite else { return false }
        let integer = Int(exactly: numeric)
        switch rule {
        case .sidebarDensity:
            return integer.map { [0, 1, 2].contains($0) } ?? false
        case .sidebarPosition:
            return integer.map { [0, 1].contains($0) } ?? false
        case .autoHideDelay:
            return integer.map { (100...10_000).contains($0) } ?? false
        case .fontScale:
            return (0.5...4.5).contains(numeric)
        case .networkPrediction:
            // 1 remains the current native registered default, mapping to Standard.
            return integer.map { [0, 1, 2, 3].contains($0) } ?? false
        case .readingColor:
            return integer.map { [0, 1, 2, 3, 4, 5, 7, 8].contains($0) } ?? false
        case .readingSpacing:
            return integer.map { [1, 2, 3].contains($0) } ?? false
        case .boolean, .charset, .privacyGlobalMode, .startupMode, .searchEngine,
             .linkRouting, .shortcutBindings:
            return false
        }
    }
}

/// Mirror of navigation_setting_values.cc (#23): the exact wire shape of link
/// routing format 1 and of the shortcut bindings. iOS never applies either value.
enum CompanionNavigationSettingValues {
    private static let maxRules = 256
    private static let maxHostBytes = 1024
    private static let maxPathBytes = 4096
    private static let maxCommands = 128
    private static let maxCommandIDBytes = 64
    private static let maxAcceleratorsPerCommand = 4
    private static let modes: Set<String> = ["normal_tab", "quick_window"]

    static func isLinkRouting(_ value: Any) -> Bool {
        guard let dict = value as? [String: Any], dict.count == 4,
              let version = integer(dict["version"]), version == 1,
              isBool(dict["enabled"]),
              let rules = dict["rules"] as? [Any], rules.count <= maxRules,
              let route = dict["default"] as? [String: Any], route.count == 2,
              let mode = route["mode"] as? String, modes.contains(mode),
              let target = route["target"] as? String,
              target == "last_active" || isLowercaseUUID(target) else { return false }
        var ids = Set<String>()
        for rule in rules {
            guard let rule = rule as? [String: Any],
                  let id = rule["id"] as? String, isLowercaseUUID(id),
                  ids.insert(id).inserted else { return false }
            let path = rule["path_prefix"]
            guard rule.count == (path == nil ? 6 : 7),
                  isBool(rule["enabled"]), isBool(rule["include_subdomains"]),
                  let host = rule["host"] as? String, isCanonicalHost(host),
                  let workspace = rule["target_workspace_id"] as? String,
                  isLowercaseUUID(workspace),
                  let mode = rule["mode"] as? String, modes.contains(mode) else { return false }
            if let path, !((path as? String).map(isCanonicalPath) ?? false) { return false }
        }
        return true
    }

    static func isShortcutBindings(_ value: Any) -> Bool {
        guard let dict = value as? [String: Any], dict.count <= maxCommands else { return false }
        for (id, accelerators) in dict {
            // An empty list is a deliberate unbind and travels as such.
            guard isCommandID(id), let list = accelerators as? [Any],
                  list.count <= maxAcceleratorsPerCommand else { return false }
            var seen = Set<String>()
            for accelerator in list {
                guard let text = accelerator as? String, isAccelerator(text),
                      seen.insert(text).inserted else { return false }
            }
        }
        return true
    }

    private static func isBool(_ value: Any?) -> Bool {
        guard let number = value as? NSNumber else { return false }
        return CFGetTypeID(number) == CFBooleanGetTypeID()
    }

    /// JSON integer literal only: base::Value keeps `1.0` a double, so C++ rejects it.
    private static func integer(_ value: Any?) -> Int? {
        guard let number = value as? NSNumber,
              CFGetTypeID(number) != CFBooleanGetTypeID(),
              !CFNumberIsFloatType(number) else { return nil }
        return number.intValue
    }

    private static func isLowercaseUUID(_ text: String) -> Bool {
        let bytes = Array(text.utf8)
        guard bytes.count == 36 else { return false }
        for (index, byte) in bytes.enumerated() {
            if [8, 13, 18, 23].contains(index) {
                guard byte == UInt8(ascii: "-") else { return false }
            } else if !isLowerHex(byte) {
                return false
            }
        }
        return true
    }

    private static func isLowerHex(_ byte: UInt8) -> Bool {
        (UInt8(ascii: "0")...UInt8(ascii: "9")).contains(byte) ||
            (UInt8(ascii: "a")...UInt8(ascii: "f")).contains(byte)
    }

    private static func isVisibleASCII(_ byte: UInt8) -> Bool { (0x21...0x7e).contains(byte) }

    private static func isCanonicalHost(_ host: String) -> Bool {
        let bytes = Array(host.utf8)
        guard !bytes.isEmpty, bytes.count <= maxHostBytes else { return false }
        if bytes.first == UInt8(ascii: "[") {
            guard bytes.count >= 4, bytes.last == UInt8(ascii: "]") else { return false }
            let inner = bytes[1..<(bytes.count - 1)]
            return inner.contains(UInt8(ascii: ":")) && inner.allSatisfy {
                isLowerHex($0) || $0 == UInt8(ascii: ":") || $0 == UInt8(ascii: ".")
            }
        }
        // Empty labels survive GURL; only the trailing dot is stripped natively.
        guard bytes.last != UInt8(ascii: ".") else { return false }
        let forbidden = Set("/\\?#@:[]".utf8)
        return bytes.allSatisfy {
            isVisibleASCII($0) && !(UInt8(ascii: "A")...UInt8(ascii: "Z")).contains($0) &&
                !forbidden.contains($0)
        }
    }

    private static func isCanonicalPath(_ path: String) -> Bool {
        let bytes = Array(path.utf8)
        guard bytes.count >= 2, bytes.count <= maxPathBytes, bytes.first == UInt8(ascii: "/"),
              bytes.last != UInt8(ascii: "/") else { return false }
        let forbidden = Set("?#\\".utf8)
        return bytes.allSatisfy { isVisibleASCII($0) && !forbidden.contains($0) }
    }

    private static func isCommandID(_ id: String) -> Bool {
        let bytes = Array(id.utf8)
        guard !bytes.isEmpty, bytes.count <= maxCommandIDBytes,
              bytes.first != UInt8(ascii: "."), bytes.last != UInt8(ascii: "."),
              id.contains("."), !id.contains("..") else { return false }
        return bytes.allSatisfy {
            (UInt8(ascii: "a")...UInt8(ascii: "z")).contains($0) ||
                (UInt8(ascii: "0")...UInt8(ascii: "9")).contains($0) ||
                $0 == UInt8(ascii: "-") || $0 == UInt8(ascii: ".")
        }
    }

    /// Modifiers in the fixed order cmd, ctrl, alt, shift, then key code 1-255.
    private static func isAccelerator(_ text: String) -> Bool {
        var rest = Substring(text)
        for modifier in ["cmd+", "ctrl+", "alt+", "shift+"] where rest.hasPrefix(modifier) {
            rest = rest.dropFirst(modifier.count)
        }
        guard !rest.isEmpty, rest.count <= 3, rest.first != "0",
              rest.allSatisfy({ ("0"..."9").contains($0) }),
              let key = Int(rest) else { return false }
        return (1...0xff).contains(key)
    }
}
