import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

struct MobileAddressCommandSheet: View {
    /// `.sheet` is the iPhone (compact width) form sheet; `.overlay` is the
    /// content of the iPad card in `MobileAddressOverlayHost`.
    enum Chrome {
        case sheet, overlay
    }

    @Environment(\.horizontalSizeClass) private var horizontalSizeClass
    private let companionModel: CompanionAppModel
    @ObservedObject private var browser: MobileBrowserController
    @Binding private var isPresented: Bool
    @Binding private var addressText: String
    @Binding private var addressSelection: TextSelection?
    private let searchEngine: MobileSearchEngine
    private let onOpenTreeNode: (TreeNodeID) -> Void
    private let chrome: Chrome
    /// Grows with each tap outside the overlay card; every change cancels.
    private let cancelRequests: Int
    /// One presentation of the sheet; a close still waiting for the keyboard
    /// never acts on a later one.
    @State private var sheetID = UUID()

    init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        isPresented: Binding<Bool>,
        addressText: Binding<String>,
        addressSelection: Binding<TextSelection?>,
        searchEngine: MobileSearchEngine,
        chrome: Chrome = .sheet,
        cancelRequests: Int = 0,
        onOpenTreeNode: @escaping (TreeNodeID) -> Void
    ) {
        self.companionModel = companionModel
        _browser = ObservedObject(wrappedValue: browser)
        _isPresented = isPresented
        _addressText = addressText
        _addressSelection = addressSelection
        self.searchEngine = searchEngine
        self.chrome = chrome
        self.cancelRequests = cancelRequests
        self.onOpenTreeNode = onOpenTreeNode
    }

    var body: some View {
        presentedEditor
            .accessibilityAction(.escape, cancel)
            .onChange(of: cancelRequests) { _, _ in cancel() }
            .onAppear { MobileKeyboardDismissal.shared.sheetAppeared(sheetID) }
            .onDisappear { MobileKeyboardDismissal.shared.sheetDisappeared(sheetID) }
    }

    @ViewBuilder
    private var presentedEditor: some View {
        switch chrome {
        case .sheet:
            // The escape container hosts its content in a separate
            // UIHostingController and replaces that root view on every update.
            // The editor below therefore owns the field's @FocusState: a
            // FocusState bound across the hosting boundary pushed `false` back
            // into the field on the first edit, which dropped the keyboard and
            // lost the next keystroke ("ht" became "h").
            MobileHardwareEscapeContainer(onEscape: cancel) {
                editor
            }
            .presentationDetents([.medium, .large])
            .modifier(MobileAddressPresentationSizing(isRegularWidth: horizontalSizeClass == .regular))
        case .overlay:
            // The focused field consumes Escape before `onKeyPress` or a
            // `.cancelAction` shortcut in the same hosting view sees it
            // (hafen-ipad-3); the container's key command keeps it, as in
            // the sheet.
            MobileHardwareEscapeContainer(onEscape: cancel) {
                editor
            }
        }
    }

    private var editor: some View {
        MobileAddressCommandEditor(
            companionModel: companionModel,
            browser: browser,
            sheetID: sheetID,
            chrome: chrome,
            isPresented: $isPresented,
            addressText: $addressText,
            addressSelection: $addressSelection,
            searchEngine: searchEngine,
            onOpenTreeNode: onOpenTreeNode
        )
    }

    private func cancel() {
        let presented = $isPresented
        MobileKeyboardDismissal.shared.finish(
            sheet: sheetID, action: { true }, close: { presented.wrappedValue = false }, refocus: {}
        )
    }
}

/// Software keyboard visibility, and ending editing until it has hidden.
@MainActor
final class MobileKeyboardDismissal {
    static let shared = MobileKeyboardDismissal()
    private(set) var isKeyboardVisible = false
    private var observers: [NSObjectProtocol] = []
    /// Appearances per sheet: a size-class change rebuilds the sheet's
    /// content, and the new branch can appear before the old one disappears.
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

