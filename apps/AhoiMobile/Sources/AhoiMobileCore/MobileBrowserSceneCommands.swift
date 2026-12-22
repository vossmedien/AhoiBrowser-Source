import Combine
import SwiftUI
import UIKit
import OSLog

private enum MobileBrowserCommandDiagnostics {
    static let logger = Logger(
        subsystem: Bundle.main.bundleIdentifier ?? "app.ahoibrowser.AhoiBrowser",
        category: "MobileBrowserCommands"
    )
}

@MainActor
public final class MobileBrowserCommandRouter: ObservableObject {
    @Published public private(set) var actions: MobileBrowserCommandActions?
    private var ownerID: UUID?

    public init() {}

    func register(_ actions: MobileBrowserCommandActions, ownerID: UUID) {
        self.actions = actions
        self.ownerID = ownerID
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice(
            "registered owner=\(ownerID.uuidString, privacy: .public) sidebar=\(actions.canToggleSidebar)"
        )
#endif
    }

    func clear(ownerID: UUID) {
        guard self.ownerID == ownerID else { return }
        actions = nil
        self.ownerID = nil
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice(
            "cleared owner=\(ownerID.uuidString, privacy: .public)"
        )
#endif
    }
}

/// Supplies the otherwise empty Focus Voyage with a real UIKit responder so
/// scene keyboard commands remain available before a web view or text field
/// exists. It only claims an unowned responder chain and therefore yields to
/// editable controls, dialogs and WKWebView as soon as they request focus.
struct MobileBrowserKeyboardFocusAnchor: UIViewControllerRepresentable {
    let router: MobileBrowserCommandRouter?

    func makeUIViewController(
        context: Context
    ) -> MobileBrowserKeyboardCommandController {
        let controller = MobileBrowserKeyboardCommandController()
        controller.router = router
        return controller
    }

    func updateUIViewController(
        _ uiViewController: MobileBrowserKeyboardCommandController,
        context: Context
    ) {
        uiViewController.router = router
        uiViewController.claimUnownedResponderChain()
    }
}

final class MobileBrowserKeyboardCommandController: UIViewController {
    var router: MobileBrowserCommandRouter? {
        didSet {
            guard router !== oldValue else { return }
            // A republished command surface (tab opened or closed, mode
            // switched) is also the moment a responder that owned the chain
            // can have left with its tab.
            registrationObservation = router?.$actions.sink { [weak self] _ in
                MainActor.assumeIsolated { self?.claimUnownedResponderChain() }
            }
        }
    }
    private var registrationObservation: AnyCancellable?

    override var canBecomeFirstResponder: Bool { true }

    /// UIKit hands the chain back to the anchor as soon as a sheet starts to
    /// close. Taking it then reloads the input views mid-transition; the
    /// keyboard placement change makes the closing sheet follow the keyboard
    /// in a spring whose layers leave the window before it starts, and the
    /// app never reported idle again (#51 K1). The anchor claims the chain
    /// once the presentation has settled.
    override func becomeFirstResponder() -> Bool {
        // UIKit restores the anchor when a sheet it was active under closes;
        // it already owns the chain then, and a reload would only move the
        // keyboard placement again.
        if isFirstResponder { return true }
        // The address editor is closing; it hands the chain back once its
        // sheet is gone (`MobileKeyboardDismissal.finish`).
        if MobileKeyboardDismissal.shared.holdsAnchor { return false }
        guard let coordinator = presentationTransitionCoordinator else {
            return super.becomeFirstResponder()
        }
        let queued = coordinator.animate(alongsideTransition: nil) { [weak self] _ in
            self?.claimUnownedResponderChain()
        }
        if !queued { claimUnownedResponderChain() }
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("anchor deferred until the presentation settles queued=\(queued)")
#endif
        return false
    }

    private var presentationTransitionCoordinator: UIViewControllerTransitionCoordinator? {
        var controller = view.window?.rootViewController
        while let presented = controller?.presentedViewController {
            if presented.isBeingPresented || presented.isBeingDismissed {
                return presented.transitionCoordinator
            }
            controller = presented
        }
        return nil
    }

