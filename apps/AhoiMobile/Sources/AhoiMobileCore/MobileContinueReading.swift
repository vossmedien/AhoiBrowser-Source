import Foundation
import SwiftUI
import WebKit
import AhoiCloudKitSpike

/// A locally prepared continuation link. It is deliberately not persisted or
/// sent: the presenting menu must show it to the user before handing it to the
/// existing companion transport.
public struct MobileContinueReadingPreview: Equatable, Sendable {
    public enum Locator: Equatable, Sendable {
        case anchor
        case textFragment
    }

    public let url: URL
    public let locator: Locator
    /// The exact paragraph excerpt that a text fragment would disclose.
    public let excerpt: String

    public init(url: URL, locator: Locator, excerpt: String) {
        self.url = url
        self.locator = locator
        self.excerpt = excerpt
    }
}

/// A value the presentation layer can create only after the user has seen the
/// preview and chosen a target device. It prevents accidental use of a draft as
/// an ambient cross-device update.
public struct MobileContinueReadingConsent: Sendable {
    private init() {}

    public static func confirmedAfterPreview() -> Self { Self() }
}

struct MobileContinueReadingRecipient: Identifiable, Equatable {
    let device: Device

    var id: DeviceID { device.id }

    static func available(from devices: [Device], excluding localDeviceID: DeviceID) -> [Self] {
        devices.lazy
            .filter {
                $0.id != localDeviceID && !$0.isDeleted && !$0.isRevoked && $0.kind == .mac
            }
            .map(Self.init)
            .sorted {
                let order = $0.device.name.localizedCaseInsensitiveCompare($1.device.name)
                return order == .orderedSame ? $0.id.rawValue.uuidString < $1.id.rawValue.uuidString : order == .orderedAscending
            }
    }
}

/// The consent sheet which the Actions Sheet presents after `preview(from:)`.
/// It shows the exact text-fragment excerpt, asks for a concrete known device,
/// then calls the established signed `sendLink` operation exactly once.
public struct MobileContinueReadingSendView: View {
    @ObservedObject private var model: CompanionAppModel
    @Environment(\.dismiss) private var dismiss
    private let preview: MobileContinueReadingPreview
    @State private var targetDeviceID: DeviceID?
    @State private var isSending = false
    @State private var sendFailure: String?

    public init(model: CompanionAppModel, preview: MobileContinueReadingPreview) {
        self.model = model
        self.preview = preview
    }

