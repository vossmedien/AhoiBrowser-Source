import Foundation
import SwiftUI
import AhoiCloudKitSpike

extension MobileBrowserSidebar {
    @ViewBuilder
    var savedHierarchySection: some View {
        Section {
            if let contentWorkspaceID {
                let items = savedItems(in: contentWorkspaceID)
                if items.isEmpty {
                    sidebarEmptyRow(
                        CompanionL10n.string(
                            "browser.sidebar.saved.empty",
                            fallback: "No saved pages"
                        ),
                        symbol: "bookmark.slash"
                    )
                } else {
                    ForEach(items) { item in
                        savedNodeRow(item)
                    }
                }
            } else {
                sidebarEmptyRow(
                    CompanionL10n.string(
                        "browser.sidebar.saved.no_workspace",
                        fallback: "Choose a workspace to view saved pages"
                    ),
                    symbol: "bookmark"
                )
            }
        } header: {
            savedHierarchyHeader
        }
    }

    private var savedHierarchyHeader: some View {
        let openFolders = contentWorkspaceID.map(expandedFolderIDs(in:)) ?? []
        return HStack {
            Text(CompanionL10n.string("browser.sidebar.saved", fallback: "Saved"))
            Spacer(minLength: 8)
            Button {
                collapsedFolderIDs.formUnion(openFolders)
            } label: {
                Label(
                    CompanionL10n.string(
                        "browser.sidebar.folders.collapse_all",
                        fallback: "Collapse all folders"
                    ),
                    systemImage: "rectangle.compress.vertical"
                )
                .labelStyle(.iconOnly)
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
    private func savedNodeRow(_ item: SidebarSavedItem) -> some View {
        let node = item.node
        if node.kind == .folder {
            let collapsed = collapsedFolderIDs.contains(node.id)
            Button {
                if collapsed {
                    collapsedFolderIDs.remove(node.id)
                } else {
                    collapsedFolderIDs.insert(node.id)
                }
            } label: {
                HStack {
                    Label(node.title, systemImage: "folder.fill")
                    Spacer(minLength: 4)
                    Image(systemName: collapsed ? "chevron.right" : "chevron.down")
                        .font(.caption.weight(.semibold))
                        .accessibilityHidden(true)
                }
                .font(.subheadline.weight(.semibold))
                .foregroundStyle(.secondary)
                .padding(.leading, CGFloat(item.depth) * 16)
                .frame(maxWidth: .infinity, minHeight: 36, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .hoverEffect(.highlight)
            .accessibilityIdentifier(
                "browser.sidebar.folder.\(identifier(node.id.rawValue))"
            )
            .accessibilityLabel(CompanionL10n.format(
                "browser.sidebar.folder.level",
                fallback: "%@, folder, level %d",
                node.title,
                item.depth + 1
            ))
            .accessibilityValue(collapsed
                ? CompanionL10n.string("browser.sidebar.folder.collapsed", fallback: "Collapsed")
                : CompanionL10n.string("browser.sidebar.folder.expanded", fallback: "Expanded"))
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
                "browser.sidebar.saved-page.\(identifier(node.id.rawValue))"
            )
            .accessibilityValue(Text(CompanionL10n.format(
                "browser.sidebar.item.level",
                fallback: "Level %d",
                item.depth + 1
            )))
        }
    }

    private func savedItems(in workspaceID: WorkspaceID) -> [SidebarSavedItem] {
        let nodes = model.snapshot.presentedTreeNodes.filter { $0.workspaceID == workspaceID }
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
}

private struct SidebarSavedItem: Identifiable {
    let node: TreeNode
    let depth: Int

    var id: TreeNodeID { node.id }
}
