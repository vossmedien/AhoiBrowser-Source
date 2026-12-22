import Foundation
import SwiftUI
import UIKit
import UniformTypeIdentifiers
import AhoiCloudKitSpike

/// Local, explicit organisation helpers for the mobile tab overview. They do
/// not infer intent, close pages, or retain private-tab data.
enum MobileTabOrganization {
    static func normalizedURL(_ value: String?) -> String? {
        guard var components = value.flatMap(URLComponents.init(string:)),
              let scheme = components.scheme?.lowercased(),
              let host = components.host?.lowercased(),
              !host.isEmpty, components.user == nil, components.password == nil,
              scheme == "http" || scheme == "https" else { return nil }
        components.scheme = scheme
        components.host = host.hasPrefix("www.") ? String(host.dropFirst(4)) : host
        components.fragment = nil
        if components.path.isEmpty { components.path = "/" }
        return components.string
    }

    static func duplicateGroups(in tabs: [MobileTabRecord]) -> [[MobileTabRecord]] {
        let grouped = Dictionary(grouping: tabs.filter { $0.mode == .normal }) {
            normalizedURL($0.url) ?? ""
        }
        return grouped
            .filter { $0.key.isEmpty == false && $0.value.count > 1 }
            .map(\.value)
            .sorted { ($0.first?.displayTitle ?? "") < ($1.first?.displayTitle ?? "") }
    }
}

/// A device-local reminder. Only normal runtime UUIDs and a date are stored;
/// the URL, title and private tabs never enter the defaults.
@MainActor
final class MobileTabSnoozeStore: ObservableObject {
    static let defaultsKey = "AhoiMobile.Device.TabSnoozes.v1"
    static let shared = MobileTabSnoozeStore()

    @Published private(set) var dates: [UUID: Date]
    private let defaults: UserDefaults

    init(defaults: UserDefaults = MobileBrowserPreferences.standardDeviceDefaults) {
        self.defaults = defaults
        let raw = defaults.dictionary(forKey: Self.defaultsKey) ?? [:]
        dates = Dictionary(uniqueKeysWithValues: raw.compactMap { key, value in
            guard let id = UUID(uuidString: key), let timestamp = value as? TimeInterval else { return nil }
            return (id, Date(timeIntervalSince1970: timestamp))
        })
        prune()
    }

    func date(for id: UUID) -> Date? {
        guard let date = dates[id], date > Date() else { return nil }
        return date
    }

    func snooze(_ tab: MobileTabRecord, until date: Date) {
        guard tab.mode == .normal, date > Date() else { return }
        dates[tab.id] = date
        persist()
    }

    func restore(_ id: UUID) {
        guard dates.removeValue(forKey: id) != nil else { return }
        persist()
    }

    func prune(knownNormalIDs: Set<UUID>? = nil) {
        let now = Date()
        let next = dates.filter { id, date in
            date > now && (knownNormalIDs.map { $0.contains(id) } ?? true)
        }
        guard next != dates else { return }
        dates = next
        persist()
    }

    private func persist() {
        defaults.set(Dictionary(uniqueKeysWithValues: dates.map { ($0.key.uuidString, $0.value.timeIntervalSince1970) }),
                     forKey: Self.defaultsKey)
    }
}

/// Named, user-created tab sets. A session contains only normal web URLs and
/// workspace identifiers; it is deliberately device-local and is never a
/// replacement for the synchronised saved-page hierarchy.
@MainActor
final class MobileProjectSessionStore: ObservableObject {
    struct Tab: Codable, Equatable {
        let url: String
        let workspaceID: UUID?
    }

    struct Session: Codable, Identifiable, Equatable {
        let id: UUID
        let name: String
        let createdAt: Date
        let tabs: [Tab]
    }

    static let defaultsKey = "AhoiMobile.Device.ProjectSessions.v1"
    static let shared = MobileProjectSessionStore()
    @Published private(set) var sessions: [Session]
    private let defaults: UserDefaults

    init(defaults: UserDefaults = MobileBrowserPreferences.standardDeviceDefaults) {
        self.defaults = defaults
        sessions = defaults.data(forKey: Self.defaultsKey)
            .flatMap { try? JSONDecoder().decode([Session].self, from: $0) } ?? []
    }

