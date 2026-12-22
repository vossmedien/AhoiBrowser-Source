import Foundation
import SwiftUI
import UIKit
import UniformTypeIdentifiers
import AhoiCloudKitSpike

/// One folder tree for the pinned iPad column and the iPhone drawer.
struct MobileSidebarSavedHierarchy: View {
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceMotionOverride
    private var disclosure: Animation? { (reduceMotionOverride ?? systemReduceMotion) ? nil : AhoiMotion.enter() }
    @ObservedObject var model: CompanionAppModel
    let contentWorkspaceID: WorkspaceID?
    @Binding var collapsedFolderIDs: Set<TreeNodeID>
    let accentTint: Color
    let onOpenTreeNode: (TreeNodeID) -> Void
    /// A matching live saved tab keeps the standard tab controls while this
    /// view continues to own the tree position and folder disclosure.
    let savedTabs: [TreeNodeID: MobileTabRecord]
    let activeTreeNodeID: TreeNodeID?
    let liveTabRow: ((MobileTabRecord) -> AnyView)?
    /// The overview supplies this for a real tab drag. The regular sidebar
    /// intentionally leaves it nil until it gains the same selection model.
    let onDropTab: (@MainActor (UUID, TreeNodeID, WorkspaceID) -> Void)?

    let onDropRoot: (@MainActor (UUID, WorkspaceID?) -> Void)?

    init(
        model: CompanionAppModel,
        contentWorkspaceID: WorkspaceID?,
        collapsedFolderIDs: Binding<Set<TreeNodeID>>,
        accentTint: Color,
        onOpenTreeNode: @escaping (TreeNodeID) -> Void,
        savedTabs: [TreeNodeID: MobileTabRecord] = [:],
        activeTreeNodeID: TreeNodeID? = nil,
        liveTabRow: ((MobileTabRecord) -> AnyView)? = nil,
        onDropTab: (@MainActor (UUID, TreeNodeID, WorkspaceID) -> Void)? = nil,
        onDropRoot: (@MainActor (UUID, WorkspaceID?) -> Void)? = nil
    ) {
        self.model = model
        self.contentWorkspaceID = contentWorkspaceID
        _collapsedFolderIDs = collapsedFolderIDs
        self.accentTint = accentTint
        self.onOpenTreeNode = onOpenTreeNode
        self.savedTabs = savedTabs
        self.activeTreeNodeID = activeTreeNodeID
        self.liveTabRow = liveTabRow
        self.onDropTab = onDropTab
        self.onDropRoot = onDropRoot
    }

    @ViewBuilder
    var body: some View {
        if let contentWorkspaceID {
            let items = savedItems(in: contentWorkspaceID)
            let activeFolders = activeAncestors(in: contentWorkspaceID)
            if !items.isEmpty {
                Section {
                    ForEach(items) { item in
                        savedNodeRow(item, containsActivePage: activeFolders.contains(item.node.id))
                            .listRowInsets(EdgeInsets(top: 0, leading: 16, bottom: 0, trailing: 18))
                            .listRowSeparator(.hidden)
                    }
                } header: {
                    savedHierarchyHeader
                }
                .listRowBackground(Color.clear)
            }
        }
    }

    private var savedHierarchyHeader: some View {
        let openFolders = contentWorkspaceID.map(expandedFolderIDs(in:)) ?? []
        return HStack {
            let title = CompanionL10n.string("browser.sidebar.saved", fallback: "Saved")
            if let onDropRoot {
                MobileTabWorkspaceDropHeader(title: title, workspaceID: contentWorkspaceID,
                                             acceptsDrop: true, onDrop: onDropRoot, inset: 0)
                    .accessibilityIdentifier("browser.sidebar.saved-root")
            } else {
                Text(title)
            }
            Spacer(minLength: 8)
            Button {
                withAnimation(disclosure) { collapsedFolderIDs.formUnion(openFolders) }
            } label: {
                Label(
                    CompanionL10n.string(
                        "browser.sidebar.folders.collapse_all",
                        fallback: "Collapse all folders"
                    ),
                    systemImage: "rectangle.compress.vertical"
                )
                .labelStyle(.iconOnly).frame(width: 44, height: 44).contentShape(Rectangle())
            }
            .disabled(openFolders.isEmpty)
            .hoverEffect(.highlight)
            .accessibilityIdentifier("browser.sidebar.folders.collapse_all")
        }
    }

    /// Folders of the Workspace that are open, nested ones included.
    private func expandedFolderIDs(in workspaceID: WorkspaceID) -> Set<TreeNodeID> {
        Set(model.snapshot.presentedTreeNodes.lazy
            .filter { $0.workspaceID == workspaceID && $0.kind == .folder }
            .map(\.id))
            .subtracting(collapsedFolderIDs)
    }

