import SwiftUI
import UIKit

/// Keeps Escape in the responder chain of a presented SwiftUI hierarchy.
/// Focused UIKit-backed controls can consume the key before an ancestor
/// `onKeyPress` handler sees it, while this parent controller remains in the
/// first responder's controller chain.
@MainActor
struct MobileHardwareEscapeContainer<Content: View>: UIViewControllerRepresentable {
    private let onEscape: () -> Void
    private let content: Content

    init(
        onEscape: @escaping () -> Void,
        @ViewBuilder content: () -> Content
    ) {
        self.onEscape = onEscape
        self.content = content()
    }

    func makeUIViewController(context: Context) -> MobileHardwareEscapeController {
        MobileHardwareEscapeController(
            content: AnyView(content),
            onEscape: onEscape
        )
    }

    func updateUIViewController(
        _ uiViewController: MobileHardwareEscapeController,
        context: Context
    ) {
        uiViewController.update(content: AnyView(content), onEscape: onEscape)
    }
}

@MainActor
final class MobileHardwareEscapeController: UIViewController {
    private let hostingController: UIHostingController<AnyView>
    private var onEscape: () -> Void

    init(content: AnyView, onEscape: @escaping () -> Void) {
        hostingController = UIHostingController(rootView: content)
        self.onEscape = onEscape
        super.init(nibName: nil, bundle: nil)
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override func loadView() {
        let container = UIView()
        container.backgroundColor = .clear
        view = container

        hostingController.view.backgroundColor = .clear
        hostingController.view.translatesAutoresizingMaskIntoConstraints = false
        addChild(hostingController)
        container.addSubview(hostingController.view)
        NSLayoutConstraint.activate([
            hostingController.view.leadingAnchor.constraint(equalTo: container.leadingAnchor),
            hostingController.view.trailingAnchor.constraint(equalTo: container.trailingAnchor),
            hostingController.view.topAnchor.constraint(equalTo: container.topAnchor),
            hostingController.view.bottomAnchor.constraint(equalTo: container.bottomAnchor),
        ])
        hostingController.didMove(toParent: self)
    }

    override var keyCommands: [UIKeyCommand]? {
        let command = UIKeyCommand(
            action: #selector(handleEscape(_:)),
            input: UIKeyCommand.inputEscape,
            modifierFlags: [],
            discoverabilityTitle: CompanionL10n.string(
                "action.cancel",
                fallback: "Cancel"
            )
        )
        command.wantsPriorityOverSystemBehavior = true
        return [command]
    }

    func update(content: AnyView, onEscape: @escaping () -> Void) {
        hostingController.rootView = content
        self.onEscape = onEscape
    }

    @objc private func handleEscape(_ command: UIKeyCommand) {
        onEscape()
    }
}

/// Software keyboard visibility, and ending editing until it has hidden.
@MainActor
final class MobileKeyboardDismissal {
    static let shared = MobileKeyboardDismissal()
    private(set) var isKeyboardVisible = false
    private var observers: [NSObjectProtocol] = []
    /// Size-class changes can overlap old and new sheet content.
    private var appearances: [UUID: Int] = [:]
    private var closingSheet: UUID?

    func sheetAppeared(_ sheet: UUID) {
        presentingSheet = nil
        appearances[sheet, default: 0] += 1
        if let closing = closingSheet, appearances[closing] == nil { closingSheet = nil }
        startObserving()
    }

    func sheetDisappeared(_ sheet: UUID) {
        let remaining = (appearances[sheet] ?? 0) - 1
        appearances[sheet] = remaining > 0 ? remaining : nil
        if remaining <= 0, closingSheet == sheet { closingSheet = nil }
    }

    /// Prevents UIKit's keyboard-restoration spring from blocking idle (#51 K1).
    var holdsAnchor: Bool { anchorHolder != nil || presentingSheet != nil }
    /// The sheet whose close holds the anchor back.
    private var anchorHolder: UUID?
    /// The pending presentation; a timer of an earlier one never ends a later.
    private var presentingSheet: UUID?

