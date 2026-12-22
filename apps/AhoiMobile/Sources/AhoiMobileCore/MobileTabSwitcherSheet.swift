import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

struct MobileTabSwitcherSheet: View {
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @Environment(\.accessibilityVoiceOverEnabled) private var voiceOverEnabled
    @ObservedObject var companionModel: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    @Binding var isPresented: Bool
    @Binding var selectedMode: MobileBrowsingMode
    @Binding var renameTab: MobileTabRecord?
    @Binding var renameText: String
    @Binding var siteGroupSettingsPresented: Bool
    let showsHierarchy: Bool
    @Binding var collapsedFolders: Set<TreeNodeID>
    let onSelectWorkspace: (WorkspaceID) -> Void
    @State private var tabEditMode: EditMode = .inactive
    @State private var undoClock = Date()
    @ObservedObject var siteGroups = MobileSiteGroupStore.shared
    @State var siteGroupPrompt: MobileSiteGroupPrompt?
    @AppStorage(MobileBrowserPreferences.unreadTabBadgeKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var unreadTabBadgeEnabled = false

    @Environment(\.verticalSizeClass) private var heightClass
    @State private var tabsOnly = false
    @State private var showsGrid = false
    @State private var isSearching = false
    @State private var query = ""
    @State private var workspaceID: WorkspaceID?
    @State private var favoritesFailure: MobileWorkspaceFavorites.Failure?
    @State var selectedTabIDs = Set<UUID>()
    @State private var showsDuplicateReview = false
    @ObservedObject var snoozes = MobileTabSnoozeStore.shared
    let onPresent: (MobilePresentation) -> Void
    let onOpenTreeNode: (TreeNodeID) -> Void
    let onCreate: (WorkspaceID?, MobileBrowsingMode) -> Void

    var body: some View {
        let closedGroup = siteGroups.closedGroupTabs(in: browser)
        NavigationStack {
            List {
                if isSearching {
                    let matches = searchResults
                    if matches.isEmpty {
                        ContentUnavailableView.search(text: query)
                    } else {
                        ForEach(matches) { tab in tabRow(tab) }
                    }
                } else if selectedMode == .normal {
                    normalSections
                } else if !browser.privateTabs.isEmpty {
                    Section(CompanionL10n.string("tabs.open.private", fallback: "Private tabs")) {
                        tabCards(browser.privateTabs)
                    }
                } else {
                    ContentUnavailableView(
                        CompanionL10n.string("browser.tabs.private.empty", fallback: "No private tabs"),
                        systemImage: "hand.raised"
                    )
                }

                if !isSearching, !closedGroup.isEmpty, selectedMode == .normal {
                    Section {
                        Button {
                            siteGroups.reopenClosedGroup(in: browser)
                            dismissSwitcher()
                            Task {
                                await companionModel.reconcilePublishedMobileTabs(browser.normalTabs)
                            }
                        } label: {
                            Label(CompanionL10n.format(
                                closedGroup.count == 1 ? "sitegroups.reopen.one" : "sitegroups.reopen",
                                fallback: "Reopen %d tabs", closedGroup.count
                            ), systemImage: "arrow.uturn.backward")
                            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading).contentShape(Rectangle())
                        }
                        .buttonStyle(.plain).foregroundStyle(.tint)
                        .listRowBackground(Color.clear)
                        .accessibilityIdentifier("browser.sitegroup.reopen")
                    }
                }

                if !isSearching, let closed = browser.recentlyClosedTab,
                   closed.mode == selectedMode,
                   closeUndoRemaining(browser) > 0 {
                    Section {
                        Button {
                            browser.undoClose()
                            dismissSwitcher()
                            Task {
                                await companionModel.reconcilePublishedMobileTabs(browser.normalTabs)
                            }
                        } label: {
                            Label(
                                CompanionL10n.format(
                                    "browser.undo_close",
                                    fallback: "Reopen %@",
                                    closed.displayTitle
                                ),
                                systemImage: "arrow.uturn.backward"
                            )
                        }
                        .buttonStyle(.plain).foregroundStyle(.tint)
                        .listRowBackground(Color.clear)
                        .accessibilityIdentifier("browser.tabs.undo-close")
                    }
                    // Hides the offer once the window has passed.
                    .task(id: closed.id) {
                        try? await Task.sleep(for: .seconds(closeUndoRemaining(browser)))
                        undoClock = Date()
                    }
                }

                if !isSearching, workspaceID == nil, selectedMode == .normal {
                    MobileTabOrganizationSelectionBar(
                        tabs: selectedTabs, model: companionModel, browser: browser,
                        snoozes: snoozes, clearSelection: { selectedTabIDs.removeAll() }
                    )
                    MobileProjectSessionsSection(model: companionModel, browser: browser)
                    MobileTabSnoozedSection(store: snoozes, tabs: browser.normalTabs)
                    MobileTabArchiveSection(companionModel: companionModel, browser: browser) {
                        dismissSwitcher()
                    }
                }
            }
            .accessibilityIdentifier(tabEditMode.isEditing ? "browser.tabs.reorder-list" : "browser.tabs.list")
            .listStyle(.plain)
            .listSectionSpacing(.compact)
            .scrollContentBackground(.hidden)
            .scrollDismissesKeyboard(.immediately)
            .background(selectedMode == .normal ? MobileBrowserChromeTheme.mist : MobileBrowserChromeTheme.privateBackground)
            .id(tabsOnly)
            .onChange(of: browser.selectedTab?.workspaceID) { tabsOnly = false }
            .safeAreaInset(edge: .top, spacing: 0) { navigationHeader }
            .safeAreaInset(edge: .bottom, spacing: 0) {
                if !tabEditMode.isEditing && !isSearching {
                    MobileTabShelf(isPrivate: selectedMode == .privateBrowsing, onCreate: createTab, onPresent: onPresent)
                }
            }
            .favoritesFailureAlert($favoritesFailure)
            .siteGroupPrompts(siteGroups, prompt: $siteGroupPrompt, settingsPresented: $siteGroupSettingsPresented, workspaces: companionModel.snapshot.visibleWorkspaces)
            .navigationDestination(isPresented: Binding(
                get: { renameTab != nil },
                set: { presented in
                    if !presented { renameTab = nil }
                }
            )) {
                if let renameTab {
                    renameTabPage(renameTab)
                }
            }
            .navigationDestination(isPresented: $showsDuplicateReview) {
                MobileTabDuplicateReview(groups: MobileTabOrganization.duplicateGroups(in: visibleNormalTabs)) { tab in
                    browser.select(tab.id)
                    showsDuplicateReview = false
                    dismissSwitcher()
                }
            }
            .toolbar(.hidden, for: .navigationBar)
        }
        .presentationDetents([.large])
        .presentationDragIndicator(.visible)
        .environment(\.colorScheme, selectedMode == .privateBrowsing ? .dark : colorScheme)
        .tint(selectedMode == .privateBrowsing ? MobileBrowserChromeTheme.privateAccent : MobileBrowserChromeTheme.lagoon)
        .environment(\.editMode, $tabEditMode)
        .onChange(of: companionModel.snapshot.visibleWorkspaces.map(\.id)) { _, ids in
            if let workspaceID, !ids.contains(workspaceID) { self.workspaceID = nil }
        }
        .onChange(of: selectedMode) { _, _ in
            isSearching = false
            query = ""
            tabEditMode = .inactive
            selectedTabIDs.removeAll()
        }
        .onChange(of: browser.normalTabs.map(\.id)) { _, ids in
            snoozes.prune(knownNormalIDs: Set(ids))
            selectedTabIDs.formIntersection(Set(ids))
        }
        .onChange(of: isPresented) { _, presented in
            if !presented {
                tabEditMode = .inactive
                renameTab = nil
                renameText = ""
                siteGroupSettingsPresented = false
                selectedTabIDs.removeAll()
            }
        }
        .onKeyPress(.escape) {
            cancelTopmost()
            return .handled
        }
        .accessibilityAction(.escape) { cancelTopmost() }
    }

