import Foundation
import AhoiCloudKitSpike

public enum CompanionFieldMergeError: Error, Equatable, Sendable {
    case identityMismatch
    case immutableFieldConflict(String)
    case equalClockConflict(String)
}

/// Current-format field merge for the mutable domains authored by the Companion.
/// Tree location (workspace, parent and order) is one atomic register, matching
/// Chromium's move semantics. Creation identity and node kind are immutable.
public enum CompanionFieldMerge {
    public static let workspaceFields: Set<String> = [
        "name", "icon", "sort_key", "accent_argb", "created_at", "modified_at",
        "archive_policy", "tombstone",
    ]
    public static let treeNodeFields: Set<String> = [
        "location", "kind", "title", "icon", "accent_argb", "url", "created_at",
        "modified_at", "is_temporary", "home_target", "tombstone",
    ]

    public static func merge(_ existing: Workspace, _ incoming: Workspace) throws -> Workspace {
        guard existing.id == incoming.id else { throw CompanionFieldMergeError.identityMismatch }
        guard SharedTabCreationProvenance.sameTime(existing.createdAt, incoming.createdAt) else {
            throw CompanionFieldMergeError.immutableFieldConflict("created_at")
        }
        let oldVersion = try SharedSyncFormat.validate(existing.version, fields: workspaceFields)
        let newVersion = try SharedSyncFormat.validate(incoming.version, fields: workspaceFields)
        var result = existing
        if try incomingWins("archive_policy", existing.archivePolicy, incoming.archivePolicy, oldVersion, newVersion) {
            result.archivePolicy = incoming.archivePolicy
        }
        if try incomingWins("name", existing.name, incoming.name, oldVersion, newVersion) {
            result.name = incoming.name
        }
        if try incomingWins("icon", existing.icon, incoming.icon, oldVersion, newVersion) {
            result.icon = incoming.icon
        }
        if try incomingWins(
            "sort_key", WireSortKey(existing.sortKey), WireSortKey(incoming.sortKey), oldVersion, newVersion
        ) {
            result.sortKey = incoming.sortKey
        }
        // V8: the Space theme rides in the accent field group (#40). An older
        // peer re-uploads that group without the theme it cannot read, under
        // the same stamp; the side that still carries the theme keeps it.
        // Keeping a theme the incoming record lacks publishes it again, like
        // the desktop's MergeRecordFields, so the server copy carries it.
        var republishesTheme = false
        if WorkspaceAccent.droppedByOlderPeer(existing, incoming, oldVersion, newVersion) {
            result.theme = existing.storedTheme ?? incoming.storedTheme
            republishesTheme = existing.storedTheme != nil
        } else if try incomingWins(
            "accent_argb", WorkspaceAccent(existing), WorkspaceAccent(incoming), oldVersion, newVersion
        ) {
            result.accent = incoming.accent
            result.theme = incoming.theme
        }
        if try incomingWins(
            "modified_at", existing.modifiedAt, incoming.modifiedAt, oldVersion, newVersion
        ) {
            result.modifiedAt = incoming.modifiedAt
        }
        if try incomingWins(
            "tombstone", WorkspaceDeletion(existing), WorkspaceDeletion(incoming),
            oldVersion, newVersion
        ) {
            result.tombstone = incoming.tombstone
            result.mergedInto = incoming.mergedInto
        }
        var version = mergedVersion(oldVersion, newVersion, fields: workspaceFields)
        if republishesTheme || (!workspaceProjectionEqual(result, version, existing, oldVersion) &&
                                !workspaceProjectionEqual(result, version, incoming, newVersion)) {
            version = try dominatingMergeVersion(version)
        }
        result.version = version
        return result
    }

