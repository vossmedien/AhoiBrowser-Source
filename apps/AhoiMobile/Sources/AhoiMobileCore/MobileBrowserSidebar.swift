import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

/// The regular-width browser sidebar. Unlike `CompanionRootView`, this view is
/// intentionally only a list column: the surrounding browser owns the one and
/// only `NavigationSplitView` and every navigation action is routed back to it.
struct MobileBrowserSidebar: View {
    @Environment(\.colorScheme) private var colorScheme
    @ObservedObject var model: CompanionAppModel
    @ObservedObject private var separated: SeparatedWorkspaceSyncCoordinator
    @ObservedObject private var browser: MobileBrowserController
    @State private var favoritesFailure: MobileWorkspaceFavorites.Failure?
    @ObservedObject private var siteGroups = MobileSiteGroupStore.shared
    @State private var siteGroupPrompt: MobileSiteGroupPrompt?
    @State private var siteGroupSettingsPresented = false
    /// #117 K7: folders the user closed in this list. Only the presentation
    /// changes; no tab or saved page is touched.
    @State private var tabsOnly = false
    @State var collapsedFolderIDs: Set<TreeNodeID> = []
    @AppStorage(MobileBrowserPreferences.unreadTabBadgeKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var unreadTabBadgeEnabled = false

    let accentTint: Color
    private let onPresentCommand: () -> Void
    private let onSelectWorkspace: (WorkspaceID) -> Void
    private let onSelectTab: (UUID) -> Void
    private let onOpenPage: (URL, WorkspaceID?) -> Void
    let onOpenTreeNode: (TreeNodeID) -> Void
    private let onCreateTab: (WorkspaceID?, MobileBrowsingMode) -> Void
    private let onCloseTab: (UUID) -> Void
    private let onLibrary: () -> Void
    private let onSettings: () -> Void

    init(
        model: CompanionAppModel,
        browser: MobileBrowserController,
        accentTint: Color,
        onPresentCommand: @escaping () -> Void,
        onSelectWorkspace: @escaping (WorkspaceID) -> Void,
        onSelectTab: @escaping (UUID) -> Void,
        onOpenPage: @escaping (URL, WorkspaceID?) -> Void,
        onOpenTreeNode: @escaping (TreeNodeID) -> Void,
        onCreateTab: @escaping (WorkspaceID?, MobileBrowsingMode) -> Void,
        onCloseTab: @escaping (UUID) -> Void,
        onLibrary: @escaping () -> Void,
        onSettings: @escaping () -> Void
    ) {
        self.model = model
        self.separated = model.separatedWorkspaces
        self.browser = browser
        self.accentTint = accentTint
        self.onPresentCommand = onPresentCommand
        self.onSelectWorkspace = onSelectWorkspace
        self.onSelectTab = onSelectTab
        self.onOpenPage = onOpenPage
        self.onOpenTreeNode = onOpenTreeNode
        self.onCreateTab = onCreateTab
        self.onCloseTab = onCloseTab
        self.onLibrary = onLibrary
        self.onSettings = onSettings
    }

    var body: some View {
        let hasFolders = MobileSidebarNavigation.hasFolders(model, browser: browser)
        let showsTree = !isPrivateBrowsing && !(hasFolders && tabsOnly)
        let tabs = visibleLocalTabs
        List {
            MobileSidebarFavoritesMount(
                model: model, browser: browser, accentTint: accentTint, enabled: showsTree,
                failure: $favoritesFailure, onOpenTreeNode: onOpenTreeNode
            ) { visible in
                let live = MobileSidebarSavedHierarchy.liveTabs(
                    in: visible ? contentWorkspaceID : nil, model: model, tabs: tabs
                )
                let represented = Set(live.values.map(\.id))
                let remaining = tabs.filter { !represented.contains($0.id) }
                if visible {
                    MobileSidebarSavedHierarchy(
                        model: model, contentWorkspaceID: contentWorkspaceID,
                        collapsedFolderIDs: $collapsedFolderIDs, accentTint: accentTint, onOpenTreeNode: onOpenTreeNode,
                        savedTabs: live, activeTreeNodeID: browser.selectedTab?.treeNodeID,
                        liveTabRow: { AnyView(localTabRow($0, grouped: false)) }
                    )
                }
                if !remaining.isEmpty || (!isPrivateBrowsing && !siteGroups.closedGroupTabs(in: browser).isEmpty) {
                    localTabsSection(remaining, temporary: visible && !remaining.contains(where: \.isSaved))
                }
            }
            if !isPrivateBrowsing {
                if showsTree {
                    MobileSyncedTemporaryTabs(model: model, browser: browser, workspace: selectedWorkspaceID,
                                              didOpen: {})
                }
                workspaceSection
                remoteTabsSection
            }
        }
        .favoritesFailureAlert($favoritesFailure)
        .siteGroupPrompts(siteGroups, prompt: $siteGroupPrompt, settingsPresented: $siteGroupSettingsPresented, workspaces: model.snapshot.visibleWorkspaces)
        .listStyle(.sidebar)
        .scrollContentBackground(.hidden)
        .background(isPrivateBrowsing
                    ? MobileBrowserChromeTheme.privateBackground
                    : MobileBrowserChromeTheme.mist)
        .navigationTitle("")
        .toolbar(.hidden, for: .navigationBar)
        .id(tabsOnly)
        .onChange(of: selectedWorkspaceID) { tabsOnly = false }
        .safeAreaInset(edge: .top, spacing: 0) {
            VStack(spacing: 0) {
                sidebarHeader
                if hasFolders {
                    MobileSidebarNavigation(tabsOnly: $tabsOnly, count: visibleLocalTabs.count)
                }
            }
        }
        .safeAreaInset(edge: .bottom, spacing: 0) { sidebarFooter }
        .tint(isPrivateBrowsing ? MobileBrowserChromeTheme.privateAccent : MobileBrowserChromeTheme.lagoon)
        .environment(\.colorScheme, isPrivateBrowsing ? .dark : colorScheme)
    }

    private var sidebarHeader: some View {
        let spaces = model.snapshot.visibleWorkspaces
        return HStack(spacing: 8) {
            if isPrivateBrowsing {
                Label(CompanionL10n.string("browser.private", fallback: "Private"), systemImage: "hand.raised.fill")
            } else if spaces.isEmpty {
                MobileWorkspaceTitle(name: "Ahoi", showsMenu: false)
            } else {
                Menu {
                    ForEach(spaces) { workspace in
                        Button { onSelectWorkspace(workspace.id) } label: {
                            Label(workspace.name, systemImage: selectedWorkspaceID == workspace.id
                                  ? "checkmark" : MobileWorkspaceIconPolicy.systemName(for: workspace.icon))
                        }
                    }
                } label: {
                    MobileWorkspaceTitle(name: selectedWorkspace?.name ?? "Ahoi", showsMenu: true)
                }
                .accessibilityIdentifier("browser.sidebar.workspace-menu")
            }
            Spacer(minLength: 0)
            Button(action: onPresentCommand) {
                Image(systemName: "magnifyingglass").font(.title3)
                    .frame(width: 44, height: 44).contentShape(Rectangle())
            }
            .accessibilityIdentifier("browser.sidebar.command")
            .accessibilityLabel(CompanionL10n.string("browser.focus.search", fallback: "Search, address or command"))
            .help("⌘L")
        }
        .padding(.leading, 18).padding(.trailing, 10).padding(.bottom, 6)
        .background(isPrivateBrowsing ? MobileBrowserChromeTheme.privateBackground : MobileBrowserChromeTheme.mist)
    }

    @ViewBuilder
    private var workspaceSection: some View {
        let quickWorkspaces = model.snapshot.visibleWorkspaces
        if (quickWorkspaces.count > 1 && quickWorkspaces.count <= 3) ||
            !separated.entries.isEmpty || separated.isStateUnreadable {
            Section(CompanionL10n.string("root.workspaces", fallback: "Workspaces")) {
                if quickWorkspaces.count > 1 && quickWorkspaces.count <= 3 {
                    ForEach(quickWorkspaces) { workspace in
                        workspaceQuickRow(workspace)
                    }
                }
                SeparatedWorkspaceRows(
                    coordinator: separated,
                    accentTint: accentTint,
                    onOpen: onSelectWorkspace
                )
            }
        }
    }

    @ViewBuilder
    private func localTabsSection(_ tabs: [MobileTabRecord], temporary: Bool) -> some View {
        let projection = siteGroups.project(tabs)
        let closedGroup = siteGroups.closedGroupTabs(in: browser)
        Section(CompanionL10n.string(
            temporary ? "browser.tabs.temporary" : "browser.sidebar.local_tabs",
            fallback: temporary ? "Temporary" : "Tabs on This Device"
        )) {
            let mixedSpaces = Set(tabs.map(\.workspaceID)).count > 1
            ForEach(projection.groups) { group in
                MobileSiteGroupHeaderRow(
                    store: siteGroups, prompt: $siteGroupPrompt, settingsPresented: $siteGroupSettingsPresented, group: group,
                    spaceName: mixedSpaces ? workspaceName(group.spaceID) : nil
                ) {
                    Task { await siteGroups.closeAll(group, in: browser, model: model) }
                }
                ForEach(visibleTabs(of: group)) { tab in
                    localTabRow(tab, grouped: true)
                }
            }
            if !projection.groups.isEmpty, !projection.ungrouped.isEmpty {
                // SG-O1: a line between the groups and the other tabs.
                Rectangle()
                    .fill(Color.secondary.opacity(0.25))
                    .frame(maxWidth: .infinity)
                    .frame(height: 1)
                    .accessibilityHidden(true)
                    .listRowBackground(Color.clear)
            }
            ForEach(projection.ungrouped) { tab in
                localTabRow(tab, grouped: false)
            }
            if !closedGroup.isEmpty, !isPrivateBrowsing {
                Button {
                    siteGroups.reopenClosedGroup(in: browser)
                    Task { await model.reconcilePublishedMobileTabs(browser.normalTabs) }
                } label: {
                    Label(CompanionL10n.format(
                        closedGroup.count == 1 ? "sitegroups.reopen.one" : "sitegroups.reopen",
                        fallback: "Reopen %d tabs", closedGroup.count
                    ), systemImage: "arrow.uturn.backward")
                    .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                }
                .hoverEffect(.highlight)
                .accessibilityIdentifier("browser.sitegroup.reopen")
            }
        }
    }

    @ViewBuilder
    private var remoteTabsSection: some View {
        if !remoteDeviceGroups.isEmpty {
            Section(CompanionL10n.string(
                "root.device_tabs",
                fallback: "Device tabs"
            )) {
                ForEach(remoteDeviceGroups) { group in
                    Label(group.name, systemImage: group.symbol)
                        .font(.caption.weight(.semibold))
                        .foregroundStyle(.secondary)
                        .frame(minHeight: 32)
                        .accessibilityIdentifier(
                            "browser.sidebar.device.\(identifier(group.id.rawValue))"
                        )
                    ForEach(group.tabs) { tab in
                        remoteTabRow(tab)
                    }
                }
            }
        }
    }

    private var selectedWorkspace: Workspace? {
        selectedWorkspaceID.flatMap { id in
            model.snapshot.visibleWorkspaces.first { $0.id == id }
        }
    }

    private func workspaceQuickRow(_ workspace: Workspace) -> some View {
        let isSelected = selectedWorkspaceID == workspace.id
        return Button {
            onSelectWorkspace(workspace.id)
        } label: {
            HStack(spacing: 9) {
                Image(systemName: MobileWorkspaceIconPolicy.systemName(for: workspace.icon))
                    .foregroundStyle(accentTint)
                    .frame(width: 24, height: 24)
                    .accessibilityHidden(true)
                Text(workspace.name)
                    .font(.subheadline.weight(isSelected ? .semibold : .regular))
                    .lineLimit(1)
                Spacer(minLength: 8)
                if isSelected {
                    Image(systemName: "checkmark")
                        .font(.caption.weight(.bold))
                        .foregroundStyle(accentTint)
                        .accessibilityHidden(true)
                }
            }
            .frame(maxWidth: .infinity, minHeight: 36, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .listRowBackground(RoundedRectangle(cornerRadius: 13)
            .fill(isSelected ? (isPrivateBrowsing ? MobileBrowserChromeTheme.privateAccent.opacity(0.22)
                : MobileBrowserChromeTheme.selection) : Color.clear))
        .accessibilityIdentifier("browser.sidebar.workspace.\(identifier(workspace.id.rawValue))")
        .accessibilityValue(Text(isSelected ? selectedAccessibilityValue : ""))
    }

    /// Collapsed groups keep only the active tab visible (SG-U1).
    private func visibleTabs(of group: MobileSiteGroup) -> [MobileTabRecord] {
        siteGroups.isCollapsed(group)
            ? group.tabs.filter { $0.id == browser.selectedTabID }
            : group.tabs
    }

    private func workspaceName(_ spaceID: String) -> String {
        model.snapshot.visibleWorkspaces.first { MobileSiteGroupStore.spaceID($0.id) == spaceID }?.name
            ?? CompanionL10n.string("workspace.none", fallback: "No workspace")
    }

    private func localTabRow(_ tab: MobileTabRecord, grouped: Bool) -> some View {
        let isSelected = browser.selectedTabID == tab.id
        let highlighted = isSelected && !isPrivateBrowsing
        let unread = unreadTabBadgeEnabled ? tab.unreadTitle : nil
        return HStack(spacing: 0) {
            Button {
                onSelectTab(tab.id)
            } label: {
                HStack(spacing: 10) {
                    localTabIcon(tab)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(unread?.title ?? tab.displayTitle)
                            .fontWeight(isSelected ? .semibold : .regular)
                            .lineLimit(1)
                        Text(localTabSubtitle(tab))
                            .font(.caption)
                            .foregroundStyle(highlighted ? Color.white.opacity(0.85) : .secondary)
                            .lineLimit(1)
                    }
                    Spacer(minLength: 4)
                    if isSelected {
                        Image(systemName: "checkmark").font(.caption.bold()).accessibilityHidden(true)
                    }
                    if let unread {
                        MobileUnreadTabBadge(
                            unread: unread,
                            tint: tab.mode == .privateBrowsing ? .purple : accentTint
                        )
                    }
                }
                .padding(.leading, grouped ? 14 : 0)
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.sidebar.local-tab.\(identifier(tab.id))")
            .accessibilityAddTraits(isSelected ? .isSelected : [])
            Button {
                onCloseTab(tab.id)
            } label: {
                Image(systemName: "xmark")
                    .font(.caption.weight(.semibold)).foregroundStyle(highlighted ? Color.white.opacity(0.85) : .secondary)
                    .frame(width: 44, height: 44)
                    .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.sidebar.close-tab.\(identifier(tab.id))")
            .accessibilityLabel(CompanionL10n.format(
                "browser.tab.close_named", fallback: "Close %@", tab.displayTitle
            ))
        }
        .foregroundStyle(highlighted ? Color.white : .primary)
        .listRowBackground(RoundedRectangle(cornerRadius: 13)
            .fill(isSelected ? (isPrivateBrowsing ? MobileBrowserChromeTheme.privateAccent.opacity(0.22)
                : MobileBrowserChromeTheme.activeTab) : Color.clear))
        .contextMenu {
            MobileSiteGroupTabMenu(store: siteGroups, prompt: $siteGroupPrompt, tab: tab, isGrouped: grouped)
        }
    }

    @ViewBuilder
    private func localTabIcon(_ tab: MobileTabRecord) -> some View {
        Group {
            if tab.mode == .privateBrowsing {
                Image(systemName: "hand.raised.fill")
                    .foregroundStyle(.purple)
                    .frame(width: 28, height: 28)
            } else {
                MobileSiteIconView(
                    pageURL: tab.url,
                    localData: tab.faviconData,
                    size: 28,
                    cornerRadius: 6
                )
            }
        }
        .accessibilityHidden(true)
    }

    private func remoteTabRow(_ tab: RemoteTab) -> some View {
        let isActiveElsewhere = activeRemoteTabIDs.contains(tab.id)
        return Button {
            guard let url = URL(string: tab.url) else { return }
            onOpenPage(url, tab.workspaceID)
        } label: {
            HStack(spacing: 10) {
                Capsule()
                    .fill(isActiveElsewhere ? accentTint : .clear)
                    .frame(width: 3, height: 28)
                    .accessibilityHidden(true)
                MobileRemoteSiteIcon(
                    pageURL: tab.url,
                    deviceSymbol: deviceSymbol(tab.deviceKind),
                    accentTint: accentTint,
                    size: 28
                )
                .accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 2) {
                    Text(tab.title.isEmpty ? tab.url : tab.title)
                        .lineLimit(1)
                    Text(tab.workspaceName ?? CompanionL10n.string(
                        "workspace.none",
                        fallback: "No workspace"
                    ))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                }
                Spacer(minLength: 4)
                if isActiveElsewhere {
                    Label(CompanionL10n.string("browser.tabs.active_remote", fallback: "Active"),
                          systemImage: "dot.radiowaves.left.and.right")
                        .font(.caption2.weight(.semibold))
                        .foregroundStyle(accentTint)
                        .padding(.horizontal, 7).padding(.vertical, 4)
                        .background(accentTint.opacity(0.10), in: Capsule())
                        .accessibilityHidden(true)
                }
            }
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .accessibilityIdentifier(
            "browser.sidebar.remote-tab.\(identifier(tab.id.rawValue))"
        )
        .accessibilityLabel(CompanionL10n.format(
            "remote_tab.accessibility",
            fallback: "%@, %@, normal tab",
            tab.title.isEmpty ? tab.url : tab.title,
            tab.deviceName
        ))
        .accessibilityHint(CompanionL10n.string(
            "browser.sidebar.open_hint",
            fallback: "Opens in a new tab"
        ))
        .accessibilityValue(Text(isActiveElsewhere
            ? CompanionL10n.string("browser.tabs.active_remote", fallback: "Active on this device") : ""))
    }

    private var sidebarFooter: some View {
        HStack(spacing: 0) {
            Button {
                onCreateTab(browser.activeNormalWorkspaceID, selectedMode)
            } label: {
                Label(
                    CompanionL10n.string("browser.new_tab", fallback: "New Tab"),
                    systemImage: "plus"
                )
                .frame(maxWidth: .infinity, minHeight: 44)
            }
            .accessibilityIdentifier("browser.sidebar.new-tab")
            .accessibilityLabel(CompanionL10n.string("browser.new_tab", fallback: "New Tab"))
            if !isPrivateBrowsing {
                Divider().frame(height: 24)
                Button(action: onLibrary) {
                    Image(systemName: "books.vertical")
                        .frame(width: 44, height: 44)
                }
                .accessibilityIdentifier("browser.sidebar.library")
                .accessibilityLabel(CompanionL10n.string("library.title", fallback: "Library"))
                Button(action: onSettings) {
                    Image(systemName: "gearshape")
                        .frame(width: 44, height: 44)
                }
                .accessibilityIdentifier("browser.sidebar.settings")
                .accessibilityLabel(CompanionL10n.string("settings.title", fallback: "Settings"))
            }
        }
        .buttonStyle(.plain)
        .background(.thinMaterial, in: Capsule())
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .background(isPrivateBrowsing ? MobileBrowserChromeTheme.privateBackground : MobileBrowserChromeTheme.mist,
                    ignoresSafeAreaEdges: .bottom)
    }

    private var selectedWorkspaceID: WorkspaceID? {
        guard browser.selectedTab?.mode == .normal,
              let workspaceID = browser.selectedTab?.workspaceID,
              model.snapshot.visibleWorkspaces.contains(where: { $0.id == workspaceID }) else {
            return nil
        }
        return workspaceID
    }

    var contentWorkspaceID: WorkspaceID? {
        selectedWorkspaceID
    }

    private var visibleLocalTabs: [MobileTabRecord] {
        isPrivateBrowsing
            ? browser.privateTabs
            : browser.normalTabs
    }

    private var selectedMode: MobileBrowsingMode {
        browser.selectedTab?.mode ?? .normal
    }

    private var isPrivateBrowsing: Bool {
        selectedMode == .privateBrowsing
    }

    private var selectedAccessibilityValue: String {
        CompanionL10n.string("browser.tabs.selected", fallback: "Selected")
    }

    private func localTabSubtitle(_ tab: MobileTabRecord) -> String {
        let workspaceName = tab.workspaceID.flatMap { id in
            model.snapshot.visibleWorkspaces.first(where: { $0.id == id })?.name
        }
        let origin = tab.url.flatMap(URL.init(string:))?.host()
            ?? CompanionL10n.string("browser.new_tab", fallback: "New tab")
        if tab.mode == .privateBrowsing {
            return CompanionL10n.format(
                "browser.private.address",
                fallback: "Private · %@",
                origin
            )
        }
        guard let workspaceName else { return origin }
        return "\(workspaceName) · \(origin)"
    }

    private var remoteDeviceGroups: [SidebarRemoteDeviceGroup] {
        Dictionary(grouping: model.tabsFromOtherDevices, by: \.deviceID)
            .map { deviceID, tabs in
                let name = tabs.first?.deviceName
                    ?? CompanionL10n.string("device.unknown", fallback: "Device")
                let kind = tabs.first?.deviceKind ?? .iPhone
                return SidebarRemoteDeviceGroup(
                    id: deviceID,
                    name: name,
                    symbol: deviceSymbol(kind),
                    tabs: tabs
                )
            }
            .sorted {
                let comparison = $0.name.localizedCaseInsensitiveCompare($1.name)
                if comparison != .orderedSame { return comparison == .orderedAscending }
                return $0.id < $1.id
            }
    }

    /// Remote presence has no "selected" bit. The newest activity timestamp
    /// per device is the only safe, synchronised active-tab signal; rendering
    /// it here is purely decorative and never opens or focuses that tab.
    private var activeRemoteTabIDs: Set<TabID> {
        Set(Dictionary(grouping: model.tabsFromOtherDevices, by: \.deviceID).values.compactMap {
            $0.max { left, right in left.lastActiveAt < right.lastActiveAt }?.id
        })
    }

    private func deviceSymbol(_ kind: DeviceKind) -> String {
        switch kind {
        case .mac: "desktopcomputer"
        case .iPhone: "iphone"
        case .iPad: "ipad"
        case .other: "laptopcomputer.and.iphone"
        }
    }

    func identifier(_ id: UUID) -> String {
        id.uuidString.lowercased()
    }
}

private struct SidebarRemoteDeviceGroup: Identifiable {
    let id: DeviceID
    let name: String
    let symbol: String
    let tabs: [RemoteTab]
}