    @discardableResult
    func save(name: String, tabs: [MobileTabRecord], isSeparated: (WorkspaceID?) -> Bool) -> Bool {
        let title = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let records = tabs.compactMap { tab -> Tab? in
            // A duplicate key is lossy. Keep the actual destination including
            // the host, encoded path, query and fragment of each saved tab.
            guard tab.mode == .normal, !isSeparated(tab.workspaceID),
                  let value = tab.url, let url = URL(string: value),
                  (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { return nil }
            return Tab(url: value, workspaceID: tab.workspaceID?.rawValue)
        }
        guard !title.isEmpty, !records.isEmpty, records.count <= 100, sessions.count < 20 else { return false }
        sessions.insert(Session(id: UUID(), name: title, createdAt: Date(), tabs: records), at: 0)
        persist()
        return true
    }

    func remove(_ id: UUID) {
        sessions.removeAll { $0.id == id }
        persist()
    }

    @discardableResult
    func restore(_ session: Session, model: CompanionAppModel, browser: MobileBrowserController) -> Int {
        let validWorkspaces = Set(model.snapshot.visibleWorkspaces.map(\.id))
        var opened = 0
        for tab in session.tabs {
            guard let url = URL(string: tab.url),
                  (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { continue }
            let target = tab.workspaceID.map { WorkspaceID(rawValue: $0) }
            if let target, !validWorkspaces.contains(target) || browser.isSeparatedWorkspace(target) { continue }
            _ = browser.createTab(url: url, workspaceID: target, mode: .normal, select: false)
            opened += 1
        }
        return opened
    }

    private func persist() {
        guard let data = try? JSONEncoder().encode(sessions) else { return }
        defaults.set(data, forKey: Self.defaultsKey)
    }
}

struct MobileProjectSessionsSection: View {
    @ObservedObject private var store = MobileProjectSessionStore.shared
    @ObservedObject var model: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @State private var saving = false
    @State private var saveFailed = false
    @State private var name = ""

    var body: some View {
        Section(CompanionL10n.string("browser.tabs.sessions", fallback: "Project sessions")) {
            Button { name = suggestedName; saving = true } label: {
                Label(CompanionL10n.string("browser.tabs.sessions.save", fallback: "Save open tabs as session"),
                      systemImage: "square.stack.3d.up")
                    .frame(minHeight: 44)
            }
            .accessibilityIdentifier("browser.sessions.save")
            .disabled(browser.normalTabs.allSatisfy {
                browser.isSeparatedWorkspace($0.workspaceID) || MobileTabOrganization.normalizedURL($0.url) == nil
            })
            ForEach(store.sessions) { session in
                HStack(spacing: 10) {
                    Button {
                        _ = store.restore(session, model: model, browser: browser)
                    } label: {
                        VStack(alignment: .leading, spacing: 2) {
                            Text(session.name).foregroundStyle(.primary).lineLimit(1)
                            Text(session.tabs.count == 1
                                 ? CompanionL10n.string("browser.tabs.count.one", fallback: "1 tab")
                                 : CompanionL10n.format("browser.tabs.sessions.count", fallback: "%d tabs", session.tabs.count))
                                .font(.caption).foregroundStyle(.secondary)
                        }
                        .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("browser.sessions.open." + session.id.uuidString)
                    Button(role: .destructive) { store.remove(session.id) } label: {
                        Image(systemName: "trash").frame(width: 44, height: 44)
                    }
                    .buttonStyle(.borderless)
                    .accessibilityLabel(CompanionL10n.string("action.delete", fallback: "Delete"))
                }
            }
        }
        .alert(CompanionL10n.string("browser.tabs.sessions.save", fallback: "Save project session"), isPresented: $saving) {
            TextField(CompanionL10n.string("action.name", fallback: "Name"), text: $name)
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
            Button(CompanionL10n.string("action.save", fallback: "Save")) {
                saveFailed = !store.save(name: name, tabs: browser.normalTabs, isSeparated: browser.isSeparatedWorkspace)
            }
            .disabled(name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
        }
        .alert(CompanionL10n.string("browser.sessions.limit", fallback: "Save up to 20 sessions with 1–100 regular web tabs each. Existing sessions are unchanged."), isPresented: $saveFailed) {
            Button(CompanionL10n.string("action.ok", fallback: "OK")) {}
        }
    }

    private var suggestedName: String {
        model.snapshot.visibleWorkspaces.first { $0.id == browser.selectedTab?.workspaceID }?.name
            ?? CompanionL10n.string("browser.tabs.session", fallback: "Project session")
    }
}

struct MobileTabOrganizationSelectionBar: View {
    let tabs: [MobileTabRecord]
    @ObservedObject var model: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var snoozes: MobileTabSnoozeStore
    let clearSelection: () -> Void

    var body: some View {
        if !tabs.isEmpty {
            Section {
                HStack(spacing: 10) {
                    Text(CompanionL10n.format(
                        "browser.tabs.selected_count", fallback: "%d selected", tabs.count
                    ))
                    .font(.subheadline.weight(.semibold))
                    Spacer(minLength: 0)
                    MobileTabMoveMenu(tabs: tabs, model: model, browser: browser, onMoved: clearSelection)
                    Button {
                        let date = Date().addingTimeInterval(86_400)
                        tabs.forEach { snoozes.snooze($0, until: date) }
                        clearSelection()
                    } label: {
                        Image(systemName: "clock")
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .accessibilityLabel(CompanionL10n.string("browser.tabs.snooze", fallback: "Remind Me Later"))
                    Button(action: clearSelection) {
                        Image(systemName: "xmark")
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .accessibilityLabel(CompanionL10n.string("action.cancel", fallback: "Cancel"))
                }
                .frame(minHeight: 44)
            }
            .accessibilityIdentifier("browser.tabs.selection-bar")
        }
    }
}

struct MobileTabSnoozedSection: View {
    @ObservedObject var store: MobileTabSnoozeStore
    let tabs: [MobileTabRecord]

    var body: some View {
        let snoozed = tabs.compactMap { tab in store.date(for: tab.id).map { (tab, $0) } }
        if !snoozed.isEmpty {
            Section(CompanionL10n.string("browser.tabs.snoozed", fallback: "Later")) {
                ForEach(snoozed, id: \.0.id) { tab, date in
                    HStack(spacing: 10) {
                        Image(systemName: "clock.arrow.circlepath")
                            .foregroundStyle(MobileBrowserChromeTheme.lagoon)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(tab.displayTitle).lineLimit(1)
                            Text(date, style: .relative)
                                .font(.caption).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Button(CompanionL10n.string("browser.tabs.restore_now", fallback: "Show")) {
                            store.restore(tab.id)
                        }
                        .buttonStyle(.borderless)
                        .frame(minHeight: 44)
                    }
                    .accessibilityIdentifier("browser.tab-snoozed.\(tab.id.uuidString.lowercased())")
                }
            }
        }
    }
}

/// Review, rather than removal: duplicate candidates are grouped by their
/// canonical web address and every close remains an explicit action.
struct MobileTabDuplicateReview: View {
    let groups: [[MobileTabRecord]]
    let onSelect: (MobileTabRecord) -> Void

    var body: some View {
        List {
            if groups.isEmpty {
                ContentUnavailableView(
                    CompanionL10n.string("browser.tabs.duplicates.empty", fallback: "No duplicate tabs"),
                    systemImage: "checkmark.circle"
                )
            } else {
                Section(CompanionL10n.string("browser.tabs.duplicates", fallback: "Duplicate tabs")) {
                    Text(CompanionL10n.string("browser.tabs.duplicates.note", fallback: "Nothing is closed automatically. Choose a tab to review it."))
                        .font(.footnote).foregroundStyle(.secondary)
                }
                ForEach(Array(groups.enumerated()), id: \.offset) { _, group in
                    Section(group.first?.displayTitle ?? "") {
                        ForEach(group) { tab in
                            Button { onSelect(tab) } label: {
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(tab.displayTitle).foregroundStyle(.primary).lineLimit(1)
                                    Text(tab.url ?? "").font(.caption).foregroundStyle(.secondary).lineLimit(1)
                                }
                                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }
            }
        }
        .navigationTitle(CompanionL10n.string("browser.tabs.duplicates", fallback: "Duplicate tabs"))
    }
}

struct MobileTabMoveMenu: View {
    let tabs: [MobileTabRecord]
    @ObservedObject var model: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    let onMoved: () -> Void

    private var movable: Bool {
        !tabs.isEmpty && tabs.allSatisfy { tab in
            browser.tabs.contains { current in
                current.id == tab.id && current.mode == .normal && current.workspaceID == tab.workspaceID &&
                    current.treeNodeID == tab.treeNodeID && !browser.isSeparatedWorkspace(current.workspaceID)
            }
        }
    }

    var body: some View {
        let normal = tabs.filter { $0.mode == .normal }
        Menu {
            Button {
                moveToWorkspace(nil)
            } label: {
                Label(CompanionL10n.string("browser.tabs.unassigned", fallback: "No workspace"), systemImage: "tray")
            }
            ForEach(model.snapshot.visibleWorkspaces.filter { !browser.isSeparatedWorkspace($0.id) }) { workspace in
                Button { moveToWorkspace(workspace.id) } label: {
                    Label(workspace.name, systemImage: MobileWorkspaceIconPolicy.systemName(for: workspace))
                }
            }
            // A folder only exists for a saved page. Mixed selections still
            // offer Workspace moves above, which route every member safely.
            if normal.allSatisfy({ $0.treeNodeID != nil }) {
                Divider()
                ForEach(CompanionMoveTargetBuilder.targets(snapshot: model.snapshot).filter {
                    !browser.isSeparatedWorkspace($0.workspaceID)
                }) { target in
                    Button { moveSaved(to: target) } label: {
                        Label(target.label, systemImage: target.parentID == nil ? "folder" : "folder.fill")
                    }
                }
            }
        } label: {
            Label(CompanionL10n.string("browser.move_to_workspace", fallback: "Move"), systemImage: "folder")
        }
        .disabled(!movable)
    }

    private func moveToWorkspace(_ workspaceID: WorkspaceID?) {
        guard movable, !browser.isSeparatedWorkspace(workspaceID) else { return }
        let normal = tabs.filter { $0.mode == .normal }
        let unboundIDs = normal.filter { $0.treeNodeID == nil }.map(\.id)
        let boundIDs = normal.compactMap(\.treeNodeID)
        guard !unboundIDs.isEmpty || !boundIDs.isEmpty else { return }

        // Bound pages move through the tree, the synced source of truth;
        // unbound pages keep their existing tab-presence mutation. A mixed
        // selection therefore completes as one user action without dropping
        // either kind of tab.
        browser.moveTabs(unboundIDs, to: workspaceID)
        Task {
            for id in unboundIDs {
                guard let tab = browser.tabs.first(where: { $0.id == id }) else { continue }
                await model.publishMobileTab(tab)
            }
            for id in boundIDs {
                await model.moveTreeNode(
                    id,
                    workspaceID: workspaceID ?? SharedTabContract.inboxID,
                    parentID: nil
                )
            }
            onMoved()
        }
    }

    private func moveSaved(to target: CompanionTreeMoveTarget) {
        guard movable, !browser.isSeparatedWorkspace(target.workspaceID) else { return }
        let normal = tabs.filter { $0.mode == .normal }
        let ids = normal.compactMap(\.treeNodeID)
        guard !ids.isEmpty, ids.count == normal.count else { return }
        Task {
            for id in ids {
                await model.moveTreeNode(id, workspaceID: target.workspaceID, parentID: target.parentID)
            }
            onMoved()
        }
    }
}

struct MobileTabWorkspaceDropHeader: View {
    let title: String
    let workspaceID: WorkspaceID?
    let acceptsDrop: Bool
    let onDrop: @MainActor (UUID, WorkspaceID?) -> Void
    var inset: CGFloat = 16
    @State private var targeted = false

    var body: some View {
        Text(title)
            .frame(maxWidth: .infinity, minHeight: 28, alignment: .leading)
            .padding(.horizontal, inset)
            .background(targeted ? MobileBrowserChromeTheme.lagoon.opacity(0.10) : .clear,
                        in: RoundedRectangle(cornerRadius: 8))
            .onDrop(of: [UTType.plainText.identifier], isTargeted: $targeted) { providers in
                acceptsDrop && receiveTabDrop(providers)
            }
    }

    private func receiveTabDrop(_ providers: [NSItemProvider]) -> Bool {
        guard let provider = providers.first,
              provider.canLoadObject(ofClass: NSString.self) else { return false }
        provider.loadObject(ofClass: NSString.self) { value, _ in
            guard let text = value as? String, let id = UUID(uuidString: text) else { return }
            DispatchQueue.main.async { onDrop(id, workspaceID) }
        }
        return true
    }
}

/// Attach to the row itself. A transparent overlay here would swallow
/// single-finger taps on the title and close button.
struct MobileTwoFingerTabSelection: UIGestureRecognizerRepresentable {
    let select: () -> Void

    func makeUIGestureRecognizer(context: Context) -> UIPanGestureRecognizer {
        let gesture = UIPanGestureRecognizer()
        gesture.minimumNumberOfTouches = 2
        gesture.maximumNumberOfTouches = 2
        gesture.cancelsTouchesInView = false
        return gesture
    }

    func handleUIGestureRecognizerAction(_ recognizer: UIPanGestureRecognizer, context: Context) {
        if recognizer.state == .began { select() }
    }
}