    @ViewBuilder
    private func savedNodeRow(_ item: SidebarSavedItem, containsActivePage: Bool) -> some View {
        let node = item.node
        if node.kind == .folder {
            let collapsed = collapsedFolderIDs.contains(node.id)
            Button {
                withAnimation(disclosure) {
                    if collapsed {
                        collapsedFolderIDs.remove(node.id)
                    } else {
                        collapsedFolderIDs.insert(node.id)
                    }
                }
            } label: {
                HStack {
                    Label(node.title, systemImage: "folder.fill")
                    Spacer(minLength: 4)
                    if containsActivePage {
                        Image(systemName: "circle.fill")
                            .font(.system(size: 7, weight: .semibold))
                            .foregroundStyle(accentTint)
                            .accessibilityHidden(true)
                    }
                    Image(systemName: "chevron.forward")
                        .rotationEffect(.degrees(collapsed ? 0 : 90))
                        .font(.caption.weight(.semibold))
                        .accessibilityHidden(true)
                }
                .font(.body.weight(.medium))
                .foregroundStyle(containsActivePage ? accentTint : .primary)
                .padding(.leading, CGFloat(item.depth) * 16)
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier(
                "browser.sidebar.folder.\(node.id.rawValue.uuidString.lowercased())"
            )
            .accessibilityLabel(CompanionL10n.format(
                "browser.sidebar.folder.level",
                fallback: "%@, folder, level %d",
                node.title,
                item.depth + 1
            ))
            .accessibilityValue(folderAccessibilityValue(collapsed: collapsed, containsActivePage: containsActivePage))
            .onDrop(of: [UTType.plainText.identifier], isTargeted: nil) { providers in
                receiveTabDrop(providers, folderID: node.id, workspaceID: node.workspaceID)
            }
        } else if let liveTab = savedTabs[node.id], let liveTabRow {
            liveTabRow(liveTab)
                .padding(.leading, CGFloat(item.depth) * 16)
                .accessibilityElement(children: .contain)
                .accessibilityIdentifier(
                    "browser.sidebar.saved-page.\(node.id.rawValue.uuidString.lowercased())"
                )
                .accessibilityValue(Text(CompanionL10n.format(
                    "browser.sidebar.item.level",
                    fallback: "Level %d",
                    item.depth + 1
                )))
        } else if let value = node.url, URL(string: value) != nil {
            Button {
                onOpenTreeNode(node.id)
            } label: {
                HStack(spacing: 10) {
                    MobileSiteIconView(pageURL: value, size: 24, cornerRadius: 5) {
                        Image(systemName: "bookmark.fill")
                            .foregroundStyle(accentTint)
                            .frame(width: 24, height: 24)
                    }
                    .accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(node.title.isEmpty ? value : node.title)
                            .lineLimit(1)
                        Text(URL(string: value)?.host() ?? value)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                    Spacer(minLength: 4)
                }
                .padding(.leading, CGFloat(item.depth) * 16)
                .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier(
                "browser.sidebar.saved-page.\(node.id.rawValue.uuidString.lowercased())"
            )
            .accessibilityValue(Text(CompanionL10n.format(
                "browser.sidebar.item.level",
                fallback: "Level %d",
                item.depth + 1
            )))
        }
    }

    static func liveTabs(in workspace: WorkspaceID?, model: CompanionAppModel,
                         tabs: [MobileTabRecord]) -> [TreeNodeID: MobileTabRecord] {
        guard let workspace else { return [:] }
        let pages = Set(model.snapshot.presentedTreeNodes.lazy.filter {
            $0.workspaceID == workspace && $0.kind == .savedPage && !$0.isTemporary
                && $0.url.flatMap { URL(string: $0) } != nil
        }.map(\.id))
        var live: [TreeNodeID: MobileTabRecord] = [:]
        for tab in tabs where tab.workspaceID == workspace && tab.isSaved && tab.presenceID != nil {
            if let node = tab.treeNodeID, pages.contains(node), live[node] == nil { live[node] = tab }
        }
        return live
    }

    private func activeAncestors(in workspace: WorkspaceID) -> Set<TreeNodeID> {
        guard var current = activeTreeNodeID else { return [] }
        var parents: [TreeNodeID: TreeNodeID] = [:]
        for node in model.snapshot.presentedTreeNodes where node.workspaceID == workspace {
            parents[node.id] = node.parentID
        }
        var result = Set<TreeNodeID>()
        while let parent = parents[current], result.insert(parent).inserted { current = parent }
        return result
    }

    private func folderAccessibilityValue(collapsed: Bool, containsActivePage: Bool) -> Text {
        let disclosure = CompanionL10n.string(
            collapsed ? "browser.sidebar.folder.collapsed" : "browser.sidebar.folder.expanded",
            fallback: collapsed ? "Collapsed" : "Expanded"
        )
        guard containsActivePage else { return Text(disclosure) }
        let selected = CompanionL10n.string("browser.tabs.selected", fallback: "Selected")
        return Text("\(disclosure), \(selected)")
    }

    private func savedItems(in workspaceID: WorkspaceID) -> [SidebarSavedItem] {
        let nodes = model.snapshot.presentedTreeNodes.filter { node in
            guard node.workspaceID == workspaceID, !node.isTemporary else { return false }
            return node.kind == .folder || node.url.flatMap { URL(string: $0) } != nil
        }
        let validFolderIDs = Set(nodes.lazy.filter { $0.kind == .folder }.map(\.id))
        let grouped = Dictionary(grouping: nodes) { node in
            node.parentID.flatMap { validFolderIDs.contains($0) ? $0 : nil }
        }
        var result: [SidebarSavedItem] = []
        var visited = Set<TreeNodeID>()

        // A closed folder's descendants are visited but not listed, so they
        // never resurface as roots below.
        func appendForest(_ roots: [TreeNode], depth: Int) {
            var pending = roots.reversed().map { ($0, depth, false) }
            while let (node, rawDepth, hidden) = pending.popLast() {
                guard visited.insert(node.id).inserted else { continue }
                if !hidden {
                    let displayDepth = min(rawDepth, CompanionHierarchyPolicy.maximumDepth)
                    result.append(SidebarSavedItem(node: node, depth: displayDepth))
                }
                if node.kind == .folder {
                    let hideChildren = hidden || collapsedFolderIDs.contains(node.id)
                    let children = grouped[node.id] ?? []
                    pending.append(contentsOf: children.reversed().map {
                        ($0, rawDepth + 1, hideChildren)
                    })
                }
            }
        }

        appendForest(grouped[nil] ?? [], depth: 0)
        for node in nodes {
            guard !visited.contains(node.id) else { continue }
            appendForest([node], depth: 0)
        }
        return result
    }

    private func receiveTabDrop(_ providers: [NSItemProvider], folderID: TreeNodeID,
                                workspaceID: WorkspaceID) -> Bool {
        guard let provider = providers.first,
              provider.canLoadObject(ofClass: NSString.self), let onDropTab else { return false }
        provider.loadObject(ofClass: NSString.self) { value, _ in
            guard let text = value as? String, let id = UUID(uuidString: text) else { return }
            DispatchQueue.main.async { onDropTab(id, folderID, workspaceID) }
        }
        return true
    }
}

private struct SidebarSavedItem: Identifiable {
    let node: TreeNode
    let depth: Int

    var id: TreeNodeID { node.id }
}

extension MobileTabSwitcherSheet {
    func toggleSaved(_ tab: MobileTabRecord) {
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
}

/// Unopened temporary pages from the shared tree stay outside local tab
/// counts, keyboard navigation and batch actions such as Close All.
struct MobileSyncedTemporaryTabs: View {
    @ObservedObject var model: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    let workspace: WorkspaceID?
    let didOpen: () -> Void
    @State private var expanded = false

    var body: some View {
        let pages = MobileSharedTabProjection.unopened(in: model.snapshot, browser: browser, workspace: workspace)
        if !pages.isEmpty {
            Section {
                DisclosureGroup(isExpanded: $expanded) {
                    ForEach(pages) { page in syncedRow(page) }
                } label: {
                    HStack(spacing: 8) {
                        Image(systemName: "laptopcomputer.and.iphone")
                            .foregroundStyle(MobileBrowserChromeTheme.lagoon).accessibilityHidden(true)
                        Text(CompanionL10n.string("browser.tabs.synced", fallback: "Synced tabs"))
                            .font(.subheadline.weight(.medium))
                        Spacer(minLength: 0)
                        Text(String(pages.count)).font(.caption.monospacedDigit())
                            .padding(.horizontal, 7).padding(.vertical, 3)
                            .background(.secondary.opacity(0.10), in: Capsule())
                    }
                    .frame(minHeight: 44).contentShape(Rectangle())
                    .accessibilityIdentifier("browser.tabs.synced")
                }
            }
            .listRowBackground(Color.clear)
        }
    }

    private func syncedRow(_ page: MobileSharedTabProjection) -> some View {
        let space = model.snapshot.visibleWorkspaces.first { $0.id == page.workspaceID }?.name
        let host = page.canActivateHere ? URL(string: page.target.url)?.host : nil
        let label = page.canActivateHere
            ? (page.title.isEmpty ? host ?? CompanionL10n.string("browser.new_tab", fallback: "New tab") : page.title)
            : CompanionL10n.string("browser.tabs.device_only", fallback: "Only on the original device")
        return Button {
            // Resolve the current node again. Never load a stale captured URL.
            guard let node = model.snapshot.presentedTreeNodes.first(where: { $0.id == page.id }),
                  node.workspaceID == page.workspaceID, node.isTemporary,
                  !browser.isSeparatedWorkspace(node.workspaceID),
                  browser.selectedTab?.mode != .privateBrowsing,
                  browser.openSharedPage(node) != nil else { return }
            didOpen()
        } label: {
            HStack {
                Image(systemName: page.canActivateHere ? "globe" : "desktopcomputer")
                VStack(alignment: .leading, spacing: 2) {
                    Text(label).font(.subheadline).lineLimit(1)
                    Text([host, space].compactMap { $0 }.joined(separator: " · "))
                        .font(.caption).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                }
                Spacer(minLength: 0)
                if page.canActivateHere { Image(systemName: "arrow.up.right").font(.caption) }
            }
            .frame(minHeight: 44).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!page.canActivateHere)
        .accessibilityIdentifier("browser.tabs.synced.\(page.id.rawValue.uuidString.lowercased())")
    }
}