    /// While true the keyboard anchor does not take the responder chain.
    /// Whenever it takes it, UIKit reloads the input views and the keyboard
    /// placement moves; a sheet that is closing, or closed but not yet
    /// released, follows that move in a spring
    /// (`UISheetPresentationController _handleKeyboardNotification:aboutToHide:`)
    /// on views that leave the window before it ends. That spring never
    /// reported its end, and the app never reported idle again (#51 K1).
    var holdsAnchor: Bool { anchorHolder != nil || presentingSheet != nil }
    /// The sheet whose close holds the anchor back; a later sheet's close
    /// never releases it early.
    private var anchorHolder: UUID?
    /// The pending presentation; a timer of an earlier one never ends a later.
    private var presentingSheet: UUID?

    /// Called before the address sheet presents. UIKit keeps the input views
    /// of the responder that owns the chain at presentation and restores them
    /// when the sheet closes; restoring the anchor's moved the keyboard
    /// placement during the dismissal, with the same unending spring. With
    /// nobody owning the chain at presentation there is nothing to restore.
    /// The sheet's text field takes the chain once the sheet is up; a sheet
    /// that never comes up (replaced, or queued too long behind another)
    /// gives the chain back after five seconds.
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

    /// Every way out of the address editor ends editing first, then runs
    /// `action` and closes the sheet when it returns true (otherwise
    /// `refocus`). Nobody owns the responder chain while the sheet closes, so
    /// the dismissal reloads no input views, and the anchor takes the chain
    /// back once the sheet's presentation controller is gone. One close runs
    /// at a time, and nothing runs once that sheet has gone.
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
            weak var presentation = presentedSheetController(in: window)?.presentationController
            // The iPad overlay has no presentation controller; its content
            // leaves the hierarchy when the app's own transition has ended.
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

    /// Resigns the first responder and returns once the software keyboard
    /// has hidden and the presented sheet has finished moving with it, at
    /// the latest after one second each.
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

    /// Returns once the software keyboard has hidden, at the latest after
    /// one second.
    func waitForKeyboardToHide() async {
        await waitWhile(isKeyboardVisible)
    }

    private func waitWhile(_ condition: @autoclosure () -> Bool) async {
        let deadline = ContinuousClock.now.advanced(by: .seconds(1))
        while condition(), ContinuousClock.now < deadline {
            try? await Task.sleep(for: .milliseconds(30))
        }
    }

    /// The sheet's frame follows the keyboard in its own spring animation
    /// (`_handleKeyboardNotification:aboutToHide:`), which still runs when
    /// `keyboardDidHide` arrives. Checks the presented view and its wrappers
    /// up to the container, not the sheet's content (a spinner never stops).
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

private struct MobileAddressCommandEditor: View {
    @Environment(\.horizontalSizeClass) private var horizontalSizeClass
    private let companionModel: CompanionAppModel
    @ObservedObject private var browser: MobileBrowserController
    @Binding private var isPresented: Bool
    @Binding private var addressText: String
    @Binding private var addressSelection: TextSelection?
    @FocusState private var addressFieldFocused: Bool
    private let sheetID: UUID
    private let chrome: MobileAddressCommandSheet.Chrome
    private let searchEngine: MobileSearchEngine
    private let onOpenTreeNode: (TreeNodeID) -> Void

    init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        sheetID: UUID,
        chrome: MobileAddressCommandSheet.Chrome,
        isPresented: Binding<Bool>,
        addressText: Binding<String>,
        addressSelection: Binding<TextSelection?>,
        searchEngine: MobileSearchEngine,
        onOpenTreeNode: @escaping (TreeNodeID) -> Void
    ) {
        self.companionModel = companionModel
        _browser = ObservedObject(wrappedValue: browser)
        self.sheetID = sheetID
        self.chrome = chrome
        _isPresented = isPresented
        _addressText = addressText
        _addressSelection = addressSelection
        self.searchEngine = searchEngine
        self.onOpenTreeNode = onOpenTreeNode
    }

