import Foundation

/// The single modal presentation the browser root owns.
///
/// Historically the root view kept one `@State` Boolean per sheet, so two
/// presentations could race each other during sheet animations. The root now
/// stores exactly one of these values; sheets, confirmation dialogs and the
/// find navigator all derive their `isPresented` binding from it.
enum MobilePresentation: String, CaseIterable, Identifiable {
    case address
    case tabs
    case library
    case bookmarkCapture
    case history
    case settings
    case downloads
    case browserActions
    case clearWebsiteData
    case clearPrivateTabs
    /// The introduction on the first launch of a new installation (#66).
    case firstRun

    var id: String { rawValue }

    /// Presented as a sheet. The remaining cases are confirmation dialogs.
    var isSheet: Bool {
        switch self {
        case .address, .tabs, .library, .bookmarkCapture,
             .history, .settings, .downloads, .browserActions, .firstRun:
            return true
        case .clearWebsiteData, .clearPrivateTabs:
            return false
        }
    }

    /// Only sheet-backed presentations have to finish their dismissal before a
    /// sibling can be shown; dialogs may be replaced right away.
    var requiresDismissalBeforeReplacement: Bool { isSheet }
}

/// One concrete request for the sheet slot.
///
/// The generation makes every request a new identity. A sheet that UIKit
/// dismissed on its own (the private scene shield force-dismisses an open sheet
/// when the private session ends) leaves SwiftUI's presented item behind;
/// presenting the same value again would then be a no-op. A fresh identity
/// always re-presents.
struct MobilePresentationRequest: Identifiable, Equatable {
    let id: UInt64
    let presentation: MobilePresentation
}