    /// The anchor takes key commands, never text. UIKit nevertheless treats
    /// it as a responder that needs the keyboard: when a context menu opens or
    /// a text field hands the chain back, it reloads the input views for the
    /// anchor and slides in the software keyboard with nothing to type into.
    /// That keyboard animation never reports its end, so XCUITest waited 60 s
    /// before each later action (#51 K1). An empty input view replaces the
    /// keyboard; the empty assistant item keeps the iPad shortcut bar away.
    private let emptyInputView: UIView = {
        let view = UIView(frame: .zero)
        view.isAccessibilityElement = false
        view.accessibilityElementsHidden = true
        return view
    }()

    override var inputView: UIView? { emptyInputView }

    override var inputAssistantItem: UITextInputAssistantItem {
        let item = super.inputAssistantItem
        item.leadingBarButtonGroups = []
        item.trailingBarButtonGroups = []
        return item
    }

    /// UIKit also takes the chain away without handing it to anyone:
    /// dismissing a context menu or pushing inside a sheet left no first
    /// responder at all, and Command-W then reached the system's Close Window
    /// and destroyed the scene. The claim stays a no-op while another
    /// responder owns the chain.
    override func resignFirstResponder() -> Bool {
        let resigned = super.resignFirstResponder()
        if resigned { claimUnownedResponderChain() }
        return resigned
    }

    override func loadView() {
        let view = UIView()
        view.backgroundColor = .clear
        view.accessibilityElementsHidden = true
        view.isAccessibilityElement = false
        self.view = view
    }