    public static func merge(_ existing: TreeNode, _ incoming: TreeNode) throws -> TreeNode {
        guard existing.id == incoming.id else { throw CompanionFieldMergeError.identityMismatch }
        guard SharedTabCreationProvenance.sameTime(existing.createdAt, incoming.createdAt) else {
            throw CompanionFieldMergeError.immutableFieldConflict("created_at")
        }
        guard existing.kind == incoming.kind else {
            throw CompanionFieldMergeError.immutableFieldConflict("kind")
        }
        let oldVersion = try SharedSyncFormat.validate(existing.version, fields: treeNodeFields)
        let newVersion = try SharedSyncFormat.validate(incoming.version, fields: treeNodeFields)
        var result = existing
        let oldLocation = TreeLocation(existing)
        let newLocation = TreeLocation(incoming)
        if try incomingWins("location", oldLocation, newLocation, oldVersion, newVersion) {
            result.workspaceID = incoming.workspaceID
            result.parentID = incoming.parentID
            result.orderKey = incoming.orderKey
            result.wireSortKey = incoming.wireSortKey
        }
        if try incomingWins("title", existing.title, incoming.title, oldVersion, newVersion) {
            result.title = incoming.title
        }
        if try incomingWins("icon", existing.icon, incoming.icon, oldVersion, newVersion) {
            result.icon = incoming.icon
        }
        if try incomingWins(
            "accent_argb", existing.accent, incoming.accent, oldVersion, newVersion
        ) {
            result.accent = incoming.accent
        }
        let oldTarget = try SharedTabURLGroup.of(existing)
        if try incomingWins("home_target", existing.homeTarget, incoming.homeTarget, oldVersion, newVersion) {
            result.homeTarget = incoming.homeTarget
        }
        let newTarget = try SharedTabURLGroup.of(incoming)
        if try incomingWins("url", oldTarget, newTarget, oldVersion, newVersion) {
            result.url = incoming.url
            result.targetKind = newTarget?.kind
            result.localScheme = newTarget?.localScheme
        } else {
            result.targetKind = oldTarget?.kind
            result.localScheme = oldTarget?.localScheme
        }
        if try incomingWins(
            "modified_at", existing.modifiedAt, incoming.modifiedAt, oldVersion, newVersion
        ) {
            result.modifiedAt = incoming.modifiedAt
        }
        if try incomingWins(
            "tombstone", existing.isDeleted, incoming.isDeleted, oldVersion, newVersion
        ) {
            result.tombstone = incoming.tombstone
        }
        if try incomingWins("is_temporary", existing.isTemporary, incoming.isTemporary, oldVersion, newVersion) {
            result.isTemporary = incoming.isTemporary
        }
        var version = mergedVersion(oldVersion, newVersion, fields: treeNodeFields)
        result.version = version
        result = try SharedTabCreationProvenance.reframe(result)
        _ = try SharedTabURLGroup.of(result)
        if !treeProjectionEqual(result, version, existing, oldVersion),
           !treeProjectionEqual(result, version, incoming, newVersion) {
            version = try dominatingMergeVersion(version)
        }
        result.version = version
        return result
    }

    public static func stampLocal(
        previous: Workspace?,
        candidate: Workspace
    ) -> Workspace {
        guard let previous else {
            var result = candidate
            result.version = candidate.version.normalized(for: workspaceFields)
            return result
        }
        var result = candidate
        result.modifiedAt = candidate.version.modifiedAt
        var version = candidate.version.normalized(for: workspaceFields)
        let old = previous.version.normalized(for: workspaceFields)
        let equality: [String: Bool] = [
            "name": previous.name == candidate.name,
            "archive_policy": previous.archivePolicy == candidate.archivePolicy,
            "icon": previous.icon == candidate.icon,
            "sort_key": WireSortKey(previous.sortKey) == WireSortKey(candidate.sortKey),
            "accent_argb": WorkspaceAccent(previous) == WorkspaceAccent(candidate),
            "created_at": previous.createdAt == candidate.createdAt,
            "modified_at": previous.modifiedAt == result.modifiedAt,
            "tombstone": previous.tombstone == candidate.tombstone &&
                previous.mergedInto == candidate.mergedInto,
        ]
        for field in workspaceFields where equality[field] == true {
            version.fieldVersions[field] = old.fieldVersions[field]
        }
        result.version = version
        return result
    }

