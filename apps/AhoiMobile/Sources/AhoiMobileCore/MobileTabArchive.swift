import Foundation
import AhoiCloudKitSpike

/// Automatic tab archive on iOS (#35, V5.2), with the Mac's semantics
/// (`workspace_structure_controller_archive.cc`): only temporary shared pages
/// are archived; the page node stays and is hidden while an open
/// `TabArchiveEntryRecord` lists it; "Restore" marks the entry restored and
/// opens the page again. The archive ID is derived from the page, so a page
/// archived again reuses its restored entry.
public enum MobileTabArchivePolicy {
    /// Same ages as the Mac.
    public static func age(for policy: SharedArchivePolicy) -> TimeInterval? {
        switch policy {
        case .never: nil
        case .twelveHours: 12 * 3_600
        case .twentyFourHours: 24 * 3_600
        case .sevenDays: 7 * 86_400
        case .thirtyDays: 30 * 86_400
        }
    }

#if DEBUG
    /// Test switch like the Mac's `ahoi-e2e-archive-age-seconds`: every
    /// policy other than "never" uses this age instead.
    public static let ageOverrideArgument = "-AhoiUITestArchiveAgeSeconds"

    static func ageOverride(arguments: [String] = ProcessInfo.processInfo.arguments) -> TimeInterval? {
        guard let index = arguments.firstIndex(of: ageOverrideArgument),
              arguments.indices.contains(index + 1),
              let seconds = TimeInterval(arguments[index + 1]), seconds > 0 else { return nil }
        return seconds
    }
#endif

    static func effectiveAge(for policy: SharedArchivePolicy) -> TimeInterval? {
        guard let age = age(for: policy) else { return nil }
#if DEBUG
        return ageOverride() ?? age
#else
        return age
#endif
    }

    /// Seconds between foreground passes; a test age shortens it.
    static var passInterval: TimeInterval {
#if DEBUG
        if let age = ageOverride() { return max(1, min(60, age / 2)) }
#endif
        return 60
    }

    /// Tabs that are due: temporary, opened on this device (a dormant mirror
    /// has no presence and its age is unknown here), not selected, not part
    /// of a live split and without an uncommitted local intent.
    static func dueTabs(
        _ tabs: [MobileTabRecord], selectedTabID: UUID?,
        snapshot: CompanionSnapshot, now: Date
    ) -> [MobileTabRecord] {
        let policies = Dictionary(
            snapshot.visibleWorkspaces.map { ($0.id, $0.archivePolicy) },
            uniquingKeysWith: { first, _ in first }
        )
        let splitMembers = Set(snapshot.splitGroups.filter { !$0.isDeleted }
            .flatMap(\.topology.memberIDs))
        return tabs.filter { tab in
            guard tab.mode == .normal, !tab.isSaved, tab.id != selectedTabID,
                  tab.presenceID != nil, tab.pendingSharedMutations.isEmpty,
                  let nodeID = tab.treeNodeID, !splitMembers.contains(nodeID),
                  let workspaceID = tab.workspaceID,
                  let policy = policies[workspaceID],
                  let age = effectiveAge(for: policy) else { return false }
            return now.timeIntervalSince(tab.lastActiveAt) >= age
        }
    }
}

extension CompanionSnapshot {
    /// Open archive entries, newest first.
    public var openArchiveEntries: [TabArchiveEntryRecord] {
        archiveEntries.filter { !$0.isDeleted && !$0.restored }
            .sorted { $0.archivedAtWindowsMicroseconds > $1.archivedAtWindowsMicroseconds }
    }

    var archivedPageIDs: Set<TreeNodeID> {
        Set(archiveEntries.filter { !$0.isDeleted && !$0.restored }
            .flatMap { $0.snapshot.pages.map(\.treeNodeID) })
    }
}

extension LocalFirstRepository {
    static let windowsToUnixMicroseconds: Int64 = 11_644_473_600_000_000

