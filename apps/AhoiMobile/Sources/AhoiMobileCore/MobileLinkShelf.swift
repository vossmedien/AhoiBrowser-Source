import Foundation
import SwiftUI

import AhoiCloudKitSpike

/// Links open on delivery. Downloads require support and local approval.
public enum MobileLinkShelfPolicy {
    static func supportsDownload(_ id: DeviceID, capabilities: [DeviceCapabilityRecord]) -> Bool {
        capabilities.contains { $0.deviceID == id && !$0.isDeleted && $0.features.contains("remote-download-v1") }
    }

    public static func acceptedURL(_ rawValue: String) -> URL? {
        let trimmed = rawValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let components = URLComponents(string: trimmed),
              let scheme = components.scheme?.lowercased(),
              scheme == "http" || scheme == "https",
              components.host?.isEmpty == false,
              components.user == nil,
              components.password == nil,
              let url = components.url else {
            return nil
        }
        return url
    }
}

public struct MobileLinkShelfItem: Identifiable, Equatable, Sendable {
    public enum Kind: Equatable, Sendable {
        case link
        case download
    }

    public enum State: Equatable, Sendable {
        case queued
        case delivered
        case awaitingMacConfirmation
        case opened
        case downloadStarted
        case rejected
    }

    public let id: UUID
    public let url: URL
    public let macName: String
    public let kind: Kind
    public let state: State

    public init?(
        id: UUID,
        urlString: String,
        macName: String,
        kind: Kind = .link,
        state: State
    ) {
        guard let url = MobileLinkShelfPolicy.acceptedURL(urlString) else {
            return nil
        }
        self.id = id
        self.url = url
        self.macName = macName
        self.kind = kind
        self.state = state
    }

    public var host: String {
        url.host ?? url.absoluteString
    }

    public var message: String {
        switch state {
        case .queued:
            return CompanionL10n.format(
                "send_link.shelf.queued",
                fallback: "Securely sent to %@.",
                macName
            )
        case .delivered:
            return CompanionL10n.format(
                "send_link.shelf.delivered",
                fallback: "Delivered to %@.",
                macName
            )
        case .awaitingMacConfirmation:
            return CompanionL10n.format(
                "send_link.shelf.received",
                fallback: "Received by %@; awaiting a local decision.",
                macName
            )
        case .opened:
            return CompanionL10n.format(
                "send_link.shelf.opened",
                fallback: "Opened on %@.",
                macName
            )
        case .downloadStarted:
            return CompanionL10n.format(
                "send_link.shelf.download_started",
                fallback: "Download started on %@.",
                macName
            )
        case .rejected:
            return CompanionL10n.format(
                "send_link.shelf.rejected",
                fallback: "Not accepted on %@.",
                macName
            )
        }
    }
}

/// Reusable rows for a host-owned, non-persistent command presentation.
public struct MobileLinkShelf: View {
    public let items: [MobileLinkShelfItem]

    public init(items: [MobileLinkShelfItem]) {
        self.items = items
    }

    public var body: some View {
        ForEach(items) { item in
            VStack(alignment: .leading, spacing: 6) {
                Label(item.host, systemImage: item.kind == .download ? "arrow.down.circle" : "link")
                    .font(.headline)
                Text(item.url.absoluteString)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
                    .lineLimit(2)
                    .textSelection(.enabled)
                Text(item.message)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            .accessibilityElement(children: .combine)
        }
    }
}
