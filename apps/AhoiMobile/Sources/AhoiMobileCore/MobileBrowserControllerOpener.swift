import Foundation
import WebKit
import AhoiCloudKitSpike

/// #117 K7: Back on the first page of a tab that a link opened closes that
/// tab and returns to the tab that opened it, as on the Mac. Saved pages keep
/// their history; the relationship lives only while both tabs are open.
extension MobileBrowserController {
    /// The opener Back returns to from the selected tab, or nil when Back
    /// goes through the page's own history.
    public var backReturnTarget: UUID? {
        guard let selectedTabID,
              let opener = openerTabIDs[selectedTabID],
              tabs.contains(where: { $0.id == opener }),
              let tab = tabs.first(where: { $0.id == selectedTabID }),
              !tab.isSaved,
              selectedPage?.backForwardList.backList.isEmpty != false
        else { return nil }
        return opener
    }

    /// "Open in New Tab" on a long-pressed link counts like a link the page
    /// opened, as long as the new tab stays beside its opener.
    func rememberOpener(
        of opened: UUID?,
        link: MobilePendingLink,
        mode: MobileBrowsingMode,
        workspaceID: WorkspaceID?
    ) {
        guard let opened, mode == link.sourceMode,
              workspaceID == link.workspaceID else { return }
        openerTabIDs[opened] = link.sourceTabID
    }

    /// A discarded page comes back without its history, so Back on the
    /// recreated page must not close a tab that had already moved on.
    func forgetOpenerIfPageMovedOn(_ id: UUID) {
        guard openerTabIDs[id] != nil,
              let page = pages[id],
              !page.backForwardList.backList.isEmpty
        else { return }
        openerTabIDs.removeValue(forKey: id)
    }

    func forgetOpener(of id: UUID) {
        openerTabIDs.removeValue(forKey: id)
        openerTabIDs = openerTabIDs.filter { $0.value != id }
    }
}
