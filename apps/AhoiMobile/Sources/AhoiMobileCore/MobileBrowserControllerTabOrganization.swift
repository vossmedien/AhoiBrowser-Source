import Foundation
import SwiftUI
import WebKit
import AhoiCloudKitSpike

extension MobileBrowserController {
    /// A separated workspace does not appear in the main snapshot. Its ID still
    /// owns the next normal tab and determines which WebKit store is used.
    var activeNormalWorkspaceID: WorkspaceID? {
        selectedTab?.mode == .normal ? selectedTab?.workspaceID : nil
    }

    public func moveSelectedTab(to workspaceID: WorkspaceID?) {
        guard let selectedTabID else { return }
        moveTab(selectedTabID, to: workspaceID)
    }

    public func moveTab(_ id: UUID, to workspaceID: WorkspaceID?) {
        guard let index = tabs.firstIndex(where: { $0.id == id }),
              tabs[index].workspaceID != workspaceID else { return }
        // A page never changes its data store: moving into or out of a fully
        // separated Workspace is refused (the URL must be reopened there).
        guard !isSeparatedWorkspace(tabs[index].workspaceID),
              !isSeparatedWorkspace(workspaceID) else { return }
        var candidate = tabs[index]
        candidate.workspaceID = workspaceID
        candidate.stageSharedIntent(.move(workspaceID))
        tabs[index] = candidate
        persistSoon()
        if candidate.mode == .normal { onSharedTabIntent?(candidate, .move(workspaceID)) }
    }

    /// Moves every open tab of `source` to `target` (a Workspace merge,
    /// ADR 0012) and returns the moved tab IDs, so an undo can move exactly
    /// these back. Private tabs and separated Workspaces are left alone.
    @discardableResult
    public func moveTabs(
        fromWorkspace source: WorkspaceID,
        to target: WorkspaceID?
    ) -> [UUID] {
        let ids = tabs.filter { $0.workspaceID == source && $0.mode == .normal }.map(\.id)
        moveTabs(ids, to: target)
        return ids.filter { id in tabs.contains { $0.id == id && $0.workspaceID == target } }
    }

    public func moveTabs(_ ids: [UUID], to workspaceID: WorkspaceID?) {
        for id in ids { moveTab(id, to: workspaceID) }
    }

    public func setSelectedTabSaved(_ saved: Bool) {
        guard let selectedTabID,
              let index = tabs.firstIndex(where: { $0.id == selectedTabID }) else { return }
        tabs[index].isSaved = saved
        persistSoon()
    }

    public func setTabSaved(_ id: UUID, _ saved: Bool) {
        guard let index = tabs.firstIndex(where: { $0.id == id }),
              tabs[index].mode == .normal else { return }
        tabs[index].isSaved = saved
        persistSoon()
    }

    @discardableResult
    public func duplicateSelectedTab() -> UUID? {
        guard let tab = selectedTab else { return nil }
        return createTab(
            url: tab.url.flatMap(URL.init(string:)),
            workspaceID: tab.workspaceID,
            mode: tab.mode
        )
    }

    public func renameTab(_ id: UUID, title: String) {
        let customTitle = MobileTabRecord.normalizedCustomTitle(title)
        guard let index = tabs.firstIndex(where: { $0.id == id }),
              tabs[index].customTitle != customTitle else { return }
        var candidate = tabs[index]
        candidate.customTitle = customTitle
        if customTitle == nil, candidate.url == candidate.sharedTarget?.url,
           let documentTitle = pages[id]?.title, !documentTitle.isEmpty {
            candidate.title = MobileTabRecord.normalizedTitle(documentTitle)
        }
        candidate.stageSharedIntent(.rename(customTitle))
        tabs[index] = candidate
        persistSoon()
        if candidate.mode == .normal { onSharedTabIntent?(candidate, .rename(customTitle)) }
    }

    public func reorderTabs(
        _ orderedIDs: [UUID],
        fromOffsets: IndexSet,
        toOffset: Int
    ) {
        guard !orderedIDs.isEmpty,
              orderedIDs.allSatisfy({ id in tabs.contains { $0.id == id } }) else {
            return
        }
        var reorderedIDs = orderedIDs
        reorderedIDs.move(fromOffsets: fromOffsets, toOffset: toOffset)
        var records: [UUID: MobileTabRecord] = [:]
        for tab in tabs { records[tab.id] = tab }
        let memberIDs = Set(orderedIDs)
        let slots = tabs.indices.filter { memberIDs.contains(tabs[$0].id) }
        guard slots.count == reorderedIDs.count else { return }
        for (slot, id) in zip(slots, reorderedIDs) {
            guard let record = records[id] else { return }
            tabs[slot] = record
        }
        persistSoon()
    }
}
