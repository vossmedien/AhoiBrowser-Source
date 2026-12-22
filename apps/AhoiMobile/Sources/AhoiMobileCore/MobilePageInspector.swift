import Foundation
import Observation
import SwiftUI
import WebKit

/// Local, per-site page tools. It deliberately stores only an origin, a
/// structural selector and a one-way fingerprint; page text never leaves the
/// isolated WebKit content world.
@MainActor
@Observable
final class MobilePageInspector {
    struct Baseline: Codable, Equatable, Identifiable {
        let id: UUID
        let origin: String
        /// Hash of path plus query. The URL itself is never persisted.
        let documentHash: String
        let selector: String
        let fingerprint: String
        let createdAt: Date
    }

    enum SelectionState: Equatable {
        case idle
        case unavailable
        case saved
        case changed
    }

    static let contentWorld = WKContentWorld.world(name: "AhoiBrowser.PageInspector")
    /// The browser controller and its sheet must share this instance so a
    /// revisit can become a visible, in-app notification.
    static let shared = MobilePageInspector()
    private static let storageKey = "AhoiMobile.Device.PageInspector.v3"
    private static let maximumBaselines = 24
    private static let maximumRulesPerOrigin = 12

    private struct StoredState: Codable {
        var baselines: [Baseline] = []
        var hiddenSelectorsByOrigin: [String: [String]] = [:]
    }