    override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        var unhandledPresses = presses
        for press in presses {
            guard let key = press.key,
                  handleFallbackPress(
                      key,
                      modifiers: event?.modifierFlags ?? key.modifierFlags
                  ) else { continue }
            unhandledPresses.remove(press)
        }
        guard !unhandledPresses.isEmpty else { return }
        super.pressesBegan(unhandledPresses, with: event)
    }

    /// Covers the empty Focus Voyage when iPadOS does not project scene shortcuts.
    override var keyCommands: [UIKeyCommand]? {
        guard let actions = router?.actions else { return [] }
        var commands = [
            fallbackKeyCommand(input: "t", modifiers: .command, action: #selector(newTab(_:)), title: CompanionL10n.string("browser.new_tab", fallback: "New tab")),
            fallbackKeyCommand(
                input: "l",
                modifiers: .command,
                action: #selector(presentAddress(_:)),
                title: CompanionL10n.string(
                    "browser.address.accessibility",
                    fallback: "Address and search"
                )
            ),
            // Without it the empty Focus Voyage forwards Command-W to the
            // system Close Window command, which closes the whole scene.
            fallbackKeyCommand(
                input: "w",
                modifiers: .command,
                action: #selector(closeSelectedTab(_:)),
                title: CompanionL10n.string("browser.close_tab", fallback: "Close tab")
            ),
        ]
        if actions.canToggleSidebar {
            commands.append(fallbackKeyCommand(
                input: "s",
                modifiers: [.command, .control],
                action: #selector(toggleSidebar(_:)),
                title: CompanionL10n.string(
                    "browser.sidebar.toggle",
                    fallback: "Toggle sidebar"
                )
            ))
        }
        if actions.canSwitchWorkspace {
            commands.append(contentsOf: [
                fallbackKeyCommand(
                    input: "[",
                    modifiers: [.command, .control],
                    action: #selector(previousWorkspace(_:)),
                    title: CompanionL10n.string(
                        "browser.workspace.previous",
                        fallback: "Previous workspace"
                    )
                ),
                fallbackKeyCommand(
                    input: "]",
                    modifiers: [.command, .control],
                    action: #selector(nextWorkspace(_:)),
                    title: CompanionL10n.string(
                        "browser.workspace.next",
                        fallback: "Next workspace"
                    )
                ),
            ])
        }
        if actions.canDismissTabs {
            // While this anchor owns the chain under the tab overview, the
            // overview's own SwiftUI cancel shortcut is outside it; Escape
            // and Command-Period reach the overview through here.
            commands.append(fallbackKeyCommand(
                input: UIKeyCommand.inputEscape,
                modifiers: [],
                action: #selector(dismissTabs(_:)),
                title: CompanionL10n.string("action.done", fallback: "Done")
            ))
        }
        return commands
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice(
            "controller appeared window=\(self.view.window != nil) key=\(self.view.window?.isKeyWindow == true)"
        )
#endif
        observeResponderChainTriggers()
        claimUnownedResponderChain()
    }

    override func viewDidDisappear(_ animated: Bool) {
        NotificationCenter.default.removeObserver(self)
        super.viewDidDisappear(animated)
    }

    func claimUnownedResponderChain() {
        DispatchQueue.main.async { [weak self] in
            guard let self, let window = view.window else { return }
            let existingResponder = window.ahoiFirstResponder
                ?? UIResponder.ahoiFirstResponder(in: window)
#if DEBUG
            let existingName = existingResponder.map { String(describing: type(of: $0)) } ?? "none"
            MobileBrowserCommandDiagnostics.logger.notice(
                "anchor claim key=\(window.isKeyWindow) existing=\(existingName, privacy: .public)"
            )
#endif
            guard window.isKeyWindow,
                  existingResponder == nil,
                  !isFirstResponder else { return }
            let claimed = self.becomeFirstResponder()
#if DEBUG
            MobileBrowserCommandDiagnostics.logger.notice(
                "anchor claimed=\(claimed) active=\(self.isFirstResponder)"
            )
#endif
        }
    }

    /// The moments another owner can have dropped the chain without this
    /// anchor resigning: the window becomes key, the scene returns to the
    /// foreground, or the private shield leaves.
    private func observeResponderChainTriggers() {
        NotificationCenter.default.removeObserver(self)
        guard let window = view.window else { return }
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(windowDidBecomeKey(_:)),
            name: UIWindow.didBecomeKeyNotification,
            object: window
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(responderChainMayBeUnowned(_:)),
            name: UIScene.didActivateNotification,
            object: window.windowScene
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(responderChainMayBeUnowned(_:)),
            name: .mobileBrowserResponderChainReleased,
            object: window
        )
    }

    @objc private func responderChainMayBeUnowned(_ notification: Notification) {
        claimUnownedResponderChain()
    }

    @objc private func windowDidBecomeKey(_ notification: Notification) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("window became key")
#endif
        claimUnownedResponderChain()
    }

    private func fallbackKeyCommand(
        input: String,
        modifiers: UIKeyModifierFlags,
        action: Selector,
        title: String
    ) -> UIKeyCommand {
        let command = UIKeyCommand(
            action: action,
            input: input,
            modifierFlags: modifiers,
            discoverabilityTitle: title
        )
        command.wantsPriorityOverSystemBehavior = true
        return command
    }

    private func handleFallbackPress(
        _ key: UIKey,
        modifiers rawModifiers: UIKeyModifierFlags
    ) -> Bool {
        let modifiers = rawModifiers.intersection([
            .alternate,
            .command,
            .control,
            .shift,
        ])
        let input = key.charactersIgnoringModifiers.lowercased()
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice(
            "press input=\(input, privacy: .public) eventModifiers=\(modifiers.rawValue) keyModifiers=\(key.modifierFlags.rawValue)"
        )
#endif
        switch (input, modifiers) {
        case ("t", .command): router?.actions?.newTab()
        case ("l", .command):
            router?.actions?.presentAddress()
        case ("s", [.command, .control]):
            guard router?.actions?.canToggleSidebar == true else { return false }
            router?.actions?.toggleSidebar()
        case ("[", [.command, .control]):
            guard router?.actions?.canSwitchWorkspace == true else { return false }
            router?.actions?.switchWorkspace(-1)
        case ("]", [.command, .control]):
            guard router?.actions?.canSwitchWorkspace == true else { return false }
            router?.actions?.switchWorkspace(1)
        default:
            return false
        }
        return true
    }

    @objc private func presentAddress(_ command: UIKeyCommand) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback address")
