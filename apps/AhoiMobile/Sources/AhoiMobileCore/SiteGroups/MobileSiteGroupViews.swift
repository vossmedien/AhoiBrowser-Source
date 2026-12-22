import SwiftUI
import AhoiCloudKitSpike

/// Keep SITEGROUPS lifecycle hooks with the feature, outside view rendering.
private struct MobileSiteGroupLifecycleModifier: ViewModifier {
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject private var store = MobileSiteGroupStore.shared

    init(browser: MobileBrowserController) { self.browser = browser }

    func body(content: Content) -> some View {
        content
            .onChange(of: store.releasedOrderEventID) { _, _ in store.preserveReleasedOrder(in: browser) }
            .onChange(of: browser.normalTabs) { _, tabs in store.reconcile(tabs) }
            .onChange(of: store.settings) { _, _ in store.reconcile(browser.normalTabs) }
            .onChange(of: store.isEnabled) { _, _ in store.reconcile(browser.normalTabs) }
    }
}

extension View {
    func siteGroupLifecycle(_ browser: MobileBrowserController) -> some View {
        modifier(MobileSiteGroupLifecycleModifier(browser: browser))
    }
}

enum MobileSiteGroupPalette {
    static func color(_ key: String) -> Color {
        switch key {
        case "blue": .blue
        case "red": .red
        case "yellow": .yellow
        case "green": .green
        case "pink": .pink
        case "purple": .purple
        case "cyan": .cyan
        case "orange": .orange
        default: .gray
        }
    }

    static let order = ["grey", "blue", "red", "yellow", "green", "pink", "purple", "cyan", "orange"]

    static func name(_ key: String) -> String {
        CompanionL10n.string("sitegroups.color.\(key)", fallback: key.capitalized)
    }
}

/// Collapsible group head (SG-U1) with the SG-U2/SG-T4 menu. The colour dot
/// is decorative; name and count carry the meaning (SG-U5).
struct MobileSiteGroupHeaderRow: View {
    @ObservedObject var store: MobileSiteGroupStore
    @Binding var prompt: MobileSiteGroupPrompt?
    @Binding var settingsPresented: Bool
    let group: MobileSiteGroup
    /// Workspace name when the list mixes several workspaces.
    let spaceName: String?
    let onCloseAll: () -> Void

