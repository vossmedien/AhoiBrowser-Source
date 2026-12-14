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
    @ObservedObject private var browser: MobileBrowserController
    @State private var bookmarksPresented = false
    @State private var favoritesFailure: MobileWorkspaceFavorites.Failure?
    @ObservedObject private var siteGroups = MobileSiteGroupStore.shared
    @State private var siteGroupPrompt: MobileSiteGroupPrompt?
    @State private var siteGroupSettingsPresented = false
    /// #117 K7: folders the user closed in this list. Only the presentation
    /// changes; no tab or saved page is touched.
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
        onCloseTab: @escaping (UUID) -> Void
    ) {
        self.model = model
        self.browser = browser
        self.accentTint = accentTint
        self.onPresentCommand = onPresentCommand
        self.onSelectWorkspace = onSelectWorkspace
        self.onSelectTab = onSelectTab
        self.onOpenPage = onOpenPage
        self.onOpenTreeNode = onOpenTreeNode
        self.onCreateTab = onCreateTab
        self.onCloseTab = onCloseTab
    }

    var body: some View {
        List {
            commandSection
            if isPrivateBrowsing {
                localTabsSection
            } else {
                Section {
                    CompanionBookmarkLibraryEntry { bookmarksPresented = true }
                }
                workspaceSection
                MobileSidebarFavoritesMount(
                    model: model, browser: browser, accentTint: accentTint,
                    failure: $favoritesFailure, onOpenTreeNode: onOpenTreeNode
                ) { savedHierarchySection }
                localTabsSection
                remoteTabsSection
            }
        }
        .favoritesFailureAlert($favoritesFailure)
        .siteGroupPrompts(siteGroups, prompt: $siteGroupPrompt, settingsPresented: $siteGroupSettingsPresented, workspaces: model.snapshot.visibleWorkspaces)
        .listStyle(.sidebar)
        .scrollContentBackground(.hidden)
        .background(isPrivateBrowsing
                    ? MobileBrowserChromeTheme.privateBackground
                    : accentTint.opacity(0.055))
        .navigationTitle(isPrivateBrowsing
                         ? CompanionL10n.string("browser.private", fallback: "Private")
                         : "AhoiBrowser")
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                Button {
                    onCreateTab(contentWorkspaceID, selectedMode)
                } label: {
                    Image(systemName: "plus")
                        .frame(width: 44, height: 44)
                        .contentShape(Rectangle())
                }
                .hoverEffect(.highlight)
                .accessibilityIdentifier("browser.sidebar.new-tab")
                .accessibilityLabel(CompanionL10n.string(
                    "browser.new_tab",
                    fallback: "New tab"
                ))
            }
        }
        .tint(accentTint)
        .sheet(isPresented: $bookmarksPresented) {
            BookmarkLibraryView(model: model, openURL: OpenURLAction { url in
                onOpenPage(url, contentWorkspaceID)
                return .handled
            })
        }
        .environment(\.colorScheme, isPrivateBrowsing ? .dark : colorScheme)
    }

    private var commandSection: some View {
        Section {
            Button(action: onPresentCommand) {
                HStack(spacing: 10) {
                    Image(systemName: "magnifyingglass")
                        .foregroundStyle(accentTint)
                        .accessibilityHidden(true)
                    Text(CompanionL10n.string(
                        "browser.focus.search",
                        fallback: "Search, address or command"
                    ))
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    Spacer(minLength: 4)
                    Text("⌘L")
                        .font(.caption.monospaced())
                        .foregroundStyle(.tertiary)
                        .accessibilityHidden(true)
                }
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.sidebar.command")
            .accessibilityLabel(CompanionL10n.string(
                "browser.focus.search",
                fallback: "Search, address or command"
            ))
        }
    }

    @ViewBuilder
    private var workspaceSection: some View {
        Section(CompanionL10n.string("root.workspaces", fallback: "Workspaces")) {
            if model.snapshot.visibleWorkspaces.isEmpty,
               model.separatedWorkspaces.entries.isEmpty {
                sidebarEmptyRow(
                    CompanionL10n.string(
                        "browser.sidebar.workspaces.empty",
                        fallback: "No workspaces yet"
                    ),
                    symbol: "square.stack.3d.up.slash"
                )
            } else {
                ForEach(model.snapshot.visibleWorkspaces) { workspace in
                    let isSelected = selectedWorkspaceID == workspace.id
                    Button {
                        onSelectWorkspace(workspace.id)
                    } label: {
                        HStack(spacing: 10) {
                            workspaceIcon(workspace)
                            Text(workspace.name)
                                .fontWeight(isSelected ? .semibold : .regular)
                                .lineLimit(1)
                            Spacer(minLength: 8)
                            if isSelected {
                                Image(systemName: "checkmark.circle.fill")
                                    .foregroundStyle(accentTint)
                                    .accessibilityHidden(true)
                            }
                        }
                        .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .hoverEffect(.highlight)
                    .listRowBackground(isSelected ? accentTint.opacity(0.13) : Color.clear)
                    .accessibilityIdentifier(
                        "browser.sidebar.workspace.\(identifier(workspace.id.rawValue))"
                    )
                    .accessibilityValue(Text(isSelected ? selectedAccessibilityValue : ""))
                }
            }
            SeparatedWorkspaceRows(
                coordinator: model.separatedWorkspaces,
                accentTint: accentTint,
                onOpen: onSelectWorkspace
            )
        }
    }

    @ViewBuilder
    private var localTabsSection: some View {
        let projection = siteGroups.project(visibleLocalTabs)
        let closedGroup = siteGroups.closedGroupTabs(in: browser)
        Section(CompanionL10n.string(
            "browser.sidebar.local_tabs",
            fallback: "Tabs on This Device"
        )) {
            if visibleLocalTabs.isEmpty {
                sidebarEmptyRow(
                    CompanionL10n.string(
                        "browser.sidebar.local_tabs.empty",
                        fallback: "No open tabs"
                    ),
                    symbol: "rectangle.on.rectangle.slash"
                )
            } else {
                let mixedSpaces = Set(visibleLocalTabs.map(\.workspaceID)).count > 1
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
    }

    @ViewBuilder
    private var remoteTabsSection: some View {
        Section(CompanionL10n.string(
            "root.device_tabs",
            fallback: "Device tabs"
        )) {
            if remoteDeviceGroups.isEmpty {
                sidebarEmptyRow(
                    CompanionL10n.string(
                        "browser.sidebar.device_tabs.empty",
                        fallback: "No synced device tabs"
                    ),
                    symbol: "laptopcomputer.and.iphone"
                )
            } else {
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

    private func workspaceIcon(_ workspace: Workspace) -> some View {
        Image(systemName: MobileWorkspaceIconPolicy.systemName(for: workspace.icon))
        .font(.body.weight(.semibold))
        .foregroundStyle(accentTint)
        .frame(width: 32, height: 32)
        .background(accentTint.opacity(0.11), in: RoundedRectangle(cornerRadius: 9))
        .accessibilityHidden(true)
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
        let unread = unreadTabBadgeEnabled ? tab.unreadTitle : nil
        return Button {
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
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 4)
                if let unread {
                    MobileUnreadTabBadge(
                        unread: unread,
                        tint: tab.mode == .privateBrowsing ? .purple : accentTint
                    )
                }
                if isSelected {
                    Image(systemName: "checkmark.circle.fill")
                        .foregroundStyle(tab.mode == .privateBrowsing ? .purple : accentTint)
                        .accessibilityHidden(true)
                }
            }
            .padding(.leading, grouped ? 14 : 0)
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .hoverEffect(.highlight)
        .listRowBackground(isSelected ? accentTint.opacity(0.13) : Color.clear)
        .contextMenu {
            MobileSiteGroupTabMenu(store: siteGroups, prompt: $siteGroupPrompt, tab: tab, isGrouped: grouped)
        }
        .accessibilityIdentifier("browser.sidebar.local-tab.\(identifier(tab.id))")
        .accessibilityValue(Text(isSelected ? selectedAccessibilityValue : ""))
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
        Button {
            guard let url = URL(string: tab.url) else { return }
            onOpenPage(url, tab.workspaceID)
        } label: {
            HStack(spacing: 10) {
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
    }

    func sidebarEmptyRow(_ title: String, symbol: String) -> some View {
        Label(title, systemImage: symbol)
            .font(.caption)
            .foregroundStyle(.secondary)
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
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
        Dictionary(grouping: model.snapshot.visibleRemoteTabs, by: \.deviceID)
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
