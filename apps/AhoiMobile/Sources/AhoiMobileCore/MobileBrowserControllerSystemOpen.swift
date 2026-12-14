import Foundation
import AhoiCloudKitSpike

// Links that reach the browser from the system: the share extension (#76),
// the search shortcut and Spotlight (#69). They always open in the normal
// session, never in a private tab and never behind a locked private session.
extension MobileBrowserController {
    /// The Workspace of the most recently used normal tab. Fully separated
    /// Workspaces are skipped: a link from outside must not land in an
    /// isolated website data store the user did not pick (as for external
    /// links). Nil means the default (unassigned) area. The selected normal
    /// tab wins outright: selecting stamps the tab left behind with the same
    /// time, so the timestamps alone can tie.
    public var lastActiveNormalWorkspaceID: WorkspaceID? {
        let candidates = normalTabs.filter { !isSeparatedWorkspace($0.workspaceID) }
        if let selected = candidates.first(where: { $0.id == selectedTabID }) {
            return selected.workspaceID
        }
        return candidates.max { $0.lastActiveAt < $1.lastActiveAt }?.workspaceID
    }

    /// Opens `url` as a new, selected normal tab in the last active Workspace.
    /// Selecting it also moves a locked private session out of view without
    /// unlocking it. Returns nil for anything that is not an HTTP(S) web link
    /// or before the session finished loading.
    @discardableResult
    public func openSystemURL(_ url: URL) -> UUID? {
        guard didLoad, let safeURL = try? MobileBrowserInputRouter.validateWebURL(url) else {
            return nil
        }
        lastError = nil
        return createTab(url: safeURL, workspaceID: lastActiveNormalWorkspaceID, mode: .normal)
    }

    /// Selects an open normal tab (a Spotlight result); private tabs are never
    /// selectable from outside.
    @discardableResult
    public func selectNormalTabFromSystem(_ id: UUID) -> Bool {
        guard didLoad, tabs.contains(where: { $0.id == id && $0.mode == .normal }) else {
            return false
        }
        select(id)
        return true
    }
}