    var body: some View {
        let collapsed = store.isCollapsed(group)
        Button {
            store.toggleCollapsed(group)
        } label: {
            HStack(spacing: 8) {
                Circle()
                    .fill(MobileSiteGroupPalette.color(group.color))
                    .frame(width: 10, height: 10)
                Text(group.name)
                    .font(.subheadline.weight(.semibold))
                    .lineLimit(1)
                if let spaceName {
                    Text(spaceName)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 4)
                Text("\(group.tabs.count)")
                    .font(.caption.monospacedDigit())
                    .foregroundStyle(.secondary)
                Image(systemName: collapsed ? "chevron.right" : "chevron.down")
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(CompanionL10n.format(
            group.tabs.count == 1
                ? (collapsed ? "sitegroups.header.collapsed.one" : "sitegroups.header.expanded.one")
                : (collapsed ? "sitegroups.header.collapsed" : "sitegroups.header.expanded"),
            fallback: collapsed ? "%@, group, %d tabs, collapsed" : "%@, group, %d tabs, expanded",
            group.name, group.tabs.count))
        .accessibilityAddTraits(.isButton)
        .accessibilityIdentifier("browser.sitegroup.\(group.spaceID.isEmpty ? "none" : group.spaceID).\(group.key)")
        .contextMenu { menu }
    }

    @ViewBuilder
    private var menu: some View {
        if let domain = group.autoDomain {
            Button {
                store.keepAsRule(domain: domain)
            } label: {
                Label(CompanionL10n.string("sitegroups.keep_rule", fallback: "Keep as Rule"),
                      systemImage: "pin")
            }
        } else {
            Section {
                Button {
                    prompt = .rename(ruleID: group.key, name: group.name)
                } label: {
                    Label(CompanionL10n.string("action.rename", fallback: "Rename"), systemImage: "pencil")
                }
                Menu {
                    ForEach(MobileSiteGroupPalette.order, id: \.self) { key in
                        Button {
                            store.setColor(ruleID: group.key, key)
                        } label: {
                            Label(MobileSiteGroupPalette.name(key),
                                  systemImage: key == group.color ? "checkmark" : "circle.fill")
                        }
                    }
                } label: {
                    Label(CompanionL10n.string("sitegroups.color", fallback: "Color"), systemImage: "paintpalette")
                }
                Button {
                    store.move(ruleID: group.key, by: -1)
                } label: {
                    Label(CompanionL10n.string("sitegroups.move_up", fallback: "Move Up"), systemImage: "arrow.up")
                }
                .disabled(!store.canMove(ruleID: group.key, by: -1))
                Button {
                    store.move(ruleID: group.key, by: 1)
                } label: {
                    Label(CompanionL10n.string("sitegroups.move_down", fallback: "Move Down"), systemImage: "arrow.down")
                }
                .disabled(!store.canMove(ruleID: group.key, by: 1))
                Button {
                    store.removeRule(ruleID: group.key)
                } label: {
                    Label(CompanionL10n.string("sitegroups.remove_rule", fallback: "Remove Group"),
                          systemImage: "rectangle.stack.badge.minus")
                }
            }
        }
        Section {
            Button(role: .destructive, action: onCloseAll) {
                Label(CompanionL10n.string("sitegroups.close_all", fallback: "Close All Tabs"),
                      systemImage: "xmark.square")
            }
            Button {
                settingsPresented = true
            } label: {
                Label(CompanionL10n.string("sitegroups.settings", fallback: "Website Group Settings"),
                      systemImage: "gearshape")
            }
        }
    }
}

/// SG-U4 and SG-O3 entries for a tab's context menu.
struct MobileSiteGroupTabMenu: View {
    @ObservedObject var store: MobileSiteGroupStore
    @Binding var prompt: MobileSiteGroupPrompt?
    let tab: MobileTabRecord
    let isGrouped: Bool

    var body: some View {
        if store.isEnabled, let domain = store.ownGroupDomain(for: tab) {
            Section {
                Button {
                    store.keepAsRule(domain: domain)
                } label: {
                    Label(CompanionL10n.format("sitegroups.own_group", fallback: "Own Group for %@", domain),
                          systemImage: "rectangle.stack.badge.plus")
                }
                .disabled(store.ownsDomain(domain))
                Menu {
                    ForEach(store.collections, id: \.id) { rule in
                        Button(rule.name) { store.add(domain: domain, toCollection: rule.id) }
                    }
                    Button {
                        prompt = .newCollection(host: domain)
                    } label: {
                        Label(CompanionL10n.string("sitegroups.new_collection", fallback: "New Collection…"),
                              systemImage: "plus")
                    }
                } label: {
                    Label(CompanionL10n.string("sitegroups.add_to_collection", fallback: "Add to Collection"),
                          systemImage: "square.stack")
                }
                if isGrouped {
                    Button {
                        store.exempt(tab)
                    } label: {
                        Label(CompanionL10n.string("sitegroups.take_out", fallback: "Take Out of Group"),
                              systemImage: "arrow.up.right.square")
                    }
                }
            }
        }
    }
}

/// Rename / new-collection prompts and the settings sheet, attached once per list.
private struct MobileSiteGroupPromptModifier: ViewModifier {
    @ObservedObject var store: MobileSiteGroupStore
    @Binding var prompt: MobileSiteGroupPrompt?
    @Binding var settingsPresented: Bool
    let workspaces: [Workspace]
    @State private var text = ""

    func body(content: Content) -> some View {
        content
            .alert(title, isPresented: Binding(
                get: { prompt != nil },
                set: { if !$0 { prompt = nil } }
            )) {
                TextField(CompanionL10n.string("sitegroups.name", fallback: "Name"), text: $text)
                    .accessibilityIdentifier("sitegroups.prompt.field")
                Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), role: .cancel) {}
                Button(CompanionL10n.string("action.save", fallback: "Save")) { commit() }
                    .disabled(text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                    .accessibilityIdentifier("sitegroups.prompt.confirm")
            }
            .onChange(of: prompt) { _, prompt in
                if case .rename(_, let name) = prompt { text = name } else { text = "" }
            }
            .sheet(isPresented: $settingsPresented) {
                NavigationStack {
                    MobileSiteGroupSettingsView(store: store, workspaces: workspaces)
                        .toolbar {
                            ToolbarItem(placement: .confirmationAction) {
                                Button(CompanionL10n.string("action.done", fallback: "Done")) {
                                    settingsPresented = false
                                }
                            }
                        }
                }
            }
    }

    private var title: String {
        switch prompt {
        case .newCollection: CompanionL10n.string("sitegroups.new_collection.title", fallback: "New Collection")
        default: CompanionL10n.string("sitegroups.rename.title", fallback: "Rename Group")
        }
    }

    private func commit() {
        switch prompt {
        case .rename(let ruleID, _): store.rename(ruleID: ruleID, to: text)
        case .newCollection(let domain): store.newCollection(named: text, domain: domain)
        case nil: break
        }
        prompt = nil
    }
}

extension View {
    func siteGroupPrompts(_ store: MobileSiteGroupStore, prompt: Binding<MobileSiteGroupPrompt?>,
                          settingsPresented: Binding<Bool>, workspaces: [Workspace]) -> some View {
        modifier(MobileSiteGroupPromptModifier(store: store, prompt: prompt,
                                               settingsPresented: settingsPresented, workspaces: workspaces))
    }
}

// MARK: Settings (SG-S1–S4)

struct MobileSiteGroupSettingsView: View {
    @ObservedObject var store: MobileSiteGroupStore
    let workspaces: [Workspace]

