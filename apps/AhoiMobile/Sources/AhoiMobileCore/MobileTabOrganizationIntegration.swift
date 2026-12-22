import Foundation
import SwiftUI
import AhoiCloudKitSpike

extension MobileTabSwitcherSheet {
    @ViewBuilder
    func tabContextMenu(_ tab: MobileTabRecord, grouped: Bool) -> some View {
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
                Label(CompanionL10n.string("browser.duplicate_tab", fallback: "Duplicate Tab"),
                      systemImage: "plus.square.on.square")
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
                MobileTabMoveMenu(tabs: [tab], model: companionModel, browser: browser, onMoved: {})
                Menu {
                    Button { snoozes.snooze(tab, until: Date().addingTimeInterval(3_600 * 3)) } label: {
                        Text(CompanionL10n.string("browser.tabs.snooze.today", fallback: "Later today"))
                    }
                    Button { snoozes.snooze(tab, until: Date().addingTimeInterval(86_400)) } label: {
                        Text(CompanionL10n.string("browser.tabs.snooze.tomorrow", fallback: "Tomorrow"))
                    }
                    Button { snoozes.snooze(tab, until: Date().addingTimeInterval(86_400 * 3)) } label: {
                        Text(CompanionL10n.string("browser.tabs.snooze.days", fallback: "In 3 days"))
                    }
                } label: {
                    Label(CompanionL10n.string("browser.tabs.snooze", fallback: "Remind Me Later"),
                          systemImage: "clock")
                }
            }
        }
        MobileSiteGroupTabMenu(store: siteGroups, prompt: $siteGroupPrompt, tab: tab, isGrouped: grouped)
    }

    var visibleNormalTabs: [MobileTabRecord] {
        browser.normalTabs.filter { snoozes.date(for: $0.id) == nil }
    }

    var selectedTabs: [MobileTabRecord] {
        browser.normalTabs.filter { selectedTabIDs.contains($0.id) }
    }

    func selectOrToggle(_ tab: MobileTabRecord) {
        guard selectedTabIDs.isEmpty == false else {
            browser.select(tab.id)
            dismissSwitcher()
            return
        }
        toggleSelection(tab.id)
    }

    func toggleSelection(_ id: UUID) {
        guard browser.tabs.first(where: { $0.id == id })?.mode == .normal else { return }
        if selectedTabIDs.contains(id) {
            selectedTabIDs.remove(id)
        } else {
            selectedTabIDs.insert(id)
        }
    }

    func tabDragProvider(_ tab: MobileTabRecord) -> NSItemProvider {
        guard tab.mode == .normal else { return NSItemProvider() }
        return NSItemProvider(object: tab.id.uuidString as NSString)
    }

    func moveTabToWorkspace(_ id: UUID, workspaceID: WorkspaceID?) {
        guard let tab = browser.tabs.first(where: { $0.id == id }), tab.mode == .normal,
              !browser.isSeparatedWorkspace(tab.workspaceID), !browser.isSeparatedWorkspace(workspaceID) else { return }
        // Bound pages are moved through their saved-tree target instead of a
        // second tab-presence mutation; it is the canonical sync source.
        if let pageID = tab.treeNodeID {
            Task { await companionModel.moveTreeNode(pageID, workspaceID: workspaceID ?? SharedTabContract.inboxID,
                                                      parentID: nil) }
        } else {
            browser.moveTab(id, to: workspaceID)
            publishTab(id)
        }
    }

    func moveTabToFolder(_ id: UUID, folderID: TreeNodeID, workspaceID: WorkspaceID) {
        guard let tab = browser.tabs.first(where: { $0.id == id }), tab.mode == .normal,
              let pageID = tab.treeNodeID, !browser.isSeparatedWorkspace(tab.workspaceID),
              !browser.isSeparatedWorkspace(workspaceID) else { return }
        Task { await companionModel.moveTreeNode(pageID, workspaceID: workspaceID, parentID: folderID) }
    }
}
