import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

struct MobileAddressCommandSheet: View {
    let companionModel: CompanionAppModel
    let browser: MobileBrowserController
    @Binding var isPresented: Bool
    let initialText: String
    let focusRequest: Int
    @Binding var expanded: Bool
    let searchEngine: MobileSearchEngine
    let cancelRequests: Int
    let actions: MobileAddressCommandActions
    @State private var sheetID = UUID()

    var body: some View {
        // Keep one hosting root through both sizes so UIKit retains the first responder.
        MobileHardwareEscapeContainer(onEscape: cancel) {
            MobileAddressCommandEditor(
                companionModel: companionModel, browser: browser,
                sheetID: sheetID, expanded: $expanded, isPresented: $isPresented,
                initialText: initialText, focusRequest: focusRequest, searchEngine: searchEngine, actions: actions
            )
        }
        .accessibilityAction(.escape, cancel)
        .onChange(of: cancelRequests) { _, _ in cancel() }
        .onAppear { MobileKeyboardDismissal.shared.sheetAppeared(sheetID) }
        .onDisappear { MobileKeyboardDismissal.shared.sheetDisappeared(sheetID) }
    }

    private func cancel() {
        let presented = $isPresented
        MobileKeyboardDismissal.shared.finish(
            sheet: sheetID, action: { true }, close: { presented.wrappedValue = false }, refocus: {}
        )
    }
}

struct MobileAddressCommandEditor: View {
    let companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @Binding private var isPresented: Bool
    // Edits stay inside this presentation. Never invalidate the browser or
    // recreate the UIKit hosting controller in response to a keystroke.
    @State var addressText: String
    @State private var addressSelection: TextSelection?
    @Binding private var expanded: Bool
    @State private var recentTabs: [MobileCommandTabMatch] = []
    @State private var preferences: [String: Bool] = [:]
    @State private var scope = MobileCommandScope.all
    @State private var selectedItem: String?
    @State private var hits: [CompanionSearchResult] = []
    @State private var completedQuery: String?
    @State private var homepages = MobileCommandHomepage([])
    @State var currencyCache = MobileCommandCurrencyCache()
    @State var currencyRates: MobileCommandCurrencySnapshot?
    @FocusState private var addressFieldFocused: Bool
    private let sheetID: UUID
    private let focusRequest: Int
    private let searchEngine: MobileSearchEngine
    let actions: MobileAddressCommandActions

