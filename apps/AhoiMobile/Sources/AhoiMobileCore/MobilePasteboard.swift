import SwiftUI
import UIKit

/// The one way to copy page content. A private copy is the user's explicit
/// choice, but it must not travel to other devices through Universal Clipboard.
@MainActor
enum MobilePasteboard {
    static func options(isPrivate: Bool) -> [UIPasteboard.OptionsKey: Any] {
        isPrivate ? [.localOnly: true] : [:]
    }

    static func copy(_ text: String, isPrivate: Bool) {
        UIPasteboard.general.setItems([["public.utf8-plain-text": text]], options: options(isPrivate: isPrivate))
    }

    static func copy(_ url: URL, isPrivate: Bool) {
        UIPasteboard.general.setItems(
            [["public.url": url, "public.utf8-plain-text": url.absoluteString]],
            options: options(isPrivate: isPrivate)
        )
    }
}

extension View {
    /// The system's own Copy always uses the shared clipboard, so private text
    /// is copied through `MobilePasteboard` only.
    @ViewBuilder
    func selectableText(isPrivate: Bool) -> some View {
        if isPrivate { textSelection(.disabled) } else { textSelection(.enabled) }
    }
}