#endif
        router?.actions?.presentAddress()
    }

    @objc private func newTab(_ command: UIKeyCommand) { router?.actions?.newTab() }

    @objc private func closeSelectedTab(_ command: UIKeyCommand) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback close tab")
#endif
        router?.actions?.closeSelectedTab()
    }

    @objc private func dismissTabs(_ command: UIKeyCommand) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback dismiss tabs")
#endif
        router?.actions?.dismissTabs()
    }

    override func toggleSidebar(_ sender: Any?) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback sidebar")
#endif
        router?.actions?.toggleSidebar()
    }

    @objc private func previousWorkspace(_ command: UIKeyCommand) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback previous workspace")
#endif
        router?.actions?.switchWorkspace(-1)
    }

    @objc private func nextWorkspace(_ command: UIKeyCommand) {
#if DEBUG
        MobileBrowserCommandDiagnostics.logger.notice("fallback next workspace")
#endif
        router?.actions?.switchWorkspace(1)
    }
}

extension Notification.Name {
    /// Posted with the window as object by a responder that gives up the
    /// chain without handing it to a successor.
    static let mobileBrowserResponderChainReleased = Notification.Name(
        "app.ahoibrowser.AhoiBrowser.responder-chain-released"
    )
}

private extension UIResponder {
    private static weak var ahoiCapturedResponder: UIResponder?

    /// The first responder of any type inside `window`. The view walk below
    /// misses a view controller that owns the chain (an alert, for one), and
    /// the anchor must not take the chain from it.
    static func ahoiFirstResponder(in window: UIWindow) -> UIResponder? {
        ahoiCapturedResponder = nil
        UIApplication.shared.sendAction(
            #selector(UIResponder.ahoiCaptureResponder(_:)),
            to: nil,
            from: nil,
            for: nil
        )
        // Without a first responder UIKit starts the action somewhere else;
        // only a real owner inside this window counts.
        guard let captured = ahoiCapturedResponder,
              captured.isFirstResponder,
              sequence(first: captured, next: { $0.next }).contains(where: { $0 === window })
        else { return nil }
        return captured
    }

    @objc private func ahoiCaptureResponder(_ sender: Any?) {
        UIResponder.ahoiCapturedResponder = self
    }
}

private extension UIView {
    var ahoiFirstResponder: UIView? {
        if isFirstResponder { return self }
        for subview in subviews {
            if let responder = subview.ahoiFirstResponder { return responder }
        }
        return nil
    }
}

@MainActor
public struct MobileBrowserSceneCommands: Commands {
    @ObservedObject private var router: MobileBrowserCommandRouter

    private var actions: MobileBrowserCommandActions? {
        router.actions
    }

    public init(router: MobileBrowserCommandRouter) {
        self.router = router
    }