    init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        sheetID: UUID,
        expanded: Binding<Bool>,
        isPresented: Binding<Bool>,
        initialText: String,
        focusRequest: Int,
        searchEngine: MobileSearchEngine,
        actions: MobileAddressCommandActions
    ) {
        self.companionModel = companionModel
        _browser = ObservedObject(wrappedValue: browser)
        self.sheetID = sheetID
        self.focusRequest = focusRequest
        _expanded = expanded
        _isPresented = isPresented
        _addressText = State(initialValue: initialText)
        self.searchEngine = searchEngine
        self.actions = actions
    }

    var body: some View {
        VStack(spacing: 6) {
            HStack(spacing: 2) {
                addressField
                Button { expanded.toggle() } label: {
                    Image(systemName: expanded ? "arrow.down.right.and.arrow.up.left" : "arrow.up.left.and.arrow.down.right")
                        .frame(width: 44, height: 44).contentShape(Rectangle())
                }
                .accessibilityLabel(expanded
                    ? CompanionL10n.string("browser.command.collapse", fallback: "Minimize")
                    : CompanionL10n.string("browser.command.expand", fallback: "Maximize"))
                .accessibilityIdentifier("browser.address.resize")
                Button { dismissAddressEditor() } label: {
                    Image(systemName: "xmark").frame(width: 44, height: 44).contentShape(Rectangle())
                }
                .accessibilityLabel(CompanionL10n.string("action.cancel", fallback: "Cancel"))
                .accessibilityIdentifier("browser.address.cancel")
                .keyboardShortcut(.cancelAction)
            }
            .buttonStyle(.plain)
            .foregroundStyle(MobileBrowserChromeTheme.lagoon)
            results
        }
        .padding(12)
        .tint(MobileBrowserChromeTheme.lagoon)
        .onChange(of: isPresented) { _, presented in
            if !presented { addressFieldFocused = false }
        }
        .onChange(of: browser.tabs, initial: true) { _, tabs in
            recentTabs = tabs.sorted { $0.lastActiveAt > $1.lastActiveAt }.compactMap(MobileCommandTabMatch.init)
        }
        .onChange(of: addressText) { _, _ in selectedItem = nil }
        .onAppear {
            currencyRates = currencyCache.snapshot
            for name in ["calculator_enabled", "bangs_enabled", "new_document_shortcuts_enabled", "search_first"] {
                preferences[name] = setting(name, default: name != "search_first")
            }
        }
        .onChange(of: allowsLibrary, initial: true) { _, allowed in
            hits = []
            completedQuery = nil
            homepages = MobileCommandHomepage([])
            guard allowed else { return }
            // Bound synchronous prefix matching during a keystroke. Never include remote tabs.
            let snapshot = companionModel.snapshot
            var candidates = browser.normalTabs.filter { !browser.isSeparatedWorkspace($0.workspaceID) }
                .sorted { $0.lastActiveAt > $1.lastActiveAt }.prefix(64).compactMap(\.url)
            candidates += snapshot.visibleHistory.prefix(150).map(\.url)
            candidates += snapshot.presentedTreeNodes.prefix(80).compactMap(\.url)
            candidates += snapshot.visibleBookmarks.prefix(60).map(\.url)
            homepages = MobileCommandHomepage(candidates)
        }
        .task(id: searchesLibrary ? addressText : nil) {
            guard searchesLibrary else { return }
            let query = addressText
            do {
                try await Task.sleep(for: .milliseconds(150))
                let results = try await companionModel.repository.search(query)
                guard !Task.isCancelled, query == addressText, searchesLibrary else { return }
                hits = results
                completedQuery = query
            } catch {
                guard !Task.isCancelled else { return }
                browser.lastError = CompanionL10n.string("browser.command.failed", fallback: "Library search failed.")
            }
        }
    }

    private var searchesLibrary: Bool { allowsLibrary && (scope == .all || scope == .library) }

    private var addressField: some View {
        HStack(spacing: 10) {
            Image(systemName: isPrivateCommand ? "lock.fill" : "magnifyingglass")
                .foregroundStyle(MobileBrowserChromeTheme.lagoon)
                .accessibilityHidden(true)
            TextField(
                CompanionL10n.string("browser.search_or_address", fallback: "Search or address"),
                text: $addressText,
                selection: $addressSelection
            )
            .textInputAutocapitalization(.never)
            .autocorrectionDisabled()
            .keyboardType(.webSearch)
            .submitLabel(.go)
            .onSubmit(commitAddress)
            .onKeyPress(keys: [.return, KeyEquivalent("\n")], phases: .down) { press in
                guard press.modifiers.isEmpty, selectedItem != nil else { return .ignored }
                commitAddress()
                return .handled
            }
            .onKeyPress(.tab) { moveSelection(1, skippingInput: true) }
            .onKeyPress(.downArrow) { moveSelection(1) }
            .onKeyPress(.upArrow) { moveSelection(-1) }
            .textFieldStyle(.plain)
            .font(.title3.weight(.medium))
            .foregroundStyle(.primary)
            .accessibilityIdentifier("browser.address.field")
            .focused($addressFieldFocused)
            .task(id: focusRequest) { await focusAddressFieldAfterPresentation() }

            if !addressText.isEmpty {
                Button {
                    addressText = ""
                    addressSelection = TextSelection(insertionPoint: addressText.startIndex)
                    addressFieldFocused = true
                    browser.dismissError()
                } label: {
                    Image(systemName: "xmark.circle.fill")
                        .font(.title3)
                        .foregroundStyle(.secondary).frame(width: 44, height: 44).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityIdentifier("browser.address.clear")
                .accessibilityLabel(CompanionL10n.string(
                    "browser.clear_address", fallback: "Clear address"
                ))
            }
        }
        .modifier(MobileAddressFieldStyle(focused: addressFieldFocused))
    }

    private var results: some View {
        // A single layout root owns the field inset and toolbar even when
        // validation adds an error above the results.
        VStack(spacing: 8) {
            if let error = browser.lastError {
                Label(error, systemImage: "exclamationmark.triangle.fill")
                    .font(.callout)
                    .foregroundStyle(.red)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .accessibilityIdentifier("browser.error.message")
            }

            MobileAddressCommandResults(
                scope: $scope, selection: $selectedItem, items: commands, query: addressText,
                allowsLibrary: allowsLibrary, expanded: expanded, onInput: insertExternalInput
            )
            .scrollDismissesKeyboard(.interactively)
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

    /// Ends editing before a closing action; a failed action restores focus.
    func finish(_ action: @escaping () -> Bool) {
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

    var allowsLibrary: Bool {
        !isPrivateCommand && !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID)
    }

    var isPrivateCommand: Bool { actions.isPrivateDestination() }

    private func enabled(_ name: String, default fallback: Bool = true) -> Bool {
        preferences[name] ?? setting(name, default: fallback)
    }

    private func setting(_ name: String, default fallback: Bool) -> Bool {
        let key = "ahoi.command_bar." + name
        guard let record = companionModel.snapshot.productRecords.permittedSettings.first(where: {
            $0.settingID == key && CompanionBrowserSettingCatalog.isPortable($0)
        }), companionModel.isBrowserSettingsSyncEnabled ||
            record.version.fieldVersions["value_json"]?.nodeID == companionModel.repository.localDeviceID
        else { return fallback }
        return (try? JSONDecoder().decode(Bool.self, from: Data(record.valueJSON.utf8))) ?? fallback
    }

    private func primaryCommand(for term: String) -> MobileCommandItem? {
        let german = Bundle.main.preferredLocalizations.first?.hasPrefix("de") == true
        let key = "browser.search.navigate"
        if enabled("calculator_enabled"), let value = MobileCommandCalculator.answer(term, german: german) {
            return .init(key, .all, value, "equal.circle",
                         CompanionL10n.string("browser.command.copy", fallback: "Copy result")) {
                finish {
                    UIPasteboard.general.setItems([["public.utf8-plain-text": value]], options: [.localOnly: true])
                    return true
                }
            }
        }
        let resolution = MobileCommandInput.resolve(
            term, german: german, bangs: enabled("bangs_enabled"),
            documents: enabled("new_document_shortcuts_enabled"), currency: currencyRates
        )
        switch resolution {
        case .directive(let directive):
            guard !isPrivateCommand else { return nil }
            return directiveCommand(directive)
        case .shortcut(let title, let provider, let url):
            guard !isPrivateCommand else { return nil }
            return .init(key, .all, title, "arrow.up.right.circle", provider) {
                finish { navigate(to: url.absoluteString) }
            }
        case .conversion(let result):
            let detail = result.isCurrency ? CompanionL10n.format(
                "browser.command.currency.rate_date", fallback: "ECB reference rate · %@", currencyRates?.date ?? ""
            ) : CompanionL10n.string("browser.command.conversion", fallback: "Conversion")
            return .init(key, .all, result.display, "arrow.left.arrow.right.circle", detail) {
                finish {
                    UIPasteboard.general.setItems([["public.utf8-plain-text": result.display]], options: [.localOnly: true])
                    return true
                }
            }
        case .none: break
        }
        guard allowsLibrary, !enabled("search_first", default: false),
              let home = homepages.match(addressText) else { return nil }
        return .init(key, .all, home.host ?? home.absoluteString, "globe",
                     CompanionL10n.string("browser.command.home", fallback: "Home page")) {
            finish { navigate(to: home.absoluteString) }
        }
    }

    private func searchRow(_ term: String, primary: Bool) -> MobileCommandItem {
        let title = CompanionL10n.format("browser.command.search", fallback: "Search for ‘%@’", term)
        return .init(primary ? "browser.search.navigate" : "browser.command.search",
                     .all, title, "magnifyingglass", searchEngine.localizedName) {
            finish {
                guard let url = try? MobileBrowserInputRouter.searchURL(term, searchTemplate: searchEngine.searchTemplate) else {
                    browser.lastError = CompanionL10n.string("browser.error.invalid_address", fallback: "Enter a valid address or search term.")
                    return false
                }
                return navigate(to: url.absoluteString)
            }
        }
    }

    private var commands: [MobileCommandItem] {
        let term = addressText.trimmingCharacters(in: .whitespacesAndNewlines)
        let selected = browser.selectedTab
        var rows: [MobileCommandItem] = []
        if scope == .all && !term.isEmpty {
            if let primary = primaryCommand(for: term) {
                rows.append(primary)
                if !isPrivateCommand, currencyRates != nil, MobileCommandConversion.requestsCurrencyRates(term) {
                    rows.append(currencyRefreshRow())
                }
                if !isPrivateCommand, !term.lowercased().hasSuffix(".new") { rows.append(searchRow(term, primary: false)) }
            } else {
                if !isPrivateCommand, MobileCommandConversion.requestsCurrencyRates(term), currencyRates == nil {
                    rows.append(currencyRefreshRow())
                }
                let prefer = enabled("search_first", default: false) && MobileBrowserInputRouter.prefersSearch(term)
                if isPrivateCommand {
                    rows.append(.init("browser.search.navigate", .all, term, "lock", searchEngine.localizedName) {
                        finish { navigate(to: term) }
                    })
                } else {
                    if prefer { rows.append(searchRow(term, primary: true)) }
                    let direct = CompanionL10n.format("browser.search.navigate", fallback: "Open or search for ‘%@’", term)
                    rows.append(.init(prefer ? "browser.command.direct" : "browser.search.navigate", .all,
                                      prefer ? term : direct, "arrow.up.right.circle", prefer ? "" : searchEngine.localizedName) {
                        finish { navigate(to: term) }
                    })
                }
            }
        }
        if scope == .all || scope == .tabs {
            let privateMode = isPrivateCommand
            let shared = allowsLibrary
            let folded = MobileCommandTabMatch.fold(term)
            var count = 0
            for tab in recentTabs {
                guard tab.mode == (privateMode ? .privateBrowsing : .normal),
                      tab.id != selected?.id || !term.isEmpty, tab.matches(folded) else { continue }
                if !privateMode {
                    guard shared ? !browser.isSeparatedWorkspace(tab.workspaceID)
                        : tab.workspaceID == selected?.workspaceID else { continue }
                }
                let id = tab.id
                rows.append(.init("browser.command.tab." + id.uuidString, .tabs, tab.title,
                                  "rectangle.on.rectangle", tab.url) {
                    finish {
                        guard browser.tabs.contains(where: { $0.id == id && $0.mode == tab.mode }) else { return false }
                        browser.select(id)
                        return true
                    }
                })
                count += 1
                if scope == .all && count == 6 { break }
            }
        }
        if allowsLibrary && (scope == .all || scope == .library) && completedQuery == addressText {
            // The all view favors switching over reopening. Library keeps
            // distinct destinations such as saved pages and remote tabs.
            var seen = Set(rows.filter { $0.scope == .tabs }.map(\.detail))
            let results = hits.filter { result in
                guard !result.title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else { return false }
                switch result.kind {
                case .folder, .workspace: return true
                default:
                    guard let url = result.url, !url.isEmpty else { return false }
                    return scope == .library || seen.insert(url).inserted
                }
            }
            for result in results.prefix(scope == .all ? 8 : results.count) {
                let key = "browser.command." + result.kind.rawValue + "." + result.id.uuidString
                let detail = result.url ?? result.detail
                rows.append(.init(key, .library, result.title, result.systemImage,
                                  result.url == nil && detail == result.title ? "" : detail) { activateSearchResult(result) })
            }
        }
        if scope == .all || scope == .actions {
            func add(_ id: String, _ key: String, _ label: String, _ symbol: String, _ action: @escaping () -> Void) {
                let title = CompanionL10n.string(key, fallback: label)
                guard term.isEmpty || title.localizedStandardContains(term) || label.localizedStandardContains(term)
                else { return }
                rows.append(.init("browser.command." + id, .actions, title, symbol) {
                    finish { action(); return true }
                })
            }
            func addNewTab(_ id: String, _ key: String, _ label: String, _ symbol: String, _ mode: MobileBrowsingMode) {
                let title = CompanionL10n.string(key, fallback: label)
                guard term.isEmpty || title.localizedStandardContains(term) || label.localizedStandardContains(term) else { return }
                rows.append(.init("browser.command." + id, .actions, title, symbol) {
                    actions.prepareNewTab(mode)
                    scope = .all
                    addressText = ""
                    addressSelection = TextSelection(insertionPoint: addressText.startIndex)
                    selectedItem = nil
                    addressFieldFocused = true
                })
            }
            addNewTab("new", "browser.new_tab", "New tab", "plus", .normal)
            addNewTab("private", "browser.new_private_tab", "New private tab", "hand.raised", .privateBrowsing)
            if allowsLibrary {
                add("library", "library.title", "Library", "book") { actions.present(.library) }
                add("history", "browser.history.title", "History", "clock") { actions.present(.history) }
            }
            add("downloads", "browser.downloads", "Downloads", "arrow.down.circle") { actions.present(.downloads) }
            add("settings", "settings.title", "Settings", "gearshape") { actions.present(.settings) }
        }
        return rows
    }

    private func moveSelection(_ delta: Int, skippingInput: Bool = false) -> KeyPress.Result {
        let choices = commands.filter { !skippingInput || $0.scope != .all }
        guard !choices.isEmpty else { return .ignored }
        let current = choices.firstIndex { $0.id == selectedItem }
        let start = delta > 0 && choices[0].scope != .all ? -1 : 0
        selectedItem = choices[((current ?? start) + delta + choices.count) % choices.count].id
        return .handled
    }

    private func commitAddress() {
        let items = commands
        if let selectedItem {
            items.first { $0.id == selectedItem }?.action()
        } else if items.first?.id == "browser.command.currency.refresh" {
            // Fetches require the visible, explicit button; Return never starts a request.
            return
        } else if scope != .all || !addressText.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            items.first?.action()
        }
    }

    private func insertExternalInput(_ input: String) {
        addressText = input
        addressSelection = TextSelection(insertionPoint: addressText.endIndex)
        selectedItem = nil
        browser.dismissError()
        addressFieldFocused = true
    }

    private func activateSearchResult(_ result: CompanionSearchResult) {
        finish { allowsLibrary && openResult(result) }
    }

}

private extension CompanionSearchResult {
    var systemImage: String {
        switch kind {
        case .bookmark: "bookmark"
        case .savedPage: "bookmark.fill"
        case .workspace: "square.stack.3d.up"
        case .folder: "folder"
        case .remoteTab: "laptopcomputer"
        case .history: "clock"
        }
    }
}
