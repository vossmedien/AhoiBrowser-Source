import Foundation
import SwiftUI
import AhoiCloudKitSpike

/// One website group as the sidebar and tab switcher render it.
struct MobileSiteGroup: Identifiable, Equatable {
    /// Space plus planner key; also the persisted collapse key (SG-U1).
    let id: String
    let spaceID: String
    /// Rule id, or "auto:<domain>" for a threshold group.
    let key: String
    let name: String
    let color: String
    let tabs: [MobileTabRecord]

    var isAutomatic: Bool { key.hasPrefix(SiteGroupRules.autoGroupKeyPrefix) }
    var autoDomain: String? {
        isAutomatic ? String(key.dropFirst(SiteGroupRules.autoGroupKeyPrefix.count)) : nil
    }
}

struct MobileSiteGroupProjection: Equatable {
    var groups: [MobileSiteGroup]
    /// Every other tab in its existing order, saved tabs included (A2).
    var ungrouped: [MobileTabRecord]
}

/// Text input the group menus ask for; presented by `siteGroupPrompts`.
enum MobileSiteGroupPrompt: Identifiable, Equatable {
    case rename(ruleID: String, name: String)
    case newCollection(host: String)

    var id: String {
        switch self {
        case .rename(let ruleID, _): "rename." + ruleID
        case .newCollection(let host): "collection." + host
        }
    }
}

/// Device-local SITEGROUPS state (A1): rules, the on/off switch and collapse
/// state persist in the device defaults like GPC; exemptions and the last
/// closed group live only for this run. Private tabs never reach the planner
/// and nothing about them is stored (SG-P2).
@MainActor
final class MobileSiteGroupStore: ObservableObject {
    static let enabledKey = "AhoiMobile.Device.SiteGroups.Enabled"
    static let settingsKey = "AhoiMobile.Device.SiteGroups.Settings"
    static let collapsedKey = "AhoiMobile.Device.SiteGroups.Collapsed"
    /// One store for every scene, so settings apply in all windows at once (SG-S4).
    static let shared = MobileSiteGroupStore()

    @Published private(set) var isEnabled: Bool
    @Published private(set) var settings: SiteGroupSettings
    @Published private(set) var collapsed: Set<String>
    @Published private(set) var lastClosedGroup: [MobileTabRecord] = []
    @Published private(set) var releasedOrder: [UUID] = []
    @Published private(set) var releasedOrderEventID = UUID()
    /// The rule editor has a draft that only Save or Cancel may end; Escape
    /// on the overview or the scene then leaves the group settings open.
    var editorHasUnsavedDraft = false
    private var displayedOrder: [UUID] = []

    /// SG-O3: tab → host it was taken out on. Pruned during planning without
    /// publishing, so it ends once the tab shows another host.
    private var exemptions: [UUID: String] = [:]
    /// SG-T3: threshold groups shown by the previous planning pass.
    private var visibleAutoGroups: Set<SiteGroupAutoGroupID> = []
    private let defaults: UserDefaults

    init(defaults: UserDefaults = MobileBrowserPreferences.standardDeviceDefaults) {
        self.defaults = defaults
        isEnabled = defaults.bool(forKey: Self.enabledKey)
        settings = defaults.data(forKey: Self.settingsKey)
            .flatMap { try? JSONDecoder().decode(SiteGroupSettings.self, from: $0) }
            .flatMap { $0.validationErrors().isEmpty ? $0 : nil }
            ?? .defaults
        collapsed = Set(defaults.stringArray(forKey: Self.collapsedKey) ?? [])
    }

    // MARK: Planning