    public static func stampLocal(
        previous: TreeNode?,
        candidate: TreeNode
    ) -> TreeNode {
        guard let previous else {
            var result = candidate
            result.version = candidate.version.normalized(for: treeNodeFields)
            return result
        }
        var result = candidate
        result.modifiedAt = candidate.version.modifiedAt
        var version = candidate.version.normalized(for: treeNodeFields)
        let old = previous.version.normalized(for: treeNodeFields)
        let equality: [String: Bool] = [
            "location": TreeLocation(previous) == TreeLocation(candidate),
            "kind": previous.kind == candidate.kind,
            "home_target": previous.homeTarget == candidate.homeTarget,
            "title": previous.title == candidate.title,
            "icon": previous.icon == candidate.icon,
            "accent_argb": previous.accent == candidate.accent,
            "url": previous.url == candidate.url && previous.localScheme == candidate.localScheme &&
                previous.targetKind == candidate.targetKind,
            "is_temporary": previous.isTemporary == candidate.isTemporary,
            "created_at": previous.createdAt == candidate.createdAt,
            "modified_at": previous.modifiedAt == result.modifiedAt,
            "tombstone": previous.tombstone == candidate.tombstone,
        ]
        for field in treeNodeFields where equality[field] == true {
            version.fieldVersions[field] = old.fieldVersions[field]
        }
        result.version = version
        return result
    }

    static func incomingWins<Value: Equatable>(
        _ field: String,
        _ oldValue: Value,
        _ newValue: Value,
        _ oldVersion: SyncVersion,
        _ newVersion: SyncVersion
    ) throws -> Bool {
        guard let oldClock = oldVersion.fieldVersions[field], let newClock = newVersion.fieldVersions[field] else {
            throw SharedSyncFormatError.invalidFieldMap
        }
        if oldClock == newClock && oldValue != newValue {
            throw CompanionFieldMergeError.equalClockConflict(field)
        }
        return newClock > oldClock
    }

    static func incomingWins(
        _ field: String, _ old: HybridLogicalClock, _ new: HybridLogicalClock,
        _ oldVersion: SyncVersion, _ newVersion: SyncVersion
    ) throws -> Bool {
        try incomingWins(field, CompanionTimestampValue(old), CompanionTimestampValue(new), oldVersion, newVersion)
    }

    static func mergedVersion(
        _ existing: SyncVersion,
        _ incoming: SyncVersion,
        fields: Set<String>
    ) -> SyncVersion {
        var versions: [String: HybridLogicalClock] = [:]
        for field in fields {
            versions[field] = max(
                existing.fieldVersions[field] ?? existing.modifiedAt,
                incoming.fieldVersions[field] ?? incoming.modifiedAt
            )
        }
        let top = max(existing.modifiedAt, incoming.modifiedAt)
        return SyncVersion(
            schemaVersion: SharedSyncFormat.currentVersion,
            modifiedAt: top,
            modifiedBy: top.nodeID,
            fieldVersions: versions
        )
    }

    static func dominatingMergeVersion(_ version: SyncVersion) throws -> SyncVersion {
        let clock = version.modifiedAt
        let next: HybridLogicalClock
        if clock.logicalCounter < UInt32.max {
            next = HybridLogicalClock(
                physicalMilliseconds: clock.physicalMilliseconds,
                submillisecondMicroseconds: clock.submillisecondMicroseconds,
                logicalCounter: clock.logicalCounter + 1,
                nodeID: clock.nodeID
            )
        } else if clock.submillisecondMicroseconds < 999 {
            next = HybridLogicalClock(
                physicalMilliseconds: clock.physicalMilliseconds,
                submillisecondMicroseconds: clock.submillisecondMicroseconds + 1,
                nodeID: clock.nodeID
            )
        } else {
            guard clock.physicalMilliseconds < UInt64.max else {
                throw HybridLogicalClockError.logicalCounterExhausted
            }
            next = HybridLogicalClock(
                physicalMilliseconds: clock.physicalMilliseconds + 1,
                nodeID: clock.nodeID
            )
        }
        return SyncVersion(
            schemaVersion: version.schemaVersion,
            modifiedAt: next,
            modifiedBy: next.nodeID,
            fieldVersions: version.fieldVersions
        )
    }