    /// Resigns first responder before presentation so UIKit has nothing to restore.
    func prepareSheetPresentation() {
        let presentation = UUID()
        presentingSheet = presentation
        UIApplication.shared.sendAction(#selector(UIResponder.resignFirstResponder), to: nil, from: nil, for: nil)
        Task { @MainActor in
            try? await Task.sleep(for: .seconds(5))
            guard presentingSheet == presentation else { return }
            presentingSheet = nil
            postResponderChainReleased()
        }
    }

    /// Ends editing, then runs the action and closes or refocuses once.
    func finish(
        sheet: UUID,
        action: @escaping () -> Bool,
        close: @escaping () -> Void,
        refocus: @escaping () -> Void
    ) {
        guard closingSheet == nil, appearances[sheet] != nil else { return }
        closingSheet = sheet
        anchorHolder = sheet
        let window = keyWindows.first
        Task { @MainActor in
            await endEditing()
            guard closingSheet == sheet, appearances[sheet] != nil else {
                if closingSheet == sheet { closingSheet = nil }
                releaseAnchor(heldBy: sheet)
                return
            }
            closingSheet = nil
            guard action() else {
                if anchorHolder == sheet { anchorHolder = nil }
                refocus()
                return
            }
            weak let presentation = presentedSheetController(in: window)?.presentationController
            // The iPad overlay leaves the hierarchy after its own transition.
            let isOverlay = presentation == nil
            close()
            let start = ContinuousClock.now
            let deadline = start.advanced(by: .seconds(3))
            while presentation != nil || (isOverlay && appearances[sheet] != nil), ContinuousClock.now < deadline {
                try? await Task.sleep(for: .milliseconds(50))
            }
#if DEBUG
            if ProcessInfo.processInfo.arguments.contains(MobileAnimationProbe.launchArgument) {
                let line = "address editor closed: sheet released \(presentation == nil) "
                    + "after \(ContinuousClock.now - start)"
                MobileAnimationProbe.logger.log("\(line, privacy: .public)")
            }
#endif
            releaseAnchor(heldBy: sheet)
        }
    }
    private func releaseAnchor(heldBy sheet: UUID) {
        guard anchorHolder == sheet else { return }
        anchorHolder = nil
        postResponderChainReleased()
    }
    private func postResponderChainReleased() {
        for window in keyWindows {
            NotificationCenter.default.post(name: .mobileBrowserResponderChainReleased, object: window)
        }
    }
    private func presentedSheetController(in window: UIWindow?) -> UIViewController? {
        var controller = window?.rootViewController
        while let presented = controller?.presentedViewController { controller = presented }
        return controller === window?.rootViewController ? nil : controller
    }
    func startObserving() {
        guard observers.isEmpty else { return }
        let center = NotificationCenter.default
        observers = [
            center.addObserver(forName: UIResponder.keyboardDidShowNotification, object: nil, queue: .main) { _ in
                MainActor.assumeIsolated { MobileKeyboardDismissal.shared.isKeyboardVisible = true }
            },
            center.addObserver(forName: UIResponder.keyboardDidHideNotification, object: nil, queue: .main) { _ in
                MainActor.assumeIsolated { MobileKeyboardDismissal.shared.isKeyboardVisible = false }
            },
        ]
    }

    /// Waits for keyboard and sheet motion to settle.
    func endEditing() async {
        let start = ContinuousClock.now
        let keyboardWasVisible = isKeyboardVisible
        UIApplication.shared.sendAction(#selector(UIResponder.resignFirstResponder), to: nil, from: nil, for: nil)
        let sheetAnimatingAtResign = presentedSheetIsAnimating()
        await waitWhile(isKeyboardVisible)
        let keyboardDone = ContinuousClock.now
        try? await Task.sleep(for: .milliseconds(60))
        await waitWhile(presentedSheetIsAnimating())
#if DEBUG
        if ProcessInfo.processInfo.arguments.contains(MobileAnimationProbe.launchArgument) {
            let line = "address editor close: keyboard visible \(keyboardWasVisible) → \(isKeyboardVisible) "
                + "after \(keyboardDone - start); sheet animating at resign \(sheetAnimatingAtResign), "
                + "settled after \(ContinuousClock.now - keyboardDone), presented sheets \(presentedSheetCount())"
            MobileAnimationProbe.logger.log("\(line, privacy: .public)")
        }
#endif
    }

#if DEBUG
    private func presentedSheetCount() -> Int {
        UIApplication.shared.connectedScenes
            .compactMap { $0 as? UIWindowScene }
            .flatMap(\.windows)
            .compactMap { $0.rootViewController?.presentedViewController }
            .count
    }
#endif

    private var keyWindows: [UIWindow] {
        UIApplication.shared.connectedScenes
            .compactMap { $0 as? UIWindowScene }
            .flatMap(\.windows)
            .filter(\.isKeyWindow)
    }

    /// Waits for the keyboard to hide.
    func waitForKeyboardToHide() async {
        await waitWhile(isKeyboardVisible)
    }

    private func waitWhile(_ condition: @autoclosure () -> Bool) async {
        let deadline = ContinuousClock.now.advanced(by: .seconds(1))
        while condition(), ContinuousClock.now < deadline {
            try? await Task.sleep(for: .milliseconds(30))
        }
    }

    /// Includes the presentation wrappers, where the keyboard spring runs.
    private func presentedSheetIsAnimating() -> Bool {
        let windows = UIApplication.shared.connectedScenes
            .compactMap { $0 as? UIWindowScene }
            .flatMap(\.windows)
        return windows.contains { window in
            var controller = window.rootViewController?.presentedViewController
            while let current = controller {
                let presentation = current.presentationController
                var view = presentation?.presentedView
                while let candidate = view, candidate !== presentation?.containerView {
                    if candidate.layer.animationKeys()?.isEmpty == false { return true }
                    view = candidate.superview
                }
                controller = current.presentedViewController
            }
            return false
        }
    }
}