    private var offersFolderNavigation: Bool {
        showsHierarchy && selectedMode == .normal && heightClass != .compact && !showsGrid
            && !isSearching && !tabEditMode.isEditing && (workspaceID == nil || workspaceID == browser.selectedTab?.workspaceID)
            && MobileSidebarNavigation.hasFolders(companionModel, browser: browser)
    }

    /// The hierarchy already represents this Workspace's saved pages. Keeping
    /// their live copies in a second section makes one page look like two
    /// independent tabs. Temporary tabs continue below the tree.
    private var hierarchyWorkspaceID: WorkspaceID? {
        guard showsHierarchy, !(tabsOnly && offersFolderNavigation),
              !tabEditMode.isEditing, !showsGrid,
              (workspaceID == nil || workspaceID == browser.selectedTab?.workspaceID),
              let tab = browser.selectedTab, tab.mode == .normal,
              let id = tab.workspaceID,
              companionModel.snapshot.visibleWorkspaces.contains(where: { $0.id == id }),
              !browser.isSeparatedWorkspace(id) else { return nil }
        return id
    }

    private var navigationHeader: some View {
        VStack(spacing: 6) {
            MobileTabNavigation(
                spaces: selectedMode == .normal ? companionModel.snapshot.visibleWorkspaces : [],
                workspaceID: Binding(get: { workspaceID }, set: { id in
                    workspaceID = id
                    if let id, id != browser.selectedTab?.workspaceID || browser.selectedTab?.mode != .normal {
                        onSelectWorkspace(id)
                    }
                }), query: $query, isSearching: $isSearching,
                showsGrid: $showsGrid, editing: $tabEditMode, isPrivate: selectedMode == .privateBrowsing,
                canEdit: selectedMode == .normal ? !browser.normalTabs.isEmpty : !browser.privateTabs.isEmpty,
                ownsCancel: renameTab == nil && !siteGroupSettingsPresented,
                onReviewDuplicates: selectedMode == .normal && !MobileTabOrganization.duplicateGroups(in: visibleNormalTabs).isEmpty
                    ? { showsDuplicateReview = true } : nil,
                onDone: dismissSwitcher
            )
            MobileTabModePicker(selectedMode: $selectedMode)
            if offersFolderNavigation {
                MobileSidebarNavigation(tabsOnly: $tabsOnly, count: searchResults.count)
            }
        }
        .padding(.bottom, 4)
        .contentShape(Rectangle())
        .highPriorityGesture(DragGesture(minimumDistance: 14).onEnded { drag in
            if showsHierarchy, drag.translation.width < -32, abs(drag.translation.height) < 30 { dismissSwitcher() }
        })
        .background(selectedMode == .normal ? MobileBrowserChromeTheme.mist : MobileBrowserChromeTheme.privateBackground)
    }