    /// Writes one automatic archive entry for a temporary page and returns its
    /// ID; nil, with nothing changed, when the page is not archivable (anymore).
    func archiveMobilePage(_ nodeID: TreeNodeID, now: Date) async throws -> UUID? {
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        guard let node = snapshot.treeNodes.first(where: { $0.id == nodeID }),
              !node.isDeleted, node.isTemporary, node.kind == .savedPage,
              let kind = node.targetKind,
              let target = try? SharedTabTarget(kind: kind, url: node.url ?? "", localScheme: node.localScheme),
              !snapshot.archivedPageIDs.contains(nodeID),
              !snapshot.splitGroups.contains(where: { !$0.isDeleted && $0.topology.memberIDs.contains(nodeID) })
        else { return nil }
        let page = SharedArchivePageSnapshot(
            treeNodeID: node.id, parentID: node.parentID, sortKey: node.syncSortKey,
            title: node.title, target: target, homeTarget: node.homeTarget
        )
        let archive = SharedArchiveSnapshot(workspaceID: node.workspaceID, pages: [page], split: nil)
        let id = try archive.archiveID()
        let existing = snapshot.archiveEntries.firstIndex { $0.id == id }
        if let existing, snapshot.archiveEntries[existing].isDeleted { return nil }
        let record = try TabArchiveEntryRecord(
            id: id, snapshot: archive, reason: .automatic,
            archivedAtWindowsMicroseconds: Int64(now.timeIntervalSince1970 * 1_000_000)
                + Self.windowsToUnixMicroseconds,
            restored: false,
            version: try nextVersion().normalized(for: TabArchiveEntryRecord.syncFields)
        )
        var working = snapshot
        if let existing { working.archiveEntries[existing] = record } else { working.archiveEntries.append(record) }
        try await commitImportedSnapshot(working)
        return id
    }

    /// Marks an open entry restored and returns its pages. An entry whose
    /// pages are all gone stays open (the Mac's `CanRestore` refuses it too).
    func restoreMobileArchive(_ id: UUID) async throws -> [TreeNodeID] {
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        guard let index = snapshot.archiveEntries.firstIndex(where: { $0.id == id }),
              !snapshot.archiveEntries[index].isDeleted,
              !snapshot.archiveEntries[index].restored else { return [] }
        let live = Set(snapshot.treeNodes.filter { !$0.isDeleted }.map(\.id))
        let workspaceLive = snapshot.workspaces.contains {
            $0.id == snapshot.archiveEntries[index].snapshot.workspaceID && !$0.isDeleted
        }
        let pages = snapshot.archiveEntries[index].snapshot.pages.map(\.treeNodeID).filter(live.contains)
        // A split archived on the Mac needs its split record rebuilt; only
        // the Mac restores it, so the topology is not lost here.
        guard workspaceLive, !pages.isEmpty, snapshot.archiveEntries[index].snapshot.split == nil
        else { return [] }
        var working = snapshot
        var record = working.archiveEntries[index]
        record.restored = true
        record.version = try nextVersion().normalized(for: TabArchiveEntryRecord.syncFields)
        try record.validate()
        working.archiveEntries[index] = record
        try await commitImportedSnapshot(working)
        return pages
    }
    /// Takes back an entry this pass just wrote because its tab was used in
    /// the meantime; unlike "Restore" it needs no live page.
    func revertMobileArchive(_ id: UUID) async throws {
        await acquireMutation()
        defer { releaseMutation() }
        try await loadIfNeeded()
        guard let index = snapshot.archiveEntries.firstIndex(where: { $0.id == id }),
              !snapshot.archiveEntries[index].isDeleted,
              !snapshot.archiveEntries[index].restored else { return }
        var working = snapshot
        working.archiveEntries[index].restored = true
        working.archiveEntries[index].version = try nextVersion().normalized(for: TabArchiveEntryRecord.syncFields)
        try working.archiveEntries[index].validate()
        try await commitImportedSnapshot(working)
    }
}