    private var title: String {
        CompanionL10n.string("browser.command.title", fallback: "Go to")
    }

    private var cancelTitle: String {
        CompanionL10n.string("action.cancel", fallback: "Cancel")
    }

    @ViewBuilder
    var body: some View {
        switch chrome {
        case .sheet:
            NavigationStack {
                content
                    .padding()
                    .navigationTitle(title)
                    .navigationBarTitleDisplayMode(.inline)
                    .toolbar {
                        ToolbarItem(placement: .cancellationAction) {
                            Button(cancelTitle) { dismissAddressEditor() }
                        }
                    }
                    .frame(
                        minWidth: horizontalSizeClass == .regular ? 620 : nil,
                        minHeight: horizontalSizeClass == .regular ? 560 : nil
                    )
            }
        case .overlay:
            VStack(spacing: 14) {
                HStack {
                    Text(title)
                        .font(.headline)
                        .accessibilityAddTraits(.isHeader)
                    Spacer()
                    Button(cancelTitle) { dismissAddressEditor() }
                        .buttonStyle(.borderless)
                        .keyboardShortcut(.cancelAction)
                        .frame(minWidth: 44, minHeight: 44)
                        .accessibilityIdentifier("browser.address.cancel")
                }
                content
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 16)
            // A handover to another presentation closes the card without
            // `finish()`; the field ends editing at once, so the successor
            // never presents while the keyboard is still leaving (#51 K1).
            .onChange(of: isPresented) { _, presented in
                if !presented { addressFieldFocused = false }
            }
        }
    }