    private func createTab() {
        let target = workspaceID ?? browser.activeNormalWorkspaceID
        onCreate(selectedMode == .normal ? target : nil, selectedMode)
    }

    private var searchResults: [MobileTabRecord] {
        let term = query.trimmingCharacters(in: .whitespacesAndNewlines)
        let tabs = selectedMode == .normal ? visibleNormalTabs : browser.privateTabs
        return tabs.filter {
            (selectedMode == .privateBrowsing || workspaceID == nil || $0.workspaceID == workspaceID)
                && (term.isEmpty || $0.displayTitle.localizedStandardContains(term)
                    || $0.url?.localizedStandardContains(term) == true)
        }
    }

    @ViewBuilder private var normalSections: some View {
        let enabled = showsHierarchy && !(tabsOnly && offersFolderNavigation) && !tabEditMode.isEditing
            && (workspaceID == nil || workspaceID == browser.selectedTab?.workspaceID)
        MobileSidebarFavoritesMount(
            model: companionModel, browser: browser, accentTint: MobileBrowserChromeTheme.lagoon,
            enabled: enabled, showsEmptyFavorites: false, failure: $favoritesFailure,
            onOpenTreeNode: { node in onOpenTreeNode(node); dismissSwitcher() }
        ) { visible in
            let id = visible ? hierarchyWorkspaceID : nil
            let live = MobileSidebarSavedHierarchy.liveTabs(in: id, model: companionModel, tabs: visibleNormalTabs)
            if let id {
                MobileSidebarSavedHierarchy(
                    model: companionModel, contentWorkspaceID: id, collapsedFolderIDs: $collapsedFolders,
                    accentTint: MobileBrowserChromeTheme.lagoon,
                    onOpenTreeNode: { node in onOpenTreeNode(node); dismissSwitcher() },
                    savedTabs: live, activeTreeNodeID: browser.selectedTab?.treeNodeID,
                    liveTabRow: { AnyView(tabRow($0)) },
                    onDropTab: moveTabToFolder, onDropRoot: moveTabToWorkspace
                )
            }
            openSections(excluding: Set(live.values.map(\.id)))
        }
    }

