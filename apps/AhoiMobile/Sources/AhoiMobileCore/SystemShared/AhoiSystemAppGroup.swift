import Foundation

// Compiled into AhoiMobileCore and, unchanged, into the share and widget
// extensions (#69, #76). Nothing here may depend on the rest of the core:
// the extensions see only this folder.

/// The App Group shared by the app, the share extension and the widgets.
/// Its container holds only the share inbox and the local system excerpt:
/// never sync data, keys, history or private browsing state.
public enum AhoiSystemAppGroup {
    /// Info.plist key of every target, sourced from `$(AHOI_APP_GROUP_ID)`.
    public static let infoKey = "AhoiAppGroupIdentifier"

    /// Nil when this build mode carries no App Group (PerformanceDevelopment),
    /// when the value is unresolved, or when the system grants no container.
    public static func containerURL(bundle: Bundle = .main) -> URL? {
        guard let identifier = identifier(bundle: bundle) else { return nil }
        return FileManager.default.containerURL(
            forSecurityApplicationGroupIdentifier: identifier
        )
    }

    public static func identifier(bundle: Bundle = .main) -> String? {
        guard let raw = bundle.object(forInfoDictionaryKey: infoKey) as? String else {
            return nil
        }
        return validated(raw)
    }

    static func validated(_ raw: String) -> String? {
        let value = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard value.hasPrefix("group."), value.count <= 128, !value.contains("$("),
              value.unicodeScalars.allSatisfy({ CharacterSet.alphanumerics.contains($0) || $0 == "." || $0 == "-" })
        else { return nil }
        return value
    }

    /// Creates `name` inside the container with file protection that keeps the
    /// files readable for an extension after the first unlock.
    static func directory(_ name: String, in containerURL: URL) throws -> URL {
        let url = containerURL.appendingPathComponent(name, isDirectory: true)
        try FileManager.default.createDirectory(
            at: url,
            withIntermediateDirectories: true,
            attributes: [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication]
        )
        return url
    }

    /// Reads a regular file of at most `maximumBytes`; symbolic links and
    /// oversized files are refused without being opened.
    static func boundedRead(_ url: URL, maximumBytes: Int) -> Data? {
        guard let values = try? url.resourceValues(forKeys: [
            .isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey,
        ]), values.isRegularFile == true, values.isSymbolicLink != true,
              let size = values.fileSize, size > 0, size <= maximumBytes else {
            return nil
        }
        guard let data = try? Data(contentsOf: url, options: [.uncached]),
              data.count <= maximumBytes else { return nil }
        return data
    }

    /// Accepts only HTTP(S) links with a host and without credentials. The app
    /// validates again with its own browser policy before opening anything.
    public static func acceptableWebURL(_ url: URL, maximumBytes: Int = 8 * 1024) -> URL? {
        guard url.absoluteString.utf8.count <= maximumBytes,
              let components = URLComponents(url: url, resolvingAgainstBaseURL: false),
              let scheme = components.scheme?.lowercased(),
              scheme == "https" || scheme == "http",
              components.host?.isEmpty == false,
              components.user == nil, components.password == nil else {
            return nil
        }
        return url
    }

    /// Trims and shortens display text to `limit` characters.
    static func clipped(_ text: String, limit: Int) -> String {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
            .replacingOccurrences(of: "\n", with: " ")
        return trimmed.count <= limit ? trimmed : String(trimmed.prefix(limit))
    }
}