    private static func workspaceProjectionEqual(
        _ lhs: Workspace,
        _ lhsVersion: SyncVersion,
        _ rhs: Workspace,
        _ rhsVersion: SyncVersion
    ) -> Bool {
        lhs.name == rhs.name && lhs.icon == rhs.icon &&
            lhs.archivePolicy == rhs.archivePolicy &&
            WireSortKey(lhs.sortKey) == WireSortKey(rhs.sortKey) &&
            WorkspaceAccent(lhs) == WorkspaceAccent(rhs) &&
            SharedTabCreationProvenance.sameTime(lhs.createdAt, rhs.createdAt) &&
            SharedTabCreationProvenance.sameTime(lhs.modifiedAt, rhs.modifiedAt) &&
            lhs.isDeleted == rhs.isDeleted && lhs.mergedInto == rhs.mergedInto &&
            lhsVersion.fieldVersions == rhsVersion.fieldVersions
    }

    private static func treeProjectionEqual(
        _ lhs: TreeNode,
        _ lhsVersion: SyncVersion,
        _ rhs: TreeNode,
        _ rhsVersion: SyncVersion
    ) -> Bool {
        TreeLocation(lhs) == TreeLocation(rhs) && lhs.kind == rhs.kind &&
            lhs.homeTarget == rhs.homeTarget &&
            lhs.isTemporary == rhs.isTemporary &&
            lhs.targetKind == rhs.targetKind && lhs.localScheme == rhs.localScheme &&
            lhs.title == rhs.title && lhs.icon == rhs.icon &&
            lhs.accent == rhs.accent && lhs.url == rhs.url &&
            SharedTabCreationProvenance.sameTime(lhs.createdAt, rhs.createdAt) &&
            SharedTabCreationProvenance.sameTime(lhs.modifiedAt, rhs.modifiedAt) &&
            lhs.isDeleted == rhs.isDeleted &&
            lhsVersion.fieldVersions == rhsVersion.fieldVersions
    }

    /// Deletion and its optional merge destination are one wire field group.
    /// Equal clocks with different destinations must be quarantined just like
    /// a conflicting live/deleted value, including when one peer lacks a target.
    /// The accent field group: the accent and the theme reconciled with it.
    private struct WorkspaceAccent: Equatable {
        let accent: String?
        let theme: SpaceTheme?

        init(_ workspace: Workspace) {
            accent = workspace.accent
            theme = workspace.storedTheme
        }

        /// Same accent group stamp, same accent, and exactly one side without
        /// a theme: `KeepThemeDroppedByOlderPeer` on the desktop.
        static func droppedByOlderPeer(
            _ existing: Workspace, _ incoming: Workspace,
            _ oldVersion: SyncVersion, _ newVersion: SyncVersion
        ) -> Bool {
            guard let oldClock = oldVersion.fieldVersions["accent_argb"],
                  oldClock == newVersion.fieldVersions["accent_argb"] else { return false }
            return SpaceTheme.argb(accent: existing.accent) == SpaceTheme.argb(accent: incoming.accent)
                && (existing.storedTheme == nil) != (incoming.storedTheme == nil)
        }
    }

    private struct WorkspaceDeletion: Equatable {
        let isDeleted: Bool
        let mergedInto: WorkspaceID?

        init(_ workspace: Workspace) {
            isDeleted = workspace.isDeleted
            mergedInto = workspace.mergedInto
        }
    }

    /// Opaque wire order is byte identity, unlike String's Unicode equivalence.
    private struct WireSortKey: Equatable {
        let value: String

        init(_ value: String) { self.value = value }

        static func == (lhs: Self, rhs: Self) -> Bool {
            lhs.value.utf8.elementsEqual(rhs.value.utf8)
        }
    }

    private struct TreeLocation: Equatable {
        let workspace: WorkspaceID
        let parent: TreeNodeID?
        let order: WireSortKey

        init(_ node: TreeNode) {
            workspace = node.workspaceID
            parent = node.parentID
            order = WireSortKey(node.syncSortKey)
        }
    }
}