    @ViewBuilder private func openSections(excluding represented: Set<UUID>) -> some View {
        let spaces = companionModel.snapshot.visibleWorkspaces
        if visibleNormalTabs.isEmpty || (workspaceID != nil && !visibleNormalTabs.contains { $0.workspaceID == workspaceID }) {
            ContentUnavailableView(CompanionL10n.string("tabs.none", fallback: "No open tabs"), systemImage: "sidebar.left")
        }
        ForEach(spaces) { workspace in
            if workspaceID == nil || workspaceID == workspace.id {
                tabSections(visibleNormalTabs.filter { $0.workspaceID == workspace.id },
                            workspaceName: workspace.name, workspaceID: workspace.id,
                            spaceID: MobileSiteGroupStore.spaceID(workspace.id),
                            excludedSavedTabIDs: represented)
            }
        }
        if workspaceID == nil {
            tabSections(unassignedNormalTabs, workspaceName: spaces.isEmpty ? "" :
                CompanionL10n.string("browser.tabs.unassigned", fallback: "No workspace"), workspaceID: nil)
            if !tabEditMode.isEditing && !visibleNormalTabs.isEmpty {
                MobileTabCloseAllBar(companionModel: companionModel, browser: browser, siteGroups: siteGroups)
                    .listRowInsets(EdgeInsets()).listRowSeparator(.hidden).listRowBackground(Color.clear)
            }
        }
        if !tabEditMode.isEditing && !showsGrid && !(tabsOnly && offersFolderNavigation) {
            MobileSyncedTemporaryTabs(model: companionModel, browser: browser, workspace: workspaceID,
                                      didOpen: dismissSwitcher)
        }
    }

    private func closeUndoRemaining(_ browser: MobileBrowserController) -> TimeInterval {
        guard let closedAt = browser.recentlyClosedAt else { return 0 }
        return max(0, MobileBrowserController.closeUndoWindow - Date().timeIntervalSince(closedAt))
    }

    private func cancelTopmost() {
        if renameTab != nil {
            renameTab = nil
        } else if siteGroupSettingsPresented {
            // An unsaved rule draft ends only with the editor's Save or Cancel.
            if !siteGroups.editorHasUnsavedDraft { siteGroupSettingsPresented = false }
        } else {
            dismissSwitcher()
        }
    }

    @ViewBuilder
    private func tabSections(
        _ tabs: [MobileTabRecord],
        workspaceName: String,
        workspaceID: WorkspaceID? = nil,
        spaceID: String = "",
        excludedSavedTabIDs: Set<UUID> = []
    ) -> some View {
        let saved = tabs.filter { $0.isSaved && !excludedSavedTabIDs.contains($0.id) }
        let temporary = tabs.filter { !$0.isSaved }
        if !saved.isEmpty {
            Section {
                tabCards(saved)
            } header: {
                MobileTabWorkspaceDropHeader(title: tabSectionTitle(
                    workspaceName: workspaceName,
                    kind: CompanionL10n.string("browser.tabs.saved", fallback: "Saved")
                ), workspaceID: workspaceID,
                   acceptsDrop: workspaceID.map { !browser.isSeparatedWorkspace($0) } ?? true,
                   onDrop: moveTabToWorkspace)
            }
        }
        let projection = siteGroups.project(temporary, scope: [spaceID])
        ForEach(projection.groups) { group in
            let visible = siteGroups.isCollapsed(group)
                ? group.tabs.filter { $0.id == browser.selectedTabID }
                : group.tabs
            Section {
                MobileSiteGroupHeaderRow(store: siteGroups, prompt: $siteGroupPrompt, settingsPresented: $siteGroupSettingsPresented, group: group, spaceName: nil) {
                    Task { await siteGroups.closeAll(group, in: browser, model: companionModel) }
                }
                // SG-O2: manual order inside a group is the tab order itself.
                tabCards(visible, grouped: true)
            }
        }
        if !projection.ungrouped.isEmpty {
            Section {
                tabCards(projection.ungrouped)
            } header: {
                MobileTabWorkspaceDropHeader(title: tabSectionTitle(
                    workspaceName: workspaceName,
                    kind: CompanionL10n.string("browser.tabs.temporary", fallback: "Temporary")
                ), workspaceID: workspaceID,
                   acceptsDrop: workspaceID.map { !browser.isSeparatedWorkspace($0) } ?? true,
                   onDrop: moveTabToWorkspace)
            }
        }
    }

