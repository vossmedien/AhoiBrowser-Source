import Foundation

/// User-language texts for everything an extension can be refused for.
enum MobileExtensionMessages {
    static func describe(_ error: any Error) -> String {
        if let error = error as? MobileExtensionPackageError { return describe(error) }
        if let error = error as? MobileExtensionManifest.Failure { return describe(error) }
        return CompanionL10n.format(
            "extensions.error.webkit", fallback: "WebKit cannot use this extension: %@",
            error.localizedDescription)
    }

    static func describe(_ error: MobileExtensionPackageError) -> String {
        switch error {
        case .unreadable:
            CompanionL10n.string("extensions.error.unreadable", fallback: "The file or folder can't be read.")
        case .notAPackage:
            CompanionL10n.string("extensions.error.not_zip", fallback: "Choose an unpacked folder or a .zip file.")
        case .unsafePath(let path):
            CompanionL10n.format(
                "extensions.error.path", fallback: "The package contains an unsafe path: %@", path)
        case .symbolicLink(let path):
            CompanionL10n.format(
                "extensions.error.link", fallback: "The package contains a link, which is not allowed: %@", path)
        case .tooLarge:
            CompanionL10n.string("extensions.error.too_large", fallback: "The package is too large (limit 50 MB).")
        case .tooManyFiles:
            CompanionL10n.string(
                "extensions.error.too_many", fallback: "The package contains too many files (limit 2,000).")
        case .unsupportedArchive:
            CompanionL10n.string(
                "extensions.error.archive",
                fallback: "This .zip file uses encryption or a format Ahoi can't unpack.")
        case .corrupted:
            CompanionL10n.string("extensions.error.corrupted", fallback: "The .zip file is damaged.")
        case .missingManifest:
            CompanionL10n.string(
                "extensions.error.no_manifest", fallback: "No manifest.json found. This is not an extension.")
        }
    }

    static func describe(_ error: MobileExtensionManifest.Failure) -> String {
        switch error {
        case .unreadable:
            CompanionL10n.string("extensions.error.manifest", fallback: "manifest.json can't be read.")
        case .manifestVersion(let version):
            CompanionL10n.format(
                "extensions.error.manifest_version",
                fallback: "Ahoi on iPhone and iPad supports Manifest V3 extensions only. This one uses version %@.",
                version.map(String.init) ?? "?")
        case .missingName:
            CompanionL10n.string("extensions.error.no_name", fallback: "manifest.json has no name.")
        case .needsNativeApp:
            CompanionL10n.string(
                "extensions.error.native",
                fallback: "This extension needs a companion app (nativeMessaging), which Ahoi doesn't support.")
        }
    }

    /// What an API permission lets the extension do.
    static func permission(_ name: String) -> String {
        switch name {
        case "storage", "unlimitedStorage":
            CompanionL10n.string("extensions.permission.storage", fallback: "Store its own settings on this device")
        case "declarativeNetRequest":
            CompanionL10n.string(
                "extensions.permission.dnr",
                fallback: "Block requests on all websites, also where you don't allow access")
        case "declarativeNetRequestWithHostAccess":
            CompanionL10n.string(
                "extensions.permission.dnr_host", fallback: "Block requests on websites you allow")
        case "declarativeNetRequestFeedback":
            CompanionL10n.string("extensions.permission.dnr_feedback", fallback: "See which requests it blocked")
        case "alarms":
            CompanionL10n.string("extensions.permission.alarms", fallback: "Run timed tasks")
        default:
            name
        }
    }

    static func sites(_ patterns: [String]) -> String {
        if patterns.contains(where: { $0 == "<all_urls>" || $0.contains("://*/") }) {
            return CompanionL10n.string("extensions.sites.all", fallback: "All websites")
        }
        return patterns.joined(separator: ", ")
    }
}
