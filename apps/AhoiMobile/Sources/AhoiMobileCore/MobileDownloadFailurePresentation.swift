import Foundation
import SwiftUI

enum MobileDownloadFailureKind: Sendable {
    case policy
    case destination
    case transfer
}

enum MobileDownloadFailurePresentation {
    static func message(
        for kind: MobileDownloadFailureKind,
        underlyingError: Error? = nil
    ) -> String {
        // Platform errors can contain paths, request metadata and WebKit
        // internals. They are intentionally not projected into product UI.
        _ = underlyingError
        return switch kind {
        case .policy:
            CompanionL10n.string(
                "browser.download.error.policy",
                fallback: "AhoiBrowser could not start this download safely."
            )
        case .destination:
            CompanionL10n.string(
                "browser.download.error.destination",
                fallback: "AhoiBrowser could not save this download. Check available storage and try again."
            )
        case .transfer:
            CompanionL10n.string(
                "browser.download.error.transfer",
                fallback: "The download was interrupted. Try again."
            )
        }
    }
}

struct MobileDownloadFailureCard: View {
    let download: MobileDownloadRecord
    let canRetry: Bool
    let onRetry: () -> Void
    let onDismiss: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .top, spacing: 12) {
                Image(systemName: "doc.fill")
                    .font(.title3)
                    .foregroundStyle(.red)
                    .frame(width: 40, height: 40)
                    .background(.red.opacity(0.12), in: RoundedRectangle(cornerRadius: 10))
                VStack(alignment: .leading, spacing: 3) {
                    Text(download.suggestedFilename)
                        .font(.subheadline.weight(.semibold))
                        .lineLimit(1)
                    Text(detail)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(2)
                }
                Spacer(minLength: 0)
                Button(action: onDismiss) {
                    Image(systemName: "xmark")
                }
                .accessibilityLabel(CompanionL10n.string(
                    "browser.download.dismiss",
                    fallback: "Discard download"
                ))
            }
            if canRetry {
                Button(action: onRetry) {
                    Label(
                        CompanionL10n.string("browser.download.resume", fallback: "Resume"),
                        systemImage: "arrow.down"
                    )
                }
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier("browser.download.failure.resume")
            }
        }
        .padding(14)
        .background(.background, in: RoundedRectangle(cornerRadius: 16))
        .shadow(color: .black.opacity(0.16), radius: 14, y: 5)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("browser.download.failure-card")
    }

    private var detail: String {
        if let error = download.errorMessage { return error }
        return CompanionL10n.string(
            "browser.download.interrupted",
            fallback: "Download interrupted"
        )
    }
}