    var body: some View {
        Form {
            Section {
                Toggle(CompanionL10n.string("sitegroups.title", fallback: "Website Groups"),
                       isOn: Binding(get: { store.isEnabled }, set: { store.setEnabled($0) }))
                    .accessibilityIdentifier("settings.sitegroups.enabled")
            } footer: {
                Text(CompanionL10n.string(
                    "sitegroups.footer",
                    fallback: "Groups open tabs of chosen websites at the top of each workspace's tab list. Rules stay on this device."))
            }
            if store.isEnabled {
                Section {
                    Picker(CompanionL10n.string("sitegroups.threshold", fallback: "Group a domain from"),
                           selection: Binding(
                               get: { store.settings.threshold },
                               set: { value in
                                   var next = store.settings
                                   next.threshold = value
                                   store.update(next)
                               })) {
                        Text(CompanionL10n.string("sitegroups.threshold.off", fallback: "Off"))
                            .tag(SiteGroupRules.thresholdOff)
                        ForEach(Array(SiteGroupRules.thresholdRange), id: \.self) { count in
                            Text(CompanionL10n.format("sitegroups.threshold.tabs", fallback: "%d tabs", count))
                                .tag(count)
                        }
                    }
                    .accessibilityIdentifier("settings.sitegroups.threshold")
                }
                Section(CompanionL10n.string("sitegroups.rules", fallback: "Groups")) {
                    ForEach(store.settings.rules, id: \.id) { rule in
                        NavigationLink {
                            MobileSiteGroupRuleEditor(store: store, original: rule, workspaces: workspaces)
                        } label: {
                            ruleRow(rule)
                        }
                        .accessibilityIdentifier("settings.sitegroups.rule.\(rule.id)")
                    }
                    .onDelete { offsets in
                        for id in offsets.map({ store.settings.rules[$0].id }) { store.removeRule(ruleID: id) }
                    }
                    .onMove { source, destination in
                        var next = store.settings
                        next.rules.move(fromOffsets: source, toOffset: destination)
                        store.update(next)
                    }
                    NavigationLink {
                        MobileSiteGroupRuleEditor(store: store, original: nil, workspaces: workspaces)
                    } label: {
                        Label(CompanionL10n.string("sitegroups.add", fallback: "Add Group"), systemImage: "plus")
                    }
                    .accessibilityIdentifier("settings.sitegroups.add")
                }
                Section {
                    Button(CompanionL10n.string("sitegroups.restore_base", fallback: "Restore Base Set")) {
                        store.update(store.settings.restoringBaseSet())
                    }
                    .accessibilityIdentifier("settings.sitegroups.restore-base")
                }
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .navigationTitle(CompanionL10n.string("sitegroups.title", fallback: "Website Groups"))
        .toolbar { if store.isEnabled { EditButton() } }
    }

    private func ruleRow(_ rule: SiteGroupRule) -> some View {
        HStack(spacing: 10) {
            Circle()
                .fill(MobileSiteGroupPalette.color(rule.color))
                .frame(width: 10, height: 10)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(rule.name)
                    .foregroundStyle(rule.enabled ? .primary : .secondary)
                Text(rule.domains.joined(separator: ", "))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 4)
            if rule.origin == .base {
                Text(CompanionL10n.string("sitegroups.base", fallback: "Base"))
                    .font(.caption2.weight(.semibold))
                    .padding(.horizontal, 6)
                    .padding(.vertical, 2)
                    .background(.quaternary, in: Capsule())
            }
            if !rule.enabled {
                Text(CompanionL10n.string("sitegroups.threshold.off", fallback: "Off"))
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
        }
    }
}

struct MobileSiteGroupRuleEditor: View {
    @Environment(\.dismiss) private var dismiss
    @ObservedObject var store: MobileSiteGroupStore
    let original: SiteGroupRule?
    let workspaces: [Workspace]
    @State private var draft: SiteGroupRule
    @State private var initial: SiteGroupRule
    @State private var domainInput = ""
    @State private var error: String?

    init(store: MobileSiteGroupStore, original: SiteGroupRule?, workspaces: [Workspace]) {
        self.store = store
        self.original = original
        self.workspaces = workspaces
        let start = original ?? SiteGroupRule(
            id: MobileSiteGroupStore.newRuleID(), name: "", domains: [], color: "blue")
        _draft = State(initialValue: start)
        _initial = State(initialValue: start)
    }

    /// With unsaved changes, neither a swipe on the sheet nor Back drops the
    /// draft silently; leaving takes Save or Cancel.
    private var hasChanges: Bool { draft != initial || !domainInput.isEmpty }

    var body: some View {
        Form {
            Section {
                Toggle(CompanionL10n.string("sitegroups.rule.enabled", fallback: "Active"), isOn: $draft.enabled)
                TextField(CompanionL10n.string("sitegroups.name", fallback: "Name"), text: $draft.name)
                    .accessibilityIdentifier("settings.sitegroups.editor.name")
                Picker(CompanionL10n.string("sitegroups.kind", fallback: "Kind"), selection: $draft.kind) {
                    Text(CompanionL10n.string("sitegroups.kind.site", fallback: "Website")).tag(SiteGroupRuleKind.site)
                    Text(CompanionL10n.string("sitegroups.kind.collection", fallback: "Collection"))
                        .tag(SiteGroupRuleKind.collection)
                }
                Picker(CompanionL10n.string("sitegroups.color", fallback: "Color"), selection: $draft.color) {
                    ForEach(MobileSiteGroupPalette.order, id: \.self) { key in
                        Text(MobileSiteGroupPalette.name(key)).tag(key)
                    }
                }
            }
            Section(CompanionL10n.string("sitegroups.domains", fallback: "Websites")) {
                ForEach(draft.domains, id: \.self) { Text($0) }
                    .onDelete { draft.domains.remove(atOffsets: $0) }
                HStack {
                    TextField(CompanionL10n.string("sitegroups.domain.placeholder", fallback: "example.com"),
                              text: $domainInput)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                        .keyboardType(.URL)
                        .onSubmit(addDomain)
                        .accessibilityIdentifier("settings.sitegroups.editor.domain")
                    Button(CompanionL10n.string("sitegroups.domain.add", fallback: "Add"), action: addDomain)
                        .accessibilityIdentifier("settings.sitegroups.editor.domain-add")
                }
                if let error {
                    Text(error)
                        .font(.caption)
                        .foregroundStyle(.red)
                        .accessibilityIdentifier("settings.sitegroups.editor.error")
                }
            }
            if !workspaces.isEmpty {
                Section {
                    ForEach(workspaces) { workspace in
                        let id = MobileSiteGroupStore.spaceID(workspace.id)
                        Toggle(workspace.name, isOn: Binding(
                            get: { draft.spaces.contains(id) },
                            set: { on in
                                draft.spaces.removeAll { $0 == id }
                                if on { draft.spaces.append(id) }
                            }))
                    }
                } header: {
                    Text(CompanionL10n.string("sitegroups.spaces", fallback: "Only in Workspaces"))
                } footer: {
                    Text(CompanionL10n.string("sitegroups.spaces.footer", fallback: "None selected: every workspace."))
                }
            }
        }
        .navigationTitle(original == nil
                         ? CompanionL10n.string("sitegroups.add", fallback: "Add Group")
                         : draft.name)
        .navigationBarBackButtonHidden(hasChanges)
        .interactiveDismissDisabled(hasChanges)
        .onChange(of: hasChanges, initial: true) { _, changed in store.editorHasUnsavedDraft = changed }
        .onDisappear { store.editorHasUnsavedDraft = false }
        .toolbar {
            if hasChanges {
                ToolbarItem(placement: .cancellationAction) {
                    Button(CompanionL10n.string("action.cancel", fallback: "Cancel")) { dismiss() }
                        .keyboardShortcut(.cancelAction)
                        .accessibilityIdentifier("settings.sitegroups.editor.cancel")
                }
            }
            ToolbarItem(placement: .confirmationAction) {
                Button(CompanionL10n.string("action.save", fallback: "Save"), action: save)
                    .disabled(draft.domains.isEmpty)
                    .accessibilityIdentifier("settings.sitegroups.editor.save")
            }
        }
    }

    private func addDomain() {
        switch SiteGroupRules.normalizeRuleDomain(domainInput) {
        case .failure(let failure):
            error = CompanionL10n.string("sitegroups.error.\(failure.rawValue)",
                                         fallback: "Enter a website like example.com.")
        case .success(let domain):
            let others = store.settings.rules.filter { $0.id != draft.id }
            if draft.domains.contains(domain) {
                error = CompanionL10n.string("sitegroups.error.duplicate", fallback: "This website is already listed.")
            } else if let owner = SiteGroupPlanner.findConflict(domain: domain, origin: draft.origin, rules: others) {
                error = CompanionL10n.format("sitegroups.error.owned", fallback: "Already in “%@”.", owner.name)
            } else {
                draft.domains.append(domain)
                domainInput = ""
                error = nil
            }
        }
    }

    private func save() {
        if !domainInput.isEmpty {
            addDomain()
            // Keep the editor open so the rejection stays visible (SG-S3).
            guard error == nil else { return }
        }
        if draft.name.trimmingCharacters(in: .whitespaces).isEmpty { draft.name = draft.domains.first ?? "" }
        var next = store.settings
        if let index = next.rules.firstIndex(where: { $0.id == draft.id }) {
            next.rules[index] = draft
        } else {
            next.rules.append(draft)
        }
        if store.update(next) {
            dismiss()
        } else {
            error = CompanionL10n.string("sitegroups.error.invalid", fallback: "Enter a website like example.com.")
        }
    }
}
