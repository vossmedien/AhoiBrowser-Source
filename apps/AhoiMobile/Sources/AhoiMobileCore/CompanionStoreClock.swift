import Foundation
import AhoiCloudKitSpike

extension LocalFirstRepository {
    func observeStoredClocks() {
        let clocks = snapshot.bookmarks.map(\.version.modifiedAt)
            + snapshot.deletionWatermarks.map(\.version.modifiedAt)
            + snapshot.deviceCapabilities.map(\.version.modifiedAt)
            + snapshot.devices.map(\.version.modifiedAt)
            + snapshot.workspaces.map(\.version.modifiedAt)
            + snapshot.treeNodes.map(\.version.modifiedAt)
            + snapshot.sessions.map(\.version.modifiedAt)
            + snapshot.remoteTabs.map(\.version.modifiedAt)
            + snapshot.history.map(\.version.modifiedAt)
            + snapshot.productRecords.appearance.map(\.version.modifiedAt)
            + snapshot.productRecords.permittedSettings.map(\.version.modifiedAt)
            + snapshot.productRecords.extensionInventory.map(\.version.modifiedAt)
            + snapshot.productRecords.developerAssets.map(\.version.modifiedAt)
        if let newest = clocks.max() { observe(newest) }
    }

    /// A record of another device may be ahead of this clock. Every later
    /// local change has to sort after it, or its version is invalid.
    func observe(_ newest: HybridLogicalClock) {
        guard newest >= clock else { return }
        clock = HybridLogicalClock(
            physicalMilliseconds: newest.physicalMilliseconds,
            submillisecondMicroseconds: newest.submillisecondMicroseconds,
            logicalCounter: newest.logicalCounter,
            nodeID: localDeviceID
        )
    }
}