extension CompanionAppModel {
    /// One archive pass in the foreground. Each due tab gets its entry first;
    /// only then is the local runtime dropped and its presence closed. Every
    /// `await` gives the user a chance to pick the tab up again, so it is
    /// checked again afterwards and the entry is taken back if it was used.
    public func runMobileAutoArchive(_ browser: MobileBrowserController, now: Date = Date()) async {
        await closeTabsArchivedElsewhere(browser)
        var changed = false
        let due = MobileTabArchivePolicy.dueTabs(
            browser.normalTabs, selectedTabID: browser.selectedTabID, snapshot: snapshot, now: now
        )
        for candidate in due {
            if Task.isCancelled { break }
            guard let nodeID = candidate.treeNodeID, stillDue(candidate, in: browser, now: now) else { continue }
            let entryID: UUID
            do {
                guard let id = try await repository.archiveMobilePage(nodeID, now: now) else { continue }
                entryID = id
            } catch {
                presentOperationFailure(error)
                continue
            }
            changed = true
            guard stillDue(candidate, in: browser, now: now) else {
                do { try await repository.revertMobileArchive(entryID) } catch { presentOperationFailure(error) }
                continue
            }
            browser.dropArchivedTab(candidate.id)
            if let presenceID = candidate.presenceID {
                await mobileSharedIntentTasks[candidate.id]?.value
                await closePublishedMobileTab(presenceID.rawValue)
            }
        }
        guard changed else { return }
        try? await refreshLocalState()
        // Archive records have no per-record enqueue path (see the portable
        // import); the reseed carries them to the other devices.
        localSnapshotReseedRequired = true
        await sync()
    }

    /// Unchanged since the pass chose it: not selected, not used, not
    /// loading and without a capture in flight.
    private func stillDue(_ tab: MobileTabRecord, in browser: MobileBrowserController, now: Date) -> Bool {
        guard let current = browser.tabs.first(where: { $0.id == tab.id }),
              current.lastActiveAt == tab.lastActiveAt,
              mobileSharedIntentTasks[tab.id] == nil,
              browser.page(for: tab.id)?.isLoading != true else { return false }
        return !MobileTabArchivePolicy.dueTabs(
            [current], selectedTabID: browser.selectedTabID, snapshot: snapshot, now: now
        ).isEmpty
    }

    /// Pages another device archived (the Mac's `CloseArchived`): their local
    /// tabs close here as well, except the one the user is looking at.
    private func closeTabsArchivedElsewhere(_ browser: MobileBrowserController) async {
        let archived = snapshot.archivedPageIDs
        guard !archived.isEmpty else { return }
        func closable(_ id: UUID) -> MobileTabRecord? {
            guard let tab = browser.tabs.first(where: { $0.id == id }), tab.mode == .normal,
                  tab.id != browser.selectedTabID, !tab.isSaved,
                  tab.treeNodeID.map(archived.contains) == true,
                  tab.pendingSharedMutations.isEmpty, mobileSharedIntentTasks[tab.id] == nil,
                  browser.page(for: tab.id)?.isLoading != true else { return nil }
            return tab
        }
        // Read again per tab: each close awaits, and the user may pick one up.
        for id in browser.normalTabs.map(\.id) {
            guard let tab = closable(id) else { continue }
            browser.dropArchivedTab(tab.id)
            if let presenceID = tab.presenceID {
                await closePublishedMobileTab(presenceID.rawValue)
            }
        }
    }

    /// "Restore": marks the entry restored and opens its first page.
    @discardableResult
    public func restoreMobileArchive(_ id: UUID, browser: MobileBrowserController) async -> Bool {
        let pages: [TreeNodeID]
        do {
            pages = try await repository.restoreMobileArchive(id)
        } catch {
            presentOperationFailure(error)
            return false
        }
        guard let first = pages.first else { return false }
        try? await refreshLocalState()
        localSnapshotReseedRequired = true
        defer { Task { await self.sync() } }
        guard let node = snapshot.presentedTreeNodes.first(where: { $0.id == first }) else { return false }
        reconcileBrowserSharedProjection(browser)
        return browser.openSharedPage(node) != nil
    }
}

extension MobileBrowserController {
    /// Drops an archived tab without the close feedback and without making it
    /// the "reopen closed tab" candidate: the archive list is its way back.
    func dropArchivedTab(_ id: UUID) {
        let previous = recentlyClosedTab
        close(id, feedback: false)
        recentlyClosedTab = previous
    }
}