    /// Reordering belongs to edit mode (Manage). Outside it, `onMove` makes
    /// the iPad's list lift a row for a drag on long press, racing the row's
    /// context menu: UIKit's drag lift paused its property animator and never
    /// finished it, so the app never reported idle again and every later UI
    /// test action waited 60 s (#51 K1). The iPhone has no list drag outside
    /// edit mode, so both now behave alike.
    private func reorder(_ ids: [UUID]) -> ((IndexSet, Int) -> Void)? {
        guard tabEditMode.isEditing else { return nil }
        return { source, destination in
            browser.reorderTabs(ids, fromOffsets: source, toOffset: destination)
        }
    }

    private var usesListPresentation: Bool {
        !showsGrid || tabEditMode.isEditing || dynamicTypeSize.isAccessibilitySize ||
            voiceOverEnabled
    }

    @ViewBuilder
    private func tabCards(_ tabs: [MobileTabRecord], grouped: Bool = false) -> some View {
        if usesListPresentation {
            ForEach(tabs) { tab in tabRow(tab, grouped: grouped) }
                .onMove(perform: reorder(tabs.map(\.id)))
        } else {
            MobileTabSwitcherGrid(
                previews: browser.tabPreviews,
                tabs: tabs,
                selectedTabID: browser.selectedTabID,
                unreadTabBadgeEnabled: unreadTabBadgeEnabled,
                isMuted: browser.isTabMuted,
                isSplitMember: { tab in
                    tab.treeNodeID.map {
                        MobileSplitLayout.live(containing: $0, in: companionModel.snapshot) != nil
                    } ?? false
                },
                onSelect: { selectOrToggle($0) },
                onClose: { closeTab($0.id) },
                onUnmute: { browser.setTabMuted($0.id, false) }
            ) { tab in
                tabContextMenu(tab, grouped: grouped)
            }
        }
    }

    private func tabSectionTitle(workspaceName: String, kind: String) -> String {
        guard !workspaceName.isEmpty, workspaceID == nil else { return kind }
        return CompanionL10n.format("browser.tabs.section", fallback: "%@ · %@", workspaceName, kind)
    }

