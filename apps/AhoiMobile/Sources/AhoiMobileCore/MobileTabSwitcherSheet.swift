import Foundation
import SwiftUI
import UIKit
import AhoiCloudKitSpike

struct MobileTabSwitcherSheet: View {
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @Environment(\.accessibilityVoiceOverEnabled) private var voiceOverEnabled
    @ObservedObject private var companionModel: CompanionAppModel
    @ObservedObject private var browser: MobileBrowserController
    @Binding private var isPresented: Bool
    @Binding private var selectedMode: MobileBrowsingMode
    @Binding private var renameTab: MobileTabRecord?
    @Binding private var renameText: String
    @Binding private var siteGroupSettingsPresented: Bool
    @State private var tabEditMode: EditMode = .inactive
    @ObservedObject private var siteGroups = MobileSiteGroupStore.shared
    @State private var siteGroupPrompt: MobileSiteGroupPrompt?
    @AppStorage(MobileBrowserPreferences.unreadTabBadgeKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var unreadTabBadgeEnabled = false

    init(
        companionModel: CompanionAppModel,
        browser: MobileBrowserController,
        isPresented: Binding<Bool>,
        selectedMode: Binding<MobileBrowsingMode>,
        renameTab: Binding<MobileTabRecord?>,
        renameText: Binding<String>,
        siteGroupSettingsPresented: Binding<Bool>
    ) {
        _companionModel = ObservedObject(wrappedValue: companionModel)
        _browser = ObservedObject(wrappedValue: browser)
        _isPresented = isPresented
        _selectedMode = selectedMode
        _renameTab = renameTab
        _renameText = renameText
        _siteGroupSettingsPresented = siteGroupSettingsPresented
    }

    var body: some View {
        let closedGroup = siteGroups.closedGroupTabs(in: browser)
        NavigationStack {
            List {
                Section {
                    Picker("", selection: $selectedMode) {
                        Text(CompanionL10n.string(
                            "browser.tabs.normal",
                            fallback: "Tabs"
                        )).tag(MobileBrowsingMode.normal)
                        Text(CompanionL10n.string(
                            "browser.tabs.private",
                            fallback: "Private"
                        )).tag(MobileBrowsingMode.privateBrowsing)
                    }
                    .pickerStyle(.segmented)
                    .labelsHidden()
                    .accessibilityLabel(CompanionL10n.string(
                        "browser.tabs.mode",
                        fallback: "Browsing mode"
                    ))
                    .accessibilityIdentifier("browser.tabs.mode")
                    .frame(minHeight: 44)
                }

                if selectedMode == .normal {
                    ForEach(companionModel.snapshot.visibleWorkspaces) { workspace in
                        let workspaceTabs = browser.normalTabs.filter {
                            $0.workspaceID == workspace.id
                        }
                        tabSections(workspaceTabs, workspaceName: workspace.name,
                                    spaceID: MobileSiteGroupStore.spaceID(workspace.id))
                    }
                    tabSections(
                        unassignedNormalTabs,
                        workspaceName: CompanionL10n.string(
                            "browser.tabs.unassigned",
                            fallback: "No workspace"
                        )
                    )
                } else if !browser.privateTabs.isEmpty {
                    Section(CompanionL10n.string(
                        "browser.tabs.private",
                        fallback: "Private"
                    )) {
                        tabCards(browser.privateTabs)
                    }
                } else {
                    Section {
                        ContentUnavailableView(
                            CompanionL10n.string(
                                "browser.tabs.private.empty",
                                fallback: "No Private Tabs"
                            ),
                            systemImage: "hand.raised"
                        )
                    }
                }

                if !closedGroup.isEmpty, selectedMode == .normal {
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
                        }
                        .accessibilityIdentifier("browser.sitegroup.reopen")
                    }
                }

                if let closed = browser.recentlyClosedTab,
                   closed.mode == selectedMode {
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
                        .accessibilityIdentifier("browser.tabs.undo-close")
                    }
                }

                if selectedMode == .normal {
                    MobileTabArchiveSection(companionModel: companionModel, browser: browser) {
                        dismissSwitcher()
                    }
                }
            }
            .accessibilityIdentifier(
                tabEditMode.isEditing
                    ? "browser.tabs.reorder-list"
                    : "browser.tabs.list"
            )
            .safeAreaInset(edge: .bottom) {
                if selectedMode == .normal, !tabEditMode.isEditing, !browser.normalTabs.isEmpty {
                    MobileTabCloseAllBar(companionModel: companionModel, browser: browser, siteGroups: siteGroups)
                }
            }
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
            .navigationTitle(selectedMode == .privateBrowsing
                ? CompanionL10n.string("browser.tabs.private", fallback: "Private")
                : CompanionL10n.string("browser.tabs.title", fallback: "Tabs"))
            .toolbar {
                ToolbarItem(placement: .topBarLeading) {
                    Button(CompanionL10n.string("action.done", fallback: "Done")) {
                        dismissSwitcher()
                    }
                    // Escape and Command-Period as a key command: `onKeyPress`
                    // below only sees a literal Escape while a view inside
                    // the sheet has focus, which the tab list never takes.
                    // The rename page and the group settings on top own the
                    // cancel key while they are open.
                    .keyboardShortcut(renameTab == nil && !siteGroupSettingsPresented ? .cancelAction : nil)
                    .frame(minHeight: 44)
                    .accessibilityIdentifier("browser.tabs.done")
                }
                ToolbarItemGroup(placement: .topBarTrailing) {
                    if selectedMode == .normal || !browser.privateTabs.isEmpty {
                        Button {
                            tabEditMode = tabEditMode.isEditing ? .inactive : .active
                        } label: {
                            Text(CompanionL10n.string(
                                tabEditMode.isEditing ? "action.done" : "action.manage",
                                fallback: tabEditMode.isEditing ? "Done" : "Manage"
                            ))
                        }
                        .frame(minHeight: 44)
                        .accessibilityIdentifier("browser.tabs.edit")
                    }
                    Menu {
                        Button {
                            _ = browser.createTab(mode: selectedMode)
                            dismissSwitcher()
                        } label: {
                            Label(
                                selectedMode == .privateBrowsing
                                    ? CompanionL10n.string(
                                        "browser.new_private_tab",
                                        fallback: "New private tab"
                                    )
                                    : CompanionL10n.string(
                                        "browser.new_tab",
                                        fallback: "New tab"
                                    ),
                                systemImage: selectedMode == .privateBrowsing
                                    ? "hand.raised"
                                    : "plus"
                            )
                        }
                    } label: {
                        Image(systemName: "plus")
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .accessibilityIdentifier("browser.tabs.new")
                    .accessibilityLabel(CompanionL10n.string(
                        selectedMode == .privateBrowsing
                            ? "browser.new_private_tab"
                            : "browser.new_tab",
                        fallback: selectedMode == .privateBrowsing
                            ? "New private tab"
                            : "New tab"
                    ))
                }
            }
        }
        .preferredColorScheme(selectedMode == .privateBrowsing ? .dark : nil)
        .tint(selectedMode == .privateBrowsing ? MobileBrowserChromeTheme.privateAccent : nil)
        .environment(\.editMode, $tabEditMode)
        .onChange(of: selectedMode) { _, _ in
            tabEditMode = .inactive
        }
        .onChange(of: isPresented) { _, presented in
            if !presented {
                tabEditMode = .inactive
                renameTab = nil
                renameText = ""
                siteGroupSettingsPresented = false
            }
        }
        .onKeyPress(.escape) {
            cancelTopmost()
            return .handled
        }
        .accessibilityAction(.escape) { cancelTopmost() }
    }

    /// Escape closes what lies on top first, like the cancel key command:
    /// the rename page, then the group settings, then the overview.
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

    private func renameTabPage(_ tab: MobileTabRecord) -> some View {
        Form {
            TextField(
                CompanionL10n.string("browser.tab_name", fallback: "Tab name"),
                text: $renameText
            )
            .accessibilityIdentifier("browser.tabs.rename.field")
        }
        .accessibilityIdentifier("browser.tabs.rename.sheet")
        .navigationTitle(CompanionL10n.string(
            "browser.rename_tab",
            fallback: "Rename Tab"
        ))
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button(CompanionL10n.string("action.cancel", fallback: "Cancel")) {
                    renameTab = nil
                }
                .keyboardShortcut(.cancelAction)
                .accessibilityIdentifier("browser.tabs.rename.cancel")
            }
            ToolbarItem(placement: .confirmationAction) {
                Button(CompanionL10n.string("action.save", fallback: "Save")) {
                    browser.renameTab(tab.id, title: renameText)
                    publishTab(tab.id)
                    renameTab = nil
                }
                .accessibilityIdentifier("browser.tabs.rename.save")
            }
        }
        .onKeyPress(.escape) {
            renameTab = nil
            return .handled
        }
        .accessibilityAction(.escape) { renameTab = nil }
    }

    @ViewBuilder
    private func tabSections(
        _ tabs: [MobileTabRecord],
        workspaceName: String,
        spaceID: String = ""
    ) -> some View {
        let saved = tabs.filter(\.isSaved)
        let temporary = tabs.filter { !$0.isSaved }
        if !saved.isEmpty {
            Section(tabSectionTitle(
                workspaceName: workspaceName,
                kind: CompanionL10n.string("browser.tabs.saved", fallback: "Saved")
            )) {
                tabCards(saved)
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
            Section(tabSectionTitle(
                workspaceName: workspaceName,
                kind: CompanionL10n.string("browser.tabs.temporary", fallback: "Temporary")
            )) {
                tabCards(projection.ungrouped)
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
        tabEditMode.isEditing || dynamicTypeSize.isAccessibilitySize ||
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
                onSelect: { tab in
                    browser.select(tab.id)
                    dismissSwitcher()
                },
                onClose: { closeTab($0.id) }
            ) { tab in
                tabContextMenu(tab, grouped: grouped)
            }
        }
    }

    private func tabSectionTitle(workspaceName: String, kind: String) -> String {
        CompanionL10n.format(
            "browser.tabs.section",
            fallback: "%@ · %@",
            workspaceName,
            kind
        )
    }

    private func tabRow(_ tab: MobileTabRecord, grouped: Bool = false) -> some View {
        let isSelected = browser.selectedTabID == tab.id
        let rowTint = tab.mode == .privateBrowsing ? MobileBrowserChromeTheme.privateAccent : Color.accentColor
        let unread = unreadTabBadgeEnabled ? tab.unreadTitle : nil
        return tabRowLayout {
            Button {
                browser.select(tab.id)
                dismissSwitcher()
            } label: {
                HStack(spacing: 10) {
                    tabIcon(tab)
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
                        Text(tab.url ?? CompanionL10n.string("browser.new_tab", fallback: "New tab"))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(dynamicTypeSize.isAccessibilitySize ? 2 : 1)
                    }
                    Spacer()
                    if let unread {
                        MobileUnreadTabBadge(unread: unread, tint: rowTint)
                    }
                    if isSelected {
                        Image(systemName: "checkmark.circle.fill")
                            .font(.system(size: 18))
                            .frame(width: 24, height: 24)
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
                    Image(systemName: "xmark.circle.fill")
                        .foregroundStyle(.secondary)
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
        .listRowBackground(isSelected ? rowTint.opacity(0.13) : Color.clear)
        .contextMenu { tabContextMenu(tab, grouped: grouped) }
    }

    @ViewBuilder
    private func tabContextMenu(_ tab: MobileTabRecord, grouped: Bool) -> some View {
        Section {
            Button {
                Task { @MainActor in
                    await Task.yield()
                    beginRename(tab)
                }
            } label: {
                Label(CompanionL10n.string("action.rename", fallback: "Rename"), systemImage: "pencil")
            }
            .accessibilityIdentifier("browser.tab-rename.\(tab.id.uuidString.lowercased())")
            MobileTabMuteMenuItem(browser: browser, tab: tab)
            Button {
                browser.select(tab.id)
                _ = browser.duplicateSelectedTab()
                dismissSwitcher()
            } label: {
                Label(CompanionL10n.string("browser.duplicate_tab", fallback: "Duplicate Tab"), systemImage: "plus.square.on.square")
            }
        }
        if tab.mode == .normal {
            Section {
                Button { toggleSaved(tab) } label: {
                    Label(
                        tab.isSaved
                            ? CompanionL10n.string("browser.mark_temporary", fallback: "Make Temporary")
                            : CompanionL10n.string("browser.mark_saved", fallback: "Save Tab"),
                        systemImage: tab.isSaved ? "bookmark.slash" : "bookmark"
                    )
                }
                .disabled(tab.sharedBindingState == .deferred || tab.sharedBindingState == .deleted ||
                          (!tab.isSaved && tab.sharedTarget?.kind == .newTab))
                Menu {
                    Button {
                        browser.moveTab(tab.id, to: nil)
                        publishTab(tab.id)
                    } label: {
                        Label(CompanionL10n.string("browser.tabs.unassigned", fallback: "No workspace"),
                              systemImage: companionModel.snapshot.visibleWorkspaces.contains(where: { $0.id == tab.workspaceID })
                                ? "tray" : "checkmark")
                    }
                    ForEach(companionModel.snapshot.visibleWorkspaces) { workspace in
                        Button {
                            browser.moveTab(tab.id, to: workspace.id)
                            publishTab(tab.id)
                        } label: {
                            Label(workspace.name, systemImage: tab.workspaceID == workspace.id
                                  ? "checkmark" : MobileWorkspaceIconPolicy.systemName(for: workspace.icon))
                        }
                    }
                } label: {
                    Label(CompanionL10n.string("browser.move_to_workspace", fallback: "Move to Workspace"),
                          systemImage: "folder")
                }
            }
        }
        MobileSiteGroupTabMenu(store: siteGroups, prompt: $siteGroupPrompt, tab: tab, isGrouped: grouped)
    }

    private var tabRowLayout: AnyLayout {
        dynamicTypeSize.isAccessibilitySize
            ? AnyLayout(VStackLayout(alignment: .leading, spacing: 4))
            : AnyLayout(HStackLayout(spacing: 4))
    }

    @ViewBuilder
    private func tabIcon(_ tab: MobileTabRecord) -> some View {
        Group {
            if tab.mode == .privateBrowsing {
                Image(systemName: "hand.raised.fill")
                    .foregroundStyle(MobileBrowserChromeTheme.privateAccent)
                    .frame(width: 24, height: 24)
            } else {
                MobileSiteIconView(
                    pageURL: tab.url,
                    localData: tab.faviconData,
                    size: 24,
                    cornerRadius: 5
                )
            }
        }
        .font(.system(size: 20))
        .accessibilityHidden(true)
    }

    private func closeTab(_ id: UUID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }) else { return }
        guard tab.mode == .normal else { browser.close(id); return }
        Task { await companionModel.closePublishedMobileTab(tab) {
            if browser.tabs.first(where: { $0.id == id })?.presenceID == tab.presenceID { browser.close(id) }
        } }
    }

    private func publishTab(_ id: UUID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }),
              tab.mode == .normal else { return }
        Task { await companionModel.publishMobileTab(tab) }
    }

    private func toggleSaved(_ tab: MobileTabRecord) {
        let saved = !tab.isSaved
        Task { @MainActor in
            // Resolve an unbound local row/Inbox first. This is not an empty
            // authoritative capture and does not touch a dormant row's runtime.
            await companionModel.reconcilePublishedMobileTabs(browser)
            _ = await browser.setSharedPagePersistence(for: tab.id, saved: saved) { current, didCommit in
                if saved {
                    return await companionModel.saveBrowserPage(current,
                        workspaceID: current.workspaceID ?? SharedTabContract.inboxID, didCommit: didCommit)
                }
                return await companionModel.unsaveBrowserPage(current, didCommit: didCommit)
            }
        }
    }

    private func beginRename(_ tab: MobileTabRecord) {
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

    private func dismissSwitcher() {
        tabEditMode = .inactive
        renameTab = nil
        renameText = ""
        siteGroupSettingsPresented = false
        isPresented = false
    }

    private var unassignedNormalTabs: [MobileTabRecord] {
        let workspaceIDs = Set(companionModel.snapshot.visibleWorkspaces.map(\.id))
        return browser.normalTabs.filter { tab in
            guard let workspaceID = tab.workspaceID else { return true }
            return !workspaceIDs.contains(workspaceID)
        }
    }
}