    public var body: some View {
        NavigationStack {
            List {
                Section {
                    VStack(alignment: .leading, spacing: 8) {
                        Label(preview.url.host() ?? preview.url.absoluteString, systemImage: "book.closed")
                            .font(.headline)
                        Text(verbatim: preview.excerpt)
                            .fixedSize(horizontal: false, vertical: true)
                            .foregroundStyle(.secondary)
                        Text(preview.locator == .anchor ? CompanionL10n.string("continue.anchor", fallback: "An exact section link will be sent.") : CompanionL10n.string("continue.text", fallback: "This paragraph text is part of the link."))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    .accessibilityIdentifier("browser.continue-reading.preview")
                } header: {
                    Text(CompanionL10n.string("continue.here", fallback: "Continue from here"))
                } footer: {
                    Text(CompanionL10n.string("continue.consent", fallback: "Nothing is sent until you choose a device and confirm."))
                }

                Section(CompanionL10n.string("continue.to", fallback: "Send to")) {
                    ForEach(recipients) { recipient in
                        Button { targetDeviceID = recipient.id } label: {
                            HStack(spacing: 12) {
                                Image(systemName: systemImage(for: recipient.device.kind))
                                    .frame(width: 24).foregroundStyle(.tint)
                                VStack(alignment: .leading) {
                                    Text(recipient.device.name)
                                    Text(recipient.device.isOnline ? CompanionL10n.string("continue.available", fallback: "Available now") : CompanionL10n.string("continue.offline", fallback: "Will continue when available"))
                                        .font(.caption).foregroundStyle(.secondary)
                                }
                                Spacer()
                                if targetDeviceID == recipient.id {
                                    Image(systemName: "checkmark").foregroundStyle(.tint)
                                }
                            }
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("browser.continue-reading.device.\(recipient.id.rawValue.uuidString)")
                    }
                }
            }
            .navigationTitle(CompanionL10n.string("continue.title", fallback: "Continue reading"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(CompanionL10n.string("continue.cancel", fallback: "Cancel")) { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("continue.send", fallback: "Send"), action: send)
                        .disabled(targetDeviceID == nil || isSending)
                        .accessibilityIdentifier("browser.continue-reading.send")
                }
            }
        }
            .alert(
                CompanionL10n.string("continue.send_failed", fallback: "Could not send link"),
                isPresented: Binding(
                    get: { sendFailure != nil },
                    set: { if !$0 { sendFailure = nil } }
                )
            ) {
                Button(CompanionL10n.string("continue.done", fallback: "Done"), role: .cancel) {}
            } message: {
                Text(sendFailure ?? "")
            }
    }

    private var recipients: [MobileContinueReadingRecipient] {
        MobileContinueReadingRecipient.available(
            from: model.snapshot.devices,
            excluding: model.repository.localDeviceID
        )
    }

    private func send() {
        guard let targetDeviceID, recipients.contains(where: { $0.id == targetDeviceID }) else { return }
        isSending = true
        let consent = MobileContinueReadingConsent.confirmedAfterPreview()
        Task { @MainActor in
            let receipt = await MobileContinueReading.send(preview, after: consent) { url in
                await model.sendLink(url.absoluteString, to: targetDeviceID, workspaceID: nil)
            }
            isSending = false
            guard receipt != nil else {
                sendFailure = model.remoteCommandStatus ?? CompanionL10n.string(
                    "continue.send_failed_detail",
                    fallback: "The link was not sent. Check remote control and try again."
                )
                return
            }
            dismiss()
        }
    }

    private func systemImage(for kind: DeviceKind) -> String {
        switch kind {
        case .mac: return "laptopcomputer"
        case .iPhone: return "iphone"
        case .iPad: return "ipad"
        case .other: return "display"
        }
    }
}

/// Menu-facing, explicit "Continue from here" entry point. The view owner
/// supplies its existing approved-device picker and transport after consent.
public enum MobileContinueReading {
    public static let menuTitle = "Continue from here"
    public static let menuSystemImage = "text.book.closed"

    /// Extracts only the paragraph currently under the reading position. This
    /// runs in an isolated world after a direct user action; it neither fetches
    /// content nor writes the page, browser state, or a sync record.
    @MainActor
    public static func preview(from page: WebPage, isPrivate: Bool) async -> MobileContinueReadingPreview? {
        guard !isPrivate, !page.isLoading,
              let loadedURL = page.url,
              let sourceURL = permittedSourceURL(loadedURL) else { return nil }

        guard let value = try? await page.callJavaScript(
            continuationCandidateScript,
            contentWorld: .world(name: "AhoiContinueReading")
        ), let candidate = value as? [String: Any],
        candidate["url"] as? String == loadedURL.absoluteString,
        let excerpt = normalizedExcerpt(candidate["text"] as? String) else { return nil }

        guard let destination = destinationURL(
            sourceURL: sourceURL,
            anchor: candidate["anchor"] as? String,
            excerpt: excerpt
        ) else { return nil }
        return MobileContinueReadingPreview(
            url: destination.url,
            locator: destination.locator,
            excerpt: excerpt
        )
    }

    /// The sole dispatch point is intentionally injected. Calling it requires
    /// an explicit consent value from the confirmation UI; this type performs
    /// no network, CloudKit, history, or persistence work of its own.
    @MainActor
    @discardableResult
    public static func send<Result>(
        _ preview: MobileContinueReadingPreview,
        after _: MobileContinueReadingConsent,
        using transport: @MainActor (URL) async -> Result
    ) async -> Result {
        await transport(preview.url)
    }

    static func destinationURL(
        sourceURL: URL,
        anchor: String?,
        excerpt: String
    ) -> (url: URL, locator: MobileContinueReadingPreview.Locator)? {
        if let anchor, !anchor.isEmpty,
           let anchoredURL = anchoredURL(sourceURL, identifier: anchor) {
            return (anchoredURL, .anchor)
        }
        guard let fragmentURL = textFragmentURL(sourceURL, excerpt: excerpt) else { return nil }
        return (fragmentURL, .textFragment)
    }

    private static func permittedSourceURL(_ url: URL?) -> URL? {
        guard let safeURL = MobilePageLink.safeURL(url),
              isPublicHost(safeURL.host(percentEncoded: true)),
              !containsSensitiveTerm(safeURL.path) else { return nil }
        return MobilePageLink.withoutTrackingParameters(safeURL)
    }

    private static func normalizedExcerpt(_ value: String?) -> String? {
        guard let value else { return nil }
        let excerpt = value.components(separatedBy: .whitespacesAndNewlines)
            .filter { !$0.isEmpty }.joined(separator: " ")
        guard excerpt.count >= 24, excerpt.count <= 280,
              !containsSensitiveTerm(excerpt),
              !excerpt.contains("@") else { return nil }
        return excerpt
    }

    private static func anchoredURL(_ url: URL, identifier: String) -> URL? {
        guard identifier.count <= 128,
              identifier.unicodeScalars.allSatisfy({ !$0.properties.isWhitespace && !CharacterSet.controlCharacters.contains($0) }),
              var components = URLComponents(url: url, resolvingAgainstBaseURL: false) else { return nil }
        var allowed = CharacterSet.urlFragmentAllowed
        allowed.remove(charactersIn: "#%")
        components.percentEncodedFragment = identifier.addingPercentEncoding(withAllowedCharacters: allowed)
        return components.url
    }

    private static func textFragmentURL(_ url: URL, excerpt: String) -> URL? {
        guard var components = URLComponents(url: url, resolvingAgainstBaseURL: false) else { return nil }
        var allowed = CharacterSet.urlFragmentAllowed
        allowed.remove(charactersIn: "#&,:;=?@[]")
        guard let encoded = excerpt.addingPercentEncoding(withAllowedCharacters: allowed) else { return nil }
        components.percentEncodedFragment = ":~:text=" + encoded
        return components.url
    }

    /// Names that only resolve in a local network, next to `.home.arpa`.
    private static let localTopLevelNames: Set<String> = [
        "corp", "home", "internal", "intranet", "invalid", "lan", "local",
        "localdomain", "localhost", "private", "test",
    ]

    /// A reading link leaves this device, so it must not name a machine in the
    /// local network. Anything unusual counts as local: one-word names, IPv6 and
    /// every shortened, octal or hexadecimal spelling of an IPv4 address.
    static func isPublicHost(_ value: String?) -> Bool {
        guard var host = value?.lowercased() else { return false }
        // A fully qualified "localhost." is the same machine as "localhost".
        while host.hasSuffix(".") { host.removeLast() }
        guard host.unicodeScalars.allSatisfy({
            $0.isASCII && ($0.properties.isAlphabetic || $0.properties.numericType != nil || "-_.".unicodeScalars.contains($0))
        }) else { return false }
        let labels = host.split(separator: ".", omittingEmptySubsequences: false).map(String.init)
        guard labels.count > 1, !labels.contains(""), let last = labels.last else { return false }
        if last.first?.isNumber == true {
            let octets = labels.compactMap { label in UInt8(label).flatMap { String($0) == label ? $0 : nil } }
            guard octets.count == 4, labels.count == 4 else { return false }
            return isPublicAddress(octets)
        }
        return !localTopLevelNames.contains(last) && host != "home.arpa" && !host.hasSuffix(".home.arpa")
    }

    private static func isPublicAddress(_ octets: [UInt8]) -> Bool {
        switch (octets[0], octets[1]) {
        case (0, _), (10, _), (127, _), (224..., _),
             (100, 64...127), (169, 254), (172, 16...31), (192, 168), (198, 18...19):
            false
        case (192, 0): octets[2] != 0
        default: true
        }
    }

    private static func containsSensitiveTerm(_ value: String) -> Bool {
        let folded = value.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: .current)
        return ["account", "anmeld", "auth", "bank", "billing", "card", "checkout", "invoice", "login",
                "passwort", "password", "payment", "profile", "rechn", "secret", "sign-in", "token"].contains {
            folded.contains($0)
        }
    }

    private static let continuationCandidateScript = #"""
    return (() => {
      const editable = 'input,textarea,select,[contenteditable]:not([contenteditable="false"])';
      if (document.activeElement?.matches(editable)) return null;
      const point = document.elementFromPoint(innerWidth / 2, innerHeight * 0.36);
      const node = point?.closest('p,li,blockquote,h1,h2,h3,h4,h5,h6');
      if (!node || node.closest(editable) || node.querySelector(editable)) return null;
      const text = (node.innerText || '').replace(/\s+/g, ' ').trim();
      if (text.length < 24 || text.length > 280) return null;
      return { url: location.href, anchor: node.id || '', text };
    })();
    """#
}
