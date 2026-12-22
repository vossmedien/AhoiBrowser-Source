import AhoiCloudKitSpike
import SwiftUI
import UIKit

struct MobileAddressCommandActions {
    let present: (MobilePresentation) -> Void
    let openTreeNode: (TreeNodeID) -> Void
    let navigate: (String) -> Bool
    let prepareNewTab: (MobileBrowsingMode) -> Void
    /// Includes a not-yet-created tab so private command sheets never offer
    /// normal-profile history, workspace, or network suggestions.
    let isPrivateDestination: () -> Bool
}

/// Explicitly user-triggered imports for the address editor. Neither control
/// navigates: untrusted text is returned to the editor for ordinary review.
struct MobileAddressCommandInputTools: View {
    let onInput: (String) -> Void
    @State private var scannerPresented = false

    var body: some View {
        HStack(spacing: 0) {
            Button {
                if let text = UIPasteboard.general.string { onInput(text) }
            } label: {
                Image(systemName: "doc.on.clipboard").frame(width: 44, height: 44).contentShape(Rectangle())
            }
            .accessibilityIdentifier("browser.address.paste")
            .accessibilityLabel(CompanionL10n.string("browser.command.paste", fallback: "Paste"))

            Button { scannerPresented = true } label: {
                Image(systemName: "qrcode.viewfinder").frame(width: 44, height: 44).contentShape(Rectangle())
            }
            .accessibilityIdentifier("browser.address.scan-qr")
            .accessibilityLabel(CompanionL10n.string("browser.command.scan_qr", fallback: "Scan QR code"))
        }
        .buttonStyle(.plain)
        .foregroundStyle(MobileBrowserChromeTheme.lagoon)
        .frame(minWidth: 44, minHeight: 44)
        .fullScreenCover(isPresented: $scannerPresented) {
            MobileCommandQRCodeScanner(
                onResult: { value in
                    scannerPresented = false
                    onInput(value)
                },
                onCancel: { scannerPresented = false }
            )
        }
    }
}