    private func tabRow(_ tab: MobileTabRecord, grouped: Bool = false) -> some View {
        let isSelected = browser.selectedTabID == tab.id
        let isMarked = selectedTabIDs.contains(tab.id)
        let highlighted = isSelected && tab.mode == .normal
        let rowTint = tab.mode == .privateBrowsing ? MobileBrowserChromeTheme.privateAccent : MobileBrowserChromeTheme.lagoon
        let unread = unreadTabBadgeEnabled ? tab.unreadTitle : nil
        return tabRowLayout {
            Button {
                selectOrToggle(tab)
            } label: {
                HStack(spacing: 10) {
                    tabIcon(tab).foregroundStyle(Color.primary)
                        .frame(width: 32, height: 32)
                        .background(Color(uiColor: .secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: 9))
                    VStack(alignment: .leading, spacing: 2) {
                        HStack(spacing: 5) {
                            Text(unread?.title ?? tab.displayTitle)
                                .fontWeight(isSelected ? .semibold : .regular)
                                .lineLimit(dynamicTypeSize.isAccessibilitySize ? nil : 1)
                            if tab.isSaved {
                                Image(systemName: "bookmark.fill")
                                    .font(.caption2)
                                    .foregroundStyle(.tint)
                                    .accessibilityHidden(true)
                            }
                            MobileTabSplitBadge(isSplitMember: tab.treeNodeID.map {
                                MobileSplitLayout.live(containing: $0, in: companionModel.snapshot) != nil
                            } ?? false)
                        }
                        if let url = tab.url, url != tab.displayTitle {
                            Text(url).font(.caption).foregroundStyle(highlighted ? Color.white.opacity(0.85) : .secondary).lineLimit(1).truncationMode(.middle)
                        }
                    }
                    Spacer()
                    if let unread {
                        MobileUnreadTabBadge(unread: unread, tint: rowTint)
                    }
                    if isSelected {
                        Image(systemName: "checkmark")
                            .font(.caption.bold())
                            .foregroundStyle(highlighted ? .white : rowTint)
                            .accessibilityHidden(true)
                    }
                    if isMarked {
                        Image(systemName: "checkmark.circle.fill")
                            .foregroundStyle(rowTint)
                            .accessibilityHidden(true)
                    }
                }
                .multilineTextAlignment(.leading)
                .padding(.horizontal, 6)
                .padding(.vertical, 6)
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.tab-row.\(tab.id.uuidString.lowercased())")
            .accessibilityValue(Text(isSelected
                ? CompanionL10n.string("browser.tabs.selected", fallback: "Selected")
                : ""))
            HStack(spacing: 4) {
                MobileTabMuteIndicator(browser: browser, tab: tab)
                if tabEditMode.isEditing {
                    Button {
                        beginRename(tab)
                    } label: {
                        Image(systemName: "pencil")
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .accessibilityLabel(CompanionL10n.format(
                        "browser.tab.rename_named",
                        fallback: "Rename %@",
                        tab.displayTitle
                    ))
                    .accessibilityIdentifier(
                        "browser.tab-rename.\(tab.id.uuidString.lowercased())"
                    )
                    .buttonStyle(.borderless)
                }
                Button(role: .destructive) {
                    closeTab(tab.id)
                } label: {
                    Image(systemName: "xmark").font(.subheadline.weight(.medium))
                        .foregroundStyle(highlighted ? Color.white : .secondary)
                        .frame(width: 44, height: 44)
                        .contentShape(Rectangle())
                }
                .accessibilityLabel(CompanionL10n.format(
                    "browser.tab.close_named",
                    fallback: "Close %@",
                    tab.displayTitle
                ))
                .accessibilityIdentifier("browser.tab-close.\(tab.id.uuidString.lowercased())")
                .buttonStyle(.borderless)
            }
            .frame(maxWidth: dynamicTypeSize.isAccessibilitySize ? .infinity : nil, alignment: .trailing)
        }
        .foregroundStyle(highlighted ? Color.white : .primary).tint(highlighted ? .white : rowTint)
        .listRowInsets(EdgeInsets(top: 1, leading: 16, bottom: 1, trailing: 12))
        .listRowSeparator(.hidden)
        .listRowBackground(
            RoundedRectangle(cornerRadius: 14)
                .fill(isSelected ? (tab.mode == .normal ? MobileBrowserChromeTheme.activeTab : rowTint.opacity(0.23)) : (isMarked ? rowTint.opacity(0.12) : Color.clear))
                .padding(.horizontal, 10).padding(.vertical, 1)
        )
        .contextMenu { tabContextMenu(tab, grouped: grouped) }
        .onDrag { tabDragProvider(tab) }
        .gesture(MobileTwoFingerTabSelection { toggleSelection(tab.id) })
    }

    private var tabRowLayout: AnyLayout {
        dynamicTypeSize.isAccessibilitySize
            ? AnyLayout(VStackLayout(alignment: .leading, spacing: 4))
            : AnyLayout(HStackLayout(spacing: 4))
    }

    private func closeTab(_ id: UUID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }) else { return }
        guard tab.mode == .normal else { browser.close(id); return }
        Task { await companionModel.closePublishedMobileTab(tab) {
            if browser.tabs.first(where: { $0.id == id })?.presenceID == tab.presenceID { browser.close(id) }
        } }
    }

    func publishTab(_ id: UUID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }),
              tab.mode == .normal else { return }
        Task { await companionModel.publishMobileTab(tab) }
    }

    func beginRename(_ tab: MobileTabRecord) {
        guard isPresented,
              let currentTab = browser.tabs.first(where: { $0.id == tab.id }) else {
            return
        }
        // Keep the tapped trailing action structurally alive while the
        // navigation destination is pushed. Removing it synchronously lets
        // SwiftUI reuse the same List slot for the adjacent close button and
        // can deliver the in-flight tap to that destructive action.
        renameText = currentTab.displayTitle
        renameTab = currentTab
    }

    func dismissSwitcher() {
        tabEditMode = .inactive
        renameTab = nil
        renameText = ""
        siteGroupSettingsPresented = false
        selectedTabIDs.removeAll()
        isPresented = false
    }

    private var unassignedNormalTabs: [MobileTabRecord] {
        let workspaceIDs = Set(companionModel.snapshot.visibleWorkspaces.map(\.id))
        return visibleNormalTabs.filter { tab in
            guard let workspaceID = tab.workspaceID else { return true }
            return !workspaceIDs.contains(workspaceID)
        }
    }

}