    /// `scope` names the spaces these tabs completely cover (nil: every
    /// space), so threshold memory of a space left without tabs ends (SG-T3).
    func project(_ tabs: [MobileTabRecord], scope: Set<String>? = nil) -> MobileSiteGroupProjection {
        let previous = visibleAutoGroups
        let outsideScope: Set<SiteGroupAutoGroupID> = scope.map { scope in previous.filter { !scope.contains($0.spaceID) } } ?? []
        guard isEnabled, !tabs.isEmpty, tabs.allSatisfy({ $0.mode == .normal }) else {
            if tabs.allSatisfy({ $0.mode == .normal }) {
                visibleAutoGroups = outsideScope
                if scope == nil { displayedOrder = tabs.map(\.id) }
            }
            return MobileSiteGroupProjection(groups: [], ungrouped: tabs)
        }
        let hosts = tabs.map { $0.url.flatMap(SiteGroupRules.host(forURLString:)) }
        // Callers may plan one workspace at a time; only tabs in this input
        // can end an exemption.
        exemptions = exemptions.filter { id, host in
            tabs.firstIndex { $0.id == id }.map { hosts[$0] == host } ?? true
        }
        let input = tabs.enumerated().map { index, tab in
            SiteGroupPlannerTab(spaceID: Self.spaceID(tab.workspaceID), host: hosts[index],
                                eligible: !tab.isSaved, exempt: exemptions[tab.id] != nil)
        }
        let plans = SiteGroupPlanner.plan(
            tabs: input, rules: settings.rules, threshold: settings.threshold,
            existingAutoGroups: previous,
            registrableDomain: PublicSuffixList.bundled.map { list in { list.registrableDomain(for: $0) } })
        var groups: [MobileSiteGroup] = []
        var grouped = Set<Int>()
        var autoGroups = Set<SiteGroupAutoGroupID>()
        for plan in plans {
            for group in plan.groups {
                grouped.formUnion(group.tabs)
                let rule = settings.rules.first { $0.id == group.key }
                let domain = String(group.key.dropFirst(SiteGroupRules.autoGroupKeyPrefix.count))
                if rule == nil {
                    autoGroups.insert(SiteGroupAutoGroupID(spaceID: plan.spaceID, domain: domain))
                }
                groups.append(MobileSiteGroup(
                    id: plan.spaceID + "|" + group.key, spaceID: plan.spaceID, key: group.key,
                    name: rule?.name ?? domain, color: rule?.color ?? Self.automaticColor(for: domain),
                    tabs: group.tabs.map { tabs[$0] }))
            }
        }
        // Several views plan the same tabs; only the outcome feeds SG-T3.
        visibleAutoGroups = outsideScope.union(autoGroups)
        let ungrouped = tabs.indices.filter { !grouped.contains($0) }.map { tabs[$0] }
        if scope == nil {
            // The sidebar renders all groups first, then all other normal tabs.
            // A per-space overview must not replace that complete visible order.
            displayedOrder = groups.flatMap { $0.tabs.map(\.id) } + ungrouped.map(\.id)
        }
        return MobileSiteGroupProjection(groups: groups, ungrouped: ungrouped)
    }

    static func spaceID(_ workspaceID: WorkspaceID?) -> String {
        workspaceID?.rawValue.uuidString.lowercased() ?? ""
    }

    /// A5: palette colour from a stable hash; no favicon or network lookup.
    static func automaticColor(for domain: String) -> String {
        let palette = SiteGroupRules.paletteColors.sorted()
        let hash = domain.utf8.reduce(UInt32(2_166_136_261)) { ($0 ^ UInt32($1)) &* 16_777_619 }
        return palette[Int(hash % UInt32(palette.count))]
    }

    func isCollapsed(_ group: MobileSiteGroup) -> Bool { collapsed.contains(group.id) }

    func isExempt(_ tabID: UUID) -> Bool { exemptions[tabID] != nil }

    // MARK: Settings

    func setEnabled(_ enabled: Bool) {
        if isEnabled && !enabled { releaseDisplayedOrder() }
        isEnabled = enabled
        defaults.set(enabled, forKey: Self.enabledKey)
        if !enabled { visibleAutoGroups = [] }
    }

    /// Stores valid settings only (SG-S3); false leaves the old ones.
    @discardableResult
    func update(_ next: SiteGroupSettings) -> Bool {
        guard next.validationErrors().isEmpty,
              let data = try? JSONEncoder().encode(next) else { return false }
        if isEnabled && settings.rules.contains(where: { old in
            old.enabled && !next.rules.contains { $0.id == old.id && $0.enabled }
        }) { releaseDisplayedOrder() }
        settings = next
        defaults.set(data, forKey: Self.settingsKey)
        return true
    }

    private func releaseDisplayedOrder() {
        releasedOrder = displayedOrder
        // The same visible order may need applying again after close/reopen.
        releasedOrderEventID = UUID()
    }

