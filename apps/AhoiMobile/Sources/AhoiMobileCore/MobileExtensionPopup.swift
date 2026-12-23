import SwiftUI
import UIKit
import WebKit

/// Presents WebKit's own popup view controller from the browser's scene.
@MainActor
final class MobileExtensionPopupPresenter: NSObject {
    private weak var center: MobileExtensionCenter?
    private weak var anchor: UIViewController?
    private weak var expected: WKWebExtensionContext?
    private var shown: (context: WKWebExtensionContext, action: WKWebExtension.Action,
                        controller: UIViewController)?

    init(center: MobileExtensionCenter) {
        self.center = center
    }

    func bind(_ anchor: UIViewController) { self.anchor = anchor }

    func unbind(_ anchor: UIViewController) {
        guard self.anchor === anchor else { return }
        close()
        self.anchor = nil
    }

    /// Set by the user's tap. A popup nobody asked for is never shown.
    func expect(_ context: WKWebExtensionContext) {
        close()
        expected = context
    }

    func present(
        _ action: WKWebExtension.Action,
        for context: WKWebExtensionContext,
        completionHandler: @escaping ((any Error)?) -> Void
    ) {
        guard expected === context, shown == nil, var presenter = anchor,
              let view = anchor?.view, view.window != nil,
              action.presentsPopup, let popup = action.popupViewController else {
            action.closePopup()
            completionHandler(CancellationError())
            return
        }
        expected = nil
        while let parent = presenter.parent { presenter = parent }
        guard presenter.presentedViewController == nil else {
            action.closePopup()
            completionHandler(CancellationError())
            return
        }
        popup.title = context.webExtension.displayName
        popup.navigationItem.rightBarButtonItem = UIBarButtonItem(
            title: CompanionL10n.string("action.done", fallback: "Done"),
            style: .plain, target: self, action: #selector(closeFromButton))
        popup.navigationItem.rightBarButtonItem?.accessibilityIdentifier = "extensions.popup.done"
        popup.navigationItem.rightBarButtonItem?.tintColor = .label
        let navigation = PopupNavigationController(rootViewController: popup)
        navigation.modalPresentationStyle = .popover
        navigation.popoverPresentationController?.sourceView = view
        navigation.popoverPresentationController?.sourceRect = view.bounds
        navigation.sheetPresentationController?.detents = [.medium(), .large()]
        if let popover = navigation.popoverPresentationController {
            popover.adaptiveSheetPresentationController.detents = [.medium(), .large()]
        }
        navigation.presentationController?.delegate = self
        shown = (context, action, navigation)
        presenter.present(navigation, animated: true) { completionHandler(nil) }
    }

    @objc private func closeFromButton() { close() }

    func close(ifShowing context: WKWebExtensionContext) {
        if expected === context { expected = nil }
        if shown?.context === context { close() }
    }

    func close() {
        expected = nil
        guard let current = shown else { return }
        shown = nil
        current.controller.dismiss(animated: true)
        current.action.closePopup()
    }
}

extension MobileExtensionPopupPresenter: UIAdaptivePresentationControllerDelegate {
    func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
        guard presentationController.presentedViewController === shown?.controller else { return }
        close()
    }
}

/// WebKit sizes its popup controller to the popup's web content, which can be
/// narrower than the navigation bar's own controls.
private final class PopupNavigationController: UINavigationController {
    private static let minimumContentSize = CGSize(width: 340, height: 260)

    override var preferredContentSize: CGSize {
        get {
            let size = super.preferredContentSize
            return CGSize(width: max(size.width, Self.minimumContentSize.width),
                          height: max(size.height, Self.minimumContentSize.height))
        }
        set { super.preferredContentSize = newValue }
    }
}

/// An invisible view controller in the browser's scene that popups come from.
struct MobileExtensionPopupAnchor: UIViewControllerRepresentable {
    let center: MobileExtensionCenter

    func makeCoordinator() -> MobileExtensionCenter { center }
    func makeUIViewController(context: Context) -> UIViewController { UIViewController() }
    func updateUIViewController(_ controller: UIViewController, context: Context) {
        center.popup.bind(controller)
    }
    static func dismantleUIViewController(_ controller: UIViewController, coordinator: MobileExtensionCenter) {
        coordinator.popup.unbind(controller)
    }
}