    private var content: some View {
            VStack(spacing: 14) {
                HStack(spacing: 8) {
                    TextField(
                        CompanionL10n.string(
                            "browser.search_or_address",
                            fallback: "Search or enter address"
                        ),
                        text: $addressText,
                        selection: $addressSelection
                    )
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .keyboardType(.webSearch)
                    .submitLabel(.go)
                    .onSubmit(commitAddress)
                    .modifier(MobileAddressFieldStyle(isOverlay: chrome == .overlay))
                    .font(.title3)
                    .accessibilityIdentifier("browser.address.field")
                    .focused($addressFieldFocused)
                    .task {
                        await focusAddressFieldAfterPresentation()
                    }

                    if !addressText.isEmpty {
                        Button {
                            addressText = ""
                            addressSelection = TextSelection(
                                insertionPoint: addressText.startIndex
                            )
                            addressFieldFocused = true
                            browser.dismissError()
                        } label: {
                            Image(systemName: "xmark.circle.fill")
                                .foregroundStyle(.secondary)
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("browser.address.clear")
                        .accessibilityLabel(CompanionL10n.string(
                            "browser.clear_address",
                            fallback: "Clear address"
                        ))
                    }
                }

                if let error = browser.lastError {
                    Label(error, systemImage: "exclamationmark.triangle.fill")
                        .font(.callout)
                        .foregroundStyle(.red)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .accessibilityIdentifier("browser.error.message")
                }

                MobileAddressCommandResults(
                    companionModel: companionModel,
                    browser: browser,
                    onFinish: finish,
                    addressText: addressText,
                    searchEngine: searchEngine,
                    isOverlay: chrome == .overlay,
                    onCommit: commitAddress,
                    onActivateSearchResult: activateSearchResult
                )
            }
            .task(id: addressText) {
                let query = addressText
                try? await Task.sleep(for: .milliseconds(120))
                guard !Task.isCancelled else { return }
                await companionModel.refreshSearch(query: query)
            }
    }

    private func focusAddressFieldAfterPresentation() async {
        await Task.yield()
        guard !Task.isCancelled, isPresented else { return }
        addressFieldFocused = true
        await Task.yield()
        guard !Task.isCancelled, isPresented else { return }
        selectAllAddressText()
    }

    private func dismissAddressEditor() {
        finish { true }
    }

    /// Ends editing before `action` changes what the sheet shows, then closes
    /// it when `action` returns true, so the list never changes while the
    /// keyboard hides (#51 K1). When `action` fails the editor stays open
    /// with the keyboard back.
    private func finish(_ action: @escaping () -> Bool) {
        let presented = $isPresented
        let focus = $addressFieldFocused
        focus.wrappedValue = false
        MobileKeyboardDismissal.shared.finish(
            sheet: sheetID,
            action: action,
            close: { presented.wrappedValue = false },
            refocus: { focus.wrappedValue = true }
        )
    }

    private func selectAllAddressText() {
        addressSelection = TextSelection(range: addressText.startIndex..<addressText.endIndex)
    }

    private func commitAddress() {
        let text = addressText
        finish { navigate(to: text) }
    }

    private func navigate(to text: String) -> Bool {
        browser.navigate(text, searchTemplate: searchEngine.searchTemplate)
        return browser.lastError == nil
    }

    private func activateSearchResult(_ result: CompanionSearchResult) {
        finish { openResult(result) }
    }

    /// Opens a search result; false keeps the editor open.
    private func openResult(_ result: CompanionSearchResult) -> Bool {
        if result.kind == .bookmark {
            guard let bookmark = companionModel.snapshot.visibleBookmarks.first(where: {
                $0.id.rawValue == result.id && $0.kind == .url
            }), let url = URL(string: bookmark.url),
                (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else {
                browser.lastError = CompanionL10n.string(
                    "bookmark.unsupported.message",
                    fallback: "The address remains saved as bookmark metadata, but iPhone and iPad open only web addresses here."
                )
                return false
            }
            _ = browser.createTab(url: url)
            return true
        }
        if result.kind == .savedPage {
            onOpenTreeNode(TreeNodeID(rawValue: result.id))
            return true
        }
        if let value = result.url {
            addressText = value
            return navigate(to: value)
        }
        let workspace: Workspace?
        switch result.kind {
        case .workspace:
            workspace = companionModel.snapshot.visibleWorkspaces.first {
                $0.id.rawValue == result.id
            }
        case .folder:
            let node = companionModel.snapshot.presentedTreeNodes.first {
                $0.id.rawValue == result.id
            }
            workspace = node.flatMap { node in
                companionModel.snapshot.visibleWorkspaces.first {
                    $0.id == node.workspaceID
                }
            }
        case .savedPage, .bookmark, .remoteTab, .history:
            workspace = nil
        }
        guard let workspace else { return false }
        if let tab = browser.normalTabs
            .filter({ $0.workspaceID == workspace.id })
            .max(by: { $0.lastActiveAt < $1.lastActiveAt }) {
            browser.select(tab.id)
        } else {
            _ = browser.createTab(workspaceID: workspace.id)
        }
        return true
    }
}

/// Search results deliberately observe the companion model below the address
/// field. Publishing an async result therefore updates only this subtree and
/// cannot re-apply a stale `TextSelection` to the actively edited field.
private struct MobileAddressCommandResults: View {
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    /// Ends editing, runs the action and closes when it returns true.
    let onFinish: (@escaping () -> Bool) -> Void
    let addressText: String
    let searchEngine: MobileSearchEngine
    /// On the iPad card the list shows the card's surface and 52 pt rows.
    let isOverlay: Bool
    let onCommit: () -> Void
    let onActivateSearchResult: (CompanionSearchResult) -> Void

    var body: some View {
        let trimmedInput = addressText.trimmingCharacters(in: .whitespacesAndNewlines)
        let openTabs = browser.searchOpenTabs(addressText)

        if !trimmedInput.isEmpty || !openTabs.isEmpty || !companionModel.searchResults.isEmpty {
            List {
                if !trimmedInput.isEmpty {
                    Section {
                        Button(action: onCommit) {
                            Label {
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(CompanionL10n.format(
                                        "browser.search.navigate",
                                        fallback: "Open or search for ‘%@’",
                                        trimmedInput
                                    ))
                                    .lineLimit(2)
                                    Text(searchEngine.localizedName)
                                        .font(.caption)
                                        .foregroundStyle(.secondary)
                                }
                            } icon: {
                                Image(systemName: "arrow.right.circle.fill")
                                    .foregroundStyle(.tint)
                            }
                            .addressResultRowHitArea()
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("browser.search.navigate")
                    }
                    // The card's surface shows through its rows (dark mode).
                    .listRowBackground(isOverlay ? Color.clear : nil)
                }
                if !openTabs.isEmpty {
                    Section(CompanionL10n.string("browser.search.open_tabs", fallback: "Open Tabs")) {
                        ForEach(openTabs.prefix(6)) { tab in
                            Button {
                                onFinish { browser.select(tab.id); return true }
                            } label: {
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(tab.displayTitle).lineLimit(1)
                                    Text(tab.url ?? "")
                                        .font(.caption)
                                        .foregroundStyle(.secondary)
                                        .lineLimit(1)
                                }
                                .addressResultRowHitArea()
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    .listRowBackground(isOverlay ? Color.clear : nil)
                }
                if !companionModel.searchResults.isEmpty {
                    Section(CompanionL10n.string("browser.search.library", fallback: "Ahoi Library")) {
                        ForEach(companionModel.searchResults.prefix(8)) { result in
                            Button {
                                onActivateSearchResult(result)
                            } label: {
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(result.title).lineLimit(1)
                                    if !result.detail.isEmpty {
                                        Text(result.detail)
                                            .font(.caption)
                                            .foregroundStyle(.secondary)
                                            .lineLimit(1)
                                    }
                                }
                                .addressResultRowHitArea()
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    .listRowBackground(isOverlay ? Color.clear : nil)
                }
                Section(CompanionL10n.string(
                    "browser.search.actions",
                    fallback: "Actions"
                )) {
                    Button {
                        onFinish { _ = browser.createTab(); return true }
                    } label: {
                        Label(
                            CompanionL10n.string(
                                "browser.new_tab",
                                fallback: "New tab"
                            ),
                            systemImage: "plus"
                        )
                    }
                    Button {
                        onFinish { _ = browser.createTab(mode: .privateBrowsing); return true }
                    } label: {
                        Label(
                            CompanionL10n.string(
                                "browser.new_private_tab",
                                fallback: "New private tab"
                            ),
                            systemImage: "hand.raised"
                        )
                    }
                }
                .listRowBackground(isOverlay ? Color.clear : nil)
            }
            .listStyle(.plain)
            .modifier(MobileAddressOverlayListStyle(isOverlay: isOverlay))
        } else {
            ContentUnavailableView(
                CompanionL10n.string("browser.command.empty", fallback: "Ready to sail"),
                systemImage: "magnifyingglass",
                description: Text(CompanionL10n.string(
                    "browser.command.empty.description",
                    fallback: "Enter a website, search, workspace, tab or history item."
                ))
            )
        }
    }
}

private extension View {
    /// A plain-style button in a list reacts only inside its label. Without
    /// the full-width shape a tap right of a short result title does nothing,
    /// which leaves most of a wide iPad row dead.
    func addressResultRowHitArea() -> some View {
        frame(maxWidth: .infinity, alignment: .leading).contentShape(Rectangle())
    }
}

private struct MobileAddressPresentationSizing: ViewModifier {
    let isRegularWidth: Bool

    @ViewBuilder
    func body(content: Content) -> some View {
        if isRegularWidth {
            content.presentationSizing(.page)
        } else {
            content
        }
    }
}