    /// SG-O4: preserve the complete flat normal-tab order, including Saved
    /// runtime rows. Their records/tree order, private slots and pages stay intact.
    func preserveReleasedOrder(in browser: MobileBrowserController) {
        let records = Dictionary(uniqueKeysWithValues: browser.normalTabs.map { ($0.id, $0) })
        let ordered = releasedOrder.compactMap { records[$0] }
        let ids = Set(ordered.map(\.id))
        let slots = browser.tabs.indices.filter { ids.contains(browser.tabs[$0].id) }
        guard slots.count == ordered.count else { return }
        var next = browser.tabs
        for (slot, tab) in zip(slots, ordered) { next[slot] = tab }
        if next != browser.tabs { browser.tabs = next; browser.persistSoon() }
    }

    /// Called on actual normal-tab/settings changes, never from a view body.
    /// A disappeared group must not inherit the previous collapse state.
    func reconcile(_ tabs: [MobileTabRecord]) {
        guard tabs.allSatisfy({ $0.mode == .normal }) else { return }
        let projection = project(tabs)
        let valid = Set(projection.groups.map(\.id))
        let next = collapsed.intersection(valid)
        if next != collapsed {
            collapsed = next
            defaults.set(next.sorted(), forKey: Self.collapsedKey)
        }
    }

    func toggleCollapsed(_ group: MobileSiteGroup) {
        if collapsed.remove(group.id) == nil { collapsed.insert(group.id) }
        defaults.set(collapsed.sorted(), forKey: Self.collapsedKey)
    }

    // MARK: Group menu (SG-U2, SG-T4)

