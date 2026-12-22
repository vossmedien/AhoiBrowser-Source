import Foundation
import AhoiCloudKitSpike

/// Logical row preparation, independent of WebKit, selection and transport.
/// A local-only target is still a row, never an empty/new-tab URL substitution.
struct MobileSharedTabProjection: Equatable, Identifiable {
    let id: TreeNodeID
    let workspaceID: WorkspaceID
    let title: String
    let isTemporary: Bool
    let target: SharedTabTarget
    let originDevice: DeviceID?

    init?(_ node: TreeNode) {
        guard !node.isDeleted, node.kind == .savedPage,
              let target = try? SharedTabURLGroup.of(node) else { return nil }
        id = node.id
        workspaceID = node.workspaceID
        title = node.title
        isTemporary = node.isTemporary
        self.target = target
        if let clock = node.creationProvenanceClock, SharedTabContract.isActualMutation(clock) {
            originDevice = clock.nodeID
        } else {
            originDevice = nil
        }
    }

    var canActivateHere: Bool {
        switch target.kind {
        case .web: MobileTabRecord.normalizedURLString(target.url) != nil
        case .newTab: true
        case .localOnly: false
        }
    }

    /// Only the owning local session supplies this original target. Remote
    /// metadata must never replace its file path/code with the wire's empty URL.
    func localRuntimeURL(preservingOwnedTarget original: String?) -> String? {
        switch target.kind {
        case .web: target.url
        case .newTab: nil
        case .localOnly: original
        }
    }
}

extension MobileSharedTabProjection {
    /// Like the saved hierarchy, the synced section references the tree
    /// directly. A row is never a runtime tab until explicit activation.
    @MainActor
    static func unopened(in snapshot: CompanionSnapshot, browser: MobileBrowserController,
                         workspace: WorkspaceID?) -> [Self] {
        guard browser.selectedTab?.mode != .privateBrowsing,
              !browser.isSeparatedWorkspace(browser.selectedTab?.workspaceID) else { return [] }
        let visible = Set(snapshot.visibleWorkspaces.map(\.id))
        let open = Set(browser.normalTabs.compactMap(\.treeNodeID))
        var seen = Set<TreeNodeID>()
        return snapshot.presentedTreeNodes.compactMap { node in
            guard node.isTemporary, !open.contains(node.id), visible.contains(node.workspaceID),
                  workspace == nil || node.workspaceID == workspace,
                  !browser.isSeparatedWorkspace(node.workspaceID),
                  browser.validatedSharedTarget(for: node) != nil,
                  seen.insert(node.id).inserted else { return nil }
            return Self(node)
        }
    }
}