    public var body: some Commands {
        CommandGroup(replacing: .newItem) {
            Button(CompanionL10n.string("browser.new_tab", fallback: "New tab")) {
                actions?.newTab()
            }
            .keyboardShortcut("t", modifiers: .command)
            Button(CompanionL10n.string("browser.new_private_tab", fallback: "New private tab")) {
                actions?.newPrivateTab()
            }
            .keyboardShortcut("n", modifiers: [.command, .shift])
            Button(CompanionL10n.string("browser.undo_close_tab", fallback: "Reopen closed tab")) {
                actions?.reopenClosedTab()
            }
            .keyboardShortcut("t", modifiers: [.command, .shift])
            .disabled(actions?.canReopenClosedTab != true)
        }
        CommandGroup(after: .newItem) {
            Button(CompanionL10n.string("browser.close_tab", fallback: "Close tab")) {
                actions?.closeSelectedTab()
            }
            .keyboardShortcut("w", modifiers: .command)
            .disabled(actions == nil)
        }
        CommandMenu(CompanionL10n.string("browser.actions.page", fallback: "Page")) {
            Button(CompanionL10n.string("browser.back", fallback: "Back")) { actions?.pageCommand(.back) }
                .keyboardShortcut("[", modifiers: .command)
                .disabled(actions?.pageCommands.contains(.back) != true)
            Button(CompanionL10n.string("browser.forward", fallback: "Forward")) { actions?.pageCommand(.forward) }
                .keyboardShortcut("]", modifiers: .command)
                .disabled(actions?.pageCommands.contains(.forward) != true)
            Button(CompanionL10n.string("browser.reload", fallback: "Reload")) { actions?.pageCommand(.reload) }
                .keyboardShortcut("r", modifiers: .command)
                .disabled(actions?.pageCommands.contains(.reload) != true)
            Button(CompanionL10n.string("browser.find", fallback: "Find on Page")) { actions?.pageCommand(.find) }
                .keyboardShortcut("f", modifiers: .command)
                .disabled(actions?.pageCommands.contains(.find) != true)
        }
        CommandMenu(CompanionL10n.string("browser.tabs.title", fallback: "Tabs")) {
            Button(CompanionL10n.string(
                "browser.address.accessibility",
                fallback: "Address and search"
            )) {
#if DEBUG
                MobileBrowserCommandDiagnostics.logger.notice("command address")
#endif
                actions?.presentAddress()
            }
            .keyboardShortcut("l", modifiers: .command)
            Button(CompanionL10n.string("browser.tabs.title", fallback: "Show Tabs")) {
                actions?.presentTabs()
            }
            .keyboardShortcut("\\", modifiers: [.command, .shift])
            Divider()
            Button(CompanionL10n.string(
                "browser.tabs.previous",
                fallback: "Previous Tab"
            )) {
                actions?.switchTab(-1)
            }
            .keyboardShortcut(.tab, modifiers: [.control, .shift])
            .disabled((actions?.tabCount ?? 0) < 2)
            Button(CompanionL10n.string(
                "browser.tabs.next",
                fallback: "Next Tab"
            )) {
                actions?.switchTab(1)
            }
            .keyboardShortcut(.tab, modifiers: .control)
            .disabled((actions?.tabCount ?? 0) < 2)
            Divider()
            ForEach(1...9, id: \.self) { number in
                numberedTabButton(number)
            }
        }
        CommandMenu(CompanionL10n.string("root.workspaces", fallback: "Workspaces")) {
            Button(CompanionL10n.string(
                "browser.workspace.previous",
                fallback: "Previous workspace"
            )) {
                actions?.switchWorkspace(-1)
            }
            .keyboardShortcut("[", modifiers: [.command, .control])
            .disabled(actions?.canSwitchWorkspace != true)
            Button(CompanionL10n.string(
                "browser.workspace.next",
                fallback: "Next workspace"
            )) {
                actions?.switchWorkspace(1)
            }
            .keyboardShortcut("]", modifiers: [.command, .control])
            .disabled(actions?.canSwitchWorkspace != true)
            Divider()
            Button(CompanionL10n.string(
                "browser.sidebar.toggle",
                fallback: "Toggle sidebar"
            )) {
#if DEBUG
                MobileBrowserCommandDiagnostics.logger.notice("command sidebar")
#endif
                actions?.toggleSidebar()
            }
            .keyboardShortcut("s", modifiers: [.command, .control])
            .disabled(actions?.canToggleSidebar != true)
        }
    }

    private func numberedTabButton(_ number: Int) -> some View {
        Button(CompanionL10n.format(
            "browser.tabs.select_numbered",
            fallback: "Select Tab %d",
            number
        )) {
            actions?.selectTab(number: number)
        }
        .keyboardShortcut(
            KeyEquivalent(Character(String(number))),
            modifiers: .command
        )
        .disabled(MobileBrowserCommandTabPolicy.targetIndex(
            number: number,
            tabCount: actions?.tabCount ?? 0
        ) == nil)
    }
}