    func rename(ruleID: String, to name: String) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        editRule(ruleID) { $0.name = trimmed }
    }

    func setColor(ruleID: String, _ color: String) {
        editRule(ruleID) { $0.color = color }
    }

    func canMove(ruleID: String, by offset: Int) -> Bool {
        guard let index = settings.rules.firstIndex(where: { $0.id == ruleID }) else { return false }
        return settings.rules.indices.contains(index + offset)
    }

    func move(ruleID: String, by offset: Int) {
        guard canMove(ruleID: ruleID, by: offset),
              let index = settings.rules.firstIndex(where: { $0.id == ruleID }) else { return }
        var next = settings
        next.rules.swapAt(index, index + offset)
        update(next)
    }

    /// Tabs stay open. A base group is switched off so "restore base set"
    /// can bring it back (A3); a user rule is deleted.
    func removeRule(ruleID: String) {
        guard let rule = settings.rules.first(where: { $0.id == ruleID }) else { return }
        if rule.origin == .base {
            editRule(ruleID) { $0.enabled = false }
            return
        }
        var next = settings
        next.rules.removeAll { $0.id == ruleID }
        update(next)
    }

    /// SG-T4 and SG-U4 "own group for <domain>".
    func keepAsRule(domain: String) {
        guard case .success(let canonical) = SiteGroupRules.normalizeRuleDomain(domain) else { return }
        if SiteGroupPlanner.findConflict(domain: canonical, origin: .user, rules: settings.rules) != nil {
            return
        }
        var next = settings
        next.rules.append(SiteGroupRule(
            id: Self.newRuleID(), name: canonical, domains: [canonical],
            color: Self.automaticColor(for: canonical)))
        update(next)
    }

    /// SG-M3: a domain an own rule already holds cannot get a second one.
    func ownsDomain(_ domain: String) -> Bool {
        SiteGroupPlanner.findConflict(domain: domain, origin: .user, rules: settings.rules) != nil
    }

    func ownGroupDomain(for tab: MobileTabRecord) -> String? {
        guard tab.mode == .normal,
              let host = tab.url.flatMap(SiteGroupRules.host(forURLString:)),
              case .success(let domain) = SiteGroupRules.normalizeRuleDomain(host) else { return nil }
        return domain
    }

    var collections: [SiteGroupRule] {
        settings.rules.filter { $0.kind == .collection && $0.enabled }
    }

    /// SG-U4 / SG-M3: a domain owned by another user rule moves; a rule left
    /// without domains is removed.
    func add(domain: String, toCollection ruleID: String) {
        var next = settings
        guard let target = next.rules.firstIndex(where: { $0.id == ruleID }),
              !next.rules[target].domains.contains(domain) else { return }
        for index in next.rules.indices where next.rules[index].origin == .user {
            next.rules[index].domains.removeAll { $0 == domain }
        }
        next.rules[target].domains.append(domain)
        next.rules.removeAll { $0.origin == .user && $0.domains.isEmpty }
        update(next)
    }

    func newCollection(named name: String, domain: String) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return }
        var next = settings
        for index in next.rules.indices where next.rules[index].origin == .user {
            next.rules[index].domains.removeAll { $0 == domain }
        }
        next.rules.removeAll { $0.origin == .user && $0.domains.isEmpty }
        next.rules.append(SiteGroupRule(
            id: Self.newRuleID(), kind: .collection, name: trimmed, domains: [domain],
            color: Self.automaticColor(for: trimmed)))
        update(next)
    }

    /// SG-O3 on iOS: the explicit "take out of group" action replaces a drag.
    func exempt(_ tab: MobileTabRecord) {
        guard let host = tab.url.flatMap(SiteGroupRules.host(forURLString:)) else { return }
        objectWillChange.send()
        exemptions[tab.id] = host
    }

    // MARK: Close and reopen (SG-U3)

    func closeAll(_ group: MobileSiteGroup, close: (UUID) async -> Void) async {
        await closeAll(tabs: group.tabs, close: close)
    }

    func closeAll(tabs: [MobileTabRecord], close: (UUID) async -> Void) async {
        lastClosedGroup = []
        for tab in tabs { await close(tab.id) }
        // Published-tab closes commit asynchronously. Offer group undo only
        // after every close has completed, so a pending member cannot be lost.
        lastClosedGroup = tabs
    }

    func closeAll(_ group: MobileSiteGroup, in browser: MobileBrowserController,
                  model: CompanionAppModel) async {
        await closeAll(tabs: group.tabs, in: browser, model: model)
    }

    /// Also "Close All" in the tab overview (#78 K6): the same close path and
    /// the same "Reopen N tabs" undo as a site group.
    func closeAll(tabs: [MobileTabRecord], in browser: MobileBrowserController,
                  model: CompanionAppModel) async {
        await closeAll(tabs: tabs) { id in
            guard let tab = browser.tabs.first(where: { $0.id == id }), tab.mode == .normal else { return }
            _ = await model.closePublishedMobileTab(tab) {
                if browser.tabs.first(where: { $0.id == id })?.presenceID == tab.presenceID {
                    browser.close(id, feedback: false)
                }
            }
        }
        // One gesture, one tap, not one per tab; none when nothing closed.
        let open = Set(browser.tabs.map(\.id))
        if tabs.contains(where: { !open.contains($0.id) }) {
            browser.tabFeedback.record(.closed)
        }
    }

    /// Count only tabs that are actually closed, including after a single undo
    /// or a rejected asynchronous close. A fully restored group has no button.
    func closedGroupTabs(in browser: MobileBrowserController) -> [MobileTabRecord] {
        let open = Set(browser.tabs.map(\.id))
        return lastClosedGroup.filter { !open.contains($0.id) }
    }

    /// Reopens the closed group through the existing undo path, one tab each.
    /// A tab that is already back (single undo, failed close) is skipped so
    /// no runtime identity exists twice.
    func reopenClosedGroup(in browser: MobileBrowserController) {
        let previousUndo = browser.recentlyClosedTab
        let groupIDs = Set(lastClosedGroup.map(\.id))
        for tab in closedGroupTabs(in: browser) {
            browser.recentlyClosedTab = tab
            browser.undoClose()
        }
        // Group undo must not consume an unrelated, more recently closed tab.
        if let previousUndo, !groupIDs.contains(previousUndo.id) {
            browser.recentlyClosedTab = previousUndo
        }
        lastClosedGroup = []
    }

    private func editRule(_ ruleID: String, _ change: (inout SiteGroupRule) -> Void) {
        var next = settings
        guard let index = next.rules.firstIndex(where: { $0.id == ruleID }) else { return }
        change(&next.rules[index])
        update(next)
    }

    static func newRuleID() -> String {
        "user-" + UUID().uuidString.lowercased()
    }
}
