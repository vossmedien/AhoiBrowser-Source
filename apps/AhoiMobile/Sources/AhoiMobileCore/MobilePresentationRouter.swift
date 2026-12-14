import Combine
import Foundation

/// Keeps at most one `MobilePresentation` active and serialises the handover
/// between two sheet-backed presentations.
///
/// SwiftUI loses a sibling sheet's dismissal when a second sheet is presented
/// during the first one's dismissal animation. The router therefore records
/// the requested successor as `queuedPresentation`, clears the current
/// presentation first, and applies the successor from the sheet's `onDismiss`.
final class MobilePresentationRouter: ObservableObject {
    /// The presentation that is active right now.
    @Published private(set) var presentation: MobilePresentation?

    /// Identity of the concrete request that is active right now.
    @Published private(set) var requestID: UInt64 = 0

    /// Successor requested while a sheet is still dismissing.
    private var queuedPresentation: MobilePresentation?
    private var nextRequestID: UInt64 = 0

    init(presentation: MobilePresentation? = nil) {
        if presentation != nil {
            nextRequestID = 1
            requestID = 1
        }
        self.presentation = presentation
    }

    var hasPresentation: Bool { presentation != nil }

    /// The active presentation when it is sheet-backed.
    var sheetPresentation: MobilePresentation? {
        guard let presentation, presentation.isSheet else { return nil }
        return presentation
    }

    /// The concrete sheet request, unique per activation.
    var sheetRequest: MobilePresentationRequest? {
        guard let presentation, presentation.isSheet else { return nil }
        return MobilePresentationRequest(id: requestID, presentation: presentation)
    }

    /// Presents `next`. A sheet that is already on screen is dismissed first and
    /// `next` follows from `completeDismissal()`. Requests that arrive while a
    /// sheet is still dismissing replace the queued successor instead of
    /// re-presenting during the dismissal animation.
    func present(_ next: MobilePresentation) {
        guard presentation != next else { return }
        if presentation?.requiresDismissalBeforeReplacement == true {
            queuedPresentation = next
            presentation = nil
            return
        }
        if queuedPresentation != nil {
            queuedPresentation = next
            return
        }
        activate(next)
    }

    /// Applies a queued successor once the current sheet finished dismissing.
    func completeDismissal() {
        guard presentation == nil, let queued = queuedPresentation else { return }
        queuedPresentation = nil
        activate(queued)
    }

    /// Dismisses `expected` if it is the active presentation. A queued successor
    /// survives, because SwiftUI writes the dismissed sheet's binding before
    /// `onDismiss` runs.
    func dismiss(_ expected: MobilePresentation) {
        guard presentation == expected else { return }
        presentation = nil
    }

    /// Dismisses everything, including a queued successor.
    func dismissAll() {
        queuedPresentation = nil
        presentation = nil
    }

    var queued: MobilePresentation? { queuedPresentation }

    private func activate(_ next: MobilePresentation) {
        nextRequestID &+= 1
        requestID = nextRequestID
        presentation = next
    }
}