    private let defaults: UserDefaults
    private var state: StoredState
    var selectionState: SelectionState = .idle
    private(set) var changedBaselines: Set<UUID> = []
    private(set) var revisitChanges: [Baseline] = []

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        state = Self.readState(from: defaults)
    }

    var baselines: [Baseline] { state.baselines.sorted { $0.createdAt > $1.createdAt } }

    func baselines(for origin: String?) -> [Baseline] {
        guard let origin = Self.canonicalStoredOrigin(origin) else { return [] }
        return baselines.filter { $0.origin == origin }
    }

    /// Captures the user's current selection. Private tabs intentionally do
    /// nothing: no selector, hash or setting survives or is evaluated there.
    func rememberSelection(on page: WebPage, isPrivate: Bool) async {
        guard !isPrivate, let origin = Self.origin(of: page.url),
              let snapshot = await selectedSnapshot(on: page, origin: origin), Self.origin(of: page.url) == origin else {
            selectionState = .unavailable
            return
        }
        let baseline = Baseline(
            id: UUID(), origin: origin, documentHash: snapshot.documentHash, selector: snapshot.selector,
            fingerprint: snapshot.fingerprint, createdAt: .now
        )
        state.baselines.removeAll {
            $0.origin == origin && $0.documentHash == snapshot.documentHash && $0.selector == snapshot.selector
        }
        state.baselines.insert(baseline, at: 0)
        state.baselines = Array(state.baselines.prefix(Self.maximumBaselines))
        persist()
        selectionState = .saved
    }

    /// Compares a current selected region with a prior saved region on the
    /// same site. It never exposes either region's contents to Swift.
    func compareSelection(on page: WebPage, isPrivate: Bool) async {
        guard !isPrivate, let origin = Self.origin(of: page.url),
              let snapshot = await selectedSnapshot(on: page, origin: origin), Self.origin(of: page.url) == origin,
              let baseline = state.baselines.first(where: {
                  $0.origin == origin && $0.documentHash == snapshot.documentHash && $0.selector == snapshot.selector
              })
        else {
            selectionState = .unavailable
            return
        }
        if baseline.fingerprint == snapshot.fingerprint {
            changedBaselines.remove(baseline.id)
            selectionState = .saved
        } else {
            changedBaselines.insert(baseline.id)
            selectionState = .changed
        }
    }

    func hideSelection(on page: WebPage, isPrivate: Bool) async {
        guard !isPrivate, let origin = Self.origin(of: page.url),
              let snapshot = await selectedSnapshot(on: page, origin: origin), Self.origin(of: page.url) == origin else {
            selectionState = .unavailable
            return
        }
        var selectors = state.hiddenSelectorsByOrigin[origin] ?? []
        guard !selectors.contains(snapshot.selector), selectors.count < Self.maximumRulesPerOrigin else {
            selectionState = .unavailable
            return
        }
        selectors.append(snapshot.selector)
        state.hiddenSelectorsByOrigin[origin] = selectors
        persist()
        await applyHiddenSelectors(on: page, selectors: selectors, expectedOrigin: origin)
        selectionState = .saved
    }

    func undoLastHide(on page: WebPage, isPrivate: Bool) async {
        guard !isPrivate, let origin = Self.origin(of: page.url), let lastSelector = state.hiddenSelectorsByOrigin[origin]?.last else {
            return
        }
        var selectors = state.hiddenSelectorsByOrigin[origin] ?? []
        selectors.removeAll { $0 == lastSelector }
        if selectors.isEmpty { state.hiddenSelectorsByOrigin.removeValue(forKey: origin) }
        else { state.hiddenSelectorsByOrigin[origin] = selectors }
        persist()
        await applyHiddenSelectors(on: page, selectors: selectors, expectedOrigin: origin)
    }

    /// Call after the owning tab receives `.finished`. This reapplies local
    /// hide rules and reports a hash difference for tracked regions on revisit.
    func handleFinishedNavigation(on page: WebPage, isPrivate: Bool) async {
        revisitChanges = []
        guard !isPrivate, let origin = Self.origin(of: page.url) else { return }
        if let selectors = state.hiddenSelectorsByOrigin[origin], !selectors.isEmpty {
            await applyHiddenSelectors(on: page, selectors: selectors, expectedOrigin: origin)
        }
        var changed: [Baseline] = []
        for baseline in state.baselines where baseline.origin == origin {
            guard Self.origin(of: page.url) == origin else { return }
            let current = await snapshot(on: page, selector: baseline.selector, origin: origin)
            guard Self.origin(of: page.url) == origin, state.baselines.contains(baseline) else { return }
            guard current?.documentHash == baseline.documentHash else {
                // A different path/query is not a changed revisit of this
                // document; do not leave an old warning visible there.
                changedBaselines.remove(baseline.id)
                continue
            }
            if current?.fingerprint != baseline.fingerprint {
                changedBaselines.insert(baseline.id)
                changed.append(baseline)
            } else {
                changedBaselines.remove(baseline.id)
            }
        }
        revisitChanges = changed
        selectionState = changed.isEmpty ? .idle : .changed
    }

    func forget(_ baseline: Baseline) {
        state.baselines.removeAll { $0.id == baseline.id }
        changedBaselines.remove(baseline.id)
        persist()
    }

    /// Deletes every local rule and fingerprint. Passing the current page also
    /// removes already-injected hiding CSS from that document.
    func clearAllLocalData(on page: WebPage? = nil) async {
        state = StoredState()
        changedBaselines.removeAll()
        revisitChanges = []
        selectionState = .idle
        defaults.removeObject(forKey: Self.storageKey)
        if let page, let origin = Self.origin(of: page.url) {
            await applyHiddenSelectors(on: page, selectors: [], expectedOrigin: origin)
        }
    }

    static func canonicalOrigin(_ value: String?) -> String? {
        guard let value, let components = URLComponents(string: value),
              let scheme = components.scheme?.lowercased(), scheme == "https" || scheme == "http",
              let host = components.host?.lowercased(), !host.isEmpty,
              components.user == nil, components.password == nil,
              host.utf8.count <= 253,
              host.unicodeScalars.allSatisfy({ !CharacterSet.controlCharacters.contains($0) }) else {
            return nil
        }
        let renderedHost = host.contains(":") ? "[\(host)]" : host
        let port = components.port
        let includePort = port != nil && !((scheme == "https" && port == 443) || (scheme == "http" && port == 80))
        return "\(scheme)://\(renderedHost)\(includePort ? ":\(port!)" : "")"
    }

    private struct Snapshot {
        let selector: String
        let fingerprint: String
        let documentHash: String
    }

    private func selectedSnapshot(on page: WebPage, origin: String) async -> Snapshot? {
        guard let value = try? await page.callJavaScript(
            Self.selectionScript, arguments: ["origin": origin], contentWorld: Self.contentWorld
        ),
              let result = value as? [String: Any],
              let selector = result["selector"] as? String,
              let fingerprint = result["fingerprint"] as? String,
              let documentHash = result["documentHash"] as? String,
              Self.isSafeSelector(selector), Self.isSafeFingerprint(fingerprint),
              Self.isSafeFingerprint(documentHash) else { return nil }
        return Snapshot(selector: selector, fingerprint: fingerprint, documentHash: documentHash)
    }

    private func snapshot(on page: WebPage, selector: String, origin: String) async -> Snapshot? {
        guard Self.isSafeSelector(selector),
              let value = try? await page.callJavaScript(
                Self.snapshotScript, arguments: ["selector": selector, "origin": origin], contentWorld: Self.contentWorld
              ), let result = value as? [String: Any],
              let fingerprint = result["fingerprint"] as? String,
              let documentHash = result["documentHash"] as? String,
              Self.isSafeFingerprint(fingerprint), Self.isSafeFingerprint(documentHash) else { return nil }
        return Snapshot(selector: selector, fingerprint: fingerprint, documentHash: documentHash)
    }

    private func applyHiddenSelectors(on page: WebPage, selectors: [String], expectedOrigin: String) async {
        let safeSelectors = selectors.filter(Self.isSafeSelector)
        _ = try? await page.callJavaScript(
            Self.applyHideScript,
            arguments: ["selectors": safeSelectors, "origin": expectedOrigin], contentWorld: Self.contentWorld
        )
    }

    private func persist() {
        guard let data = try? JSONEncoder().encode(state) else { return }
        defaults.set(data, forKey: Self.storageKey)
    }

    private static func readState(from defaults: UserDefaults) -> StoredState {
        guard let data = defaults.data(forKey: storageKey),
              let stored = try? JSONDecoder().decode(StoredState.self, from: data) else { return StoredState() }
        return StoredState(
            baselines: Array(stored.baselines.filter {
                canonicalStoredOrigin($0.origin) == $0.origin && isSafeSelector($0.selector) &&
                    isSafeFingerprint($0.fingerprint) && isSafeFingerprint($0.documentHash)
            }.prefix(maximumBaselines)),
            hiddenSelectorsByOrigin: stored.hiddenSelectorsByOrigin.reduce(into: [:]) { result, entry in
                guard canonicalStoredOrigin(entry.key) == entry.key else { return }
                let selectors = Array(entry.value.filter(isSafeSelector).prefix(maximumRulesPerOrigin))
                if !selectors.isEmpty { result[entry.key] = selectors }
            }
        )
    }

    private static func origin(of url: URL?) -> String? { canonicalOrigin(url?.absoluteString) }

    private static func canonicalStoredOrigin(_ value: String?) -> String? {
        canonicalOrigin(value)
    }

    private static func isSafeSelector(_ value: String) -> Bool {
        value.hasPrefix("body > ") && !value.isEmpty && value.utf8.count <= 512 && value.allSatisfy {
            $0.isASCII && ($0.isLetter || $0.isNumber || " >:()-".contains($0))
        }
    }

    private static func isSafeFingerprint(_ value: String) -> Bool {
        value.count == 16 && value.allSatisfy { $0.isHexDigit }
    }

    /// The scripts run only in Ahoi's isolated world. They return a structural
    /// path and bounded local hashes, never text, URLs, attributes or form data.
    private static let selectionScript = #"""
    return (() => {
      const bad = 'input,textarea,select,option,[contenteditable],[type="password"]';
      if (typeof origin !== 'string' || location.origin !== origin) return null;
      const selection = window.getSelection();
      if (!selection || selection.rangeCount !== 1 || selection.isCollapsed) return null;
      let node = selection.getRangeAt(0).commonAncestorContainer;
      const element = node.nodeType === Node.ELEMENT_NODE ? node : node.parentElement;
      if (!element || element.closest(bad) || element.querySelector(bad)) return null;
      const rect = element.getBoundingClientRect();
      if (element === document.body || element === document.documentElement || rect.height > innerHeight * .8) return null;
      const selector = (el) => {
        const parts = [];
        while (el && el.nodeType === Node.ELEMENT_NODE && el !== document.body) {
          let index = 1, sibling = el;
          while ((sibling = sibling.previousElementSibling)) if (sibling.tagName === el.tagName) index++;
          parts.unshift(el.tagName.toLowerCase() + ':nth-of-type(' + index + ')');
          el = el.parentElement;
        }
        if (el !== document.body) return '';
        parts.unshift('body');
        const path = parts.join(' > ');
        return document.querySelectorAll(path).length === 1 && document.querySelector(path) === element ? path : '';
      };
      const hash = (text) => { let h = 2166136261; for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619); return ('0000000000000000' + (h >>> 0).toString(16)).slice(-16); };
      const path = selector(element), text = (element.textContent || '').slice(0, 16384);
      return path && text ? { selector: path, fingerprint: hash(text), documentHash: hash(location.pathname + location.search) } : null;
    })()
    """#

    private static let snapshotScript = #"""
    return (() => {
      const bad = 'input,textarea,select,option,[contenteditable],[type="password"]';
      if (typeof origin !== 'string' || location.origin !== origin || typeof selector !== 'string' || !/^body > [a-z0-9 >:()\-]+$/.test(selector)) return null;
      const matches = document.querySelectorAll(selector);
      if (matches.length !== 1) return null;
      const element = matches[0];
      if (!element || element.closest(bad) || element.querySelector(bad)) return null;
      const text = (element.textContent || '').slice(0, 16384);
      if (!text) return null;
      let h = 2166136261; for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619);
      const documentHash = (() => { const value = location.pathname + location.search; let hash = 2166136261; for (let i = 0; i < value.length; i++) hash = Math.imul(hash ^ value.charCodeAt(i), 16777619); return ('0000000000000000' + (hash >>> 0).toString(16)).slice(-16); })();
      return { fingerprint: ('0000000000000000' + (h >>> 0).toString(16)).slice(-16), documentHash };
    })()
    """#

    private static let applyHideScript = #"""
    return (() => {
      if (typeof origin !== 'string' || location.origin !== origin || !Array.isArray(selectors)) return false;
      if (!selectors.every((value) => typeof value === 'string' && /^body > [a-z0-9 >:()\-]+$/.test(value))) return false;
      let style = document.querySelector('style[data-ahoi-page-inspector]');
      if (!style) { style = document.createElement('style'); style.dataset.ahoiPageInspector = '1'; document.documentElement.append(style); }
      style.textContent = selectors.map((selector) => selector + '{display:none!important}').join('\n');
      return true;
    })()
    """#
}

struct MobilePageInspectorView: View {
    let page: WebPage
    let isPrivate: Bool
    @State private var inspector = MobilePageInspector.shared

    init(page: WebPage, isPrivate: Bool = false) {
        self.page = page
        self.isPrivate = isPrivate
    }

    var body: some View {
        Form {
            if isPrivate {
                ContentUnavailableView(
                    CompanionL10n.string("page_inspector.private.title", fallback: "Unavailable in Private Browsing"),
                    systemImage: "eye.slash",
                    description: Text(CompanionL10n.string("page_inspector.private.body", fallback: "Page tools do not inspect or retain private pages."))
                )
            } else {
                Section {
                    Text(CompanionL10n.string("guide.inspect.detail", fallback: "Select text on a page, then open the page tools to compare or hide its section. You can undo hiding there."))
                        .font(.subheadline).foregroundStyle(.secondary)
                    switch inspector.selectionState {
                    case .idle: EmptyView()
                    case .unavailable:
                        Text(CompanionL10n.string("page_inspector.none", fallback: "Select a suitable passage first. For comparison, save it once."))
                    case .saved: Label(CompanionL10n.string("page_inspector.saved", fallback: "Saved"), systemImage: "checkmark.circle")
                    case .changed: Label(CompanionL10n.string("page_inspector.changed", fallback: "Changed"), systemImage: "arrow.triangle.2.circlepath")
                    }
                    Button { Task { await inspector.rememberSelection(on: page, isPrivate: false) } } label: {
                        Label(CompanionL10n.string("page_inspector.remember", fallback: "Track selected region"), systemImage: "bookmark")
                    }
                    Button { Task { await inspector.compareSelection(on: page, isPrivate: false) } } label: {
                        Label(CompanionL10n.string("page_inspector.compare", fallback: "Compare selection"), systemImage: "rectangle.2.swap")
                    }
                    Button { Task { await inspector.hideSelection(on: page, isPrivate: false) } } label: {
                        Label(CompanionL10n.string("page_inspector.hide", fallback: "Hide selected element"), systemImage: "eye.slash")
                    }
                    Button { Task { await inspector.undoLastHide(on: page, isPrivate: false) } } label: {
                        Label(CompanionL10n.string("page_inspector.undo", fallback: "Undo hide"), systemImage: "arrow.uturn.backward")
                    }
                }
                if let origin = MobilePageInspector.canonicalOrigin(page.url?.absoluteString) {
                    Section(CompanionL10n.string("page_inspector.tracked", fallback: "Tracked on this site")) {
                        ForEach(inspector.baselines(for: origin)) { baseline in
                            HStack {
                                Label(
                                    inspector.changedBaselines.contains(baseline.id)
                                        ? CompanionL10n.string("page_inspector.changed", fallback: "Changed")
                                        : CompanionL10n.string("page_inspector.saved", fallback: "Saved"),
                                    systemImage: inspector.changedBaselines.contains(baseline.id) ? "arrow.triangle.2.circlepath" : "checkmark.circle"
                                )
                                Spacer()
                                Button(role: .destructive) { inspector.forget(baseline) } label: { Image(systemName: "trash") }
                            }
                        }
                    }
                }
            }
        }
        .navigationTitle(CompanionL10n.string("page_inspector.title", fallback: "Page tools"))
        .onAppear { inspector.selectionState = .idle }
    }
}
