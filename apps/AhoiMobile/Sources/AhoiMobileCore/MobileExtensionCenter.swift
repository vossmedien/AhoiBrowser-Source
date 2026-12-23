import Foundation
import UIKit
import WebKit

/// A staged, validated package the user still has to confirm.
struct MobileExtensionCandidate: Identifiable {
    let id: UUID
    let name: String
    let version: String
    let summary: String
    let manifest: MobileExtensionManifest
    /// Problems WebKit reported while reading a package it can still load.
    let warnings: [String]
    fileprivate let staging: URL
    fileprivate let packageRoot: URL
}

/// "May this extension read and change this site?"
struct MobileExtensionSitePrompt: Identifiable, Equatable {
    let extensionID: UUID
    let name: String
    let site: String
    let isPrivate: Bool
    var id: String { "\(extensionID.uuidString)|\(site)|\(isPrivate)" }
}

/// ADR 0012 section 4, v1: the WebKit Web Extensions installed on this device.
///
/// Normal pages with the default website data store share one persistent
/// `WKWebExtensionController`. Private pages get a second, non-persistent one
/// that only ever holds extensions the user switched on for private browsing,
/// so "off by default" holds by construction. Separated Workspaces never get
/// an extension. Nothing here is synchronized.
@MainActor
public final class MobileExtensionCenter: NSObject, ObservableObject {
    public static let shared = MobileExtensionCenter(
        root: URL.applicationSupportDirectory.appending(path: "AhoiExtensions", directoryHint: .isDirectory),
        configuration: .init(identifier: UUID(uuidString: "6F0C1C6E-4C1E-4E2B-9E37-0A7B5E0D4A12")!)
    )

    @Published private(set) var records: [MobileExtensionRecord] = []
    /// Extensions that are enabled but could not be started, with the reason.
    @Published private(set) var loadFailures: [UUID: String] = [:]
    @Published private(set) var sitePrompt: MobileExtensionSitePrompt?
    /// Counts every change of what pages may run.
    @Published private(set) var revision = 0
    /// Counts changes after which the page on screen must load again.
    @Published private(set) var reloadRequest = 0

    let store: MobileExtensionStore
    let controller: WKWebExtensionController
    private(set) var privateController: WKWebExtensionController
    private(set) var contexts: [UUID: WKWebExtensionContext] = [:]
    private(set) var privateContexts: [UUID: WKWebExtensionContext] = [:]
    private var webExtensions: [UUID: WKWebExtension] = [:]
    private var manifests: [UUID: MobileExtensionManifest] = [:]
    /// Site decisions made in private tabs. Memory only: a private visit must
    /// not leave its host behind.
    private var privateDecisions: [UUID: [String: MobileExtensionSiteDecision]] = [:]
    private var postponedPrompts: Set<String> = []
    private var preparation: Task<Void, Never>?
    lazy var popup = MobileExtensionPopupPresenter(center: self)

    init(root: URL, configuration: WKWebExtensionController.Configuration) {
        store = MobileExtensionStore(root: root)
        controller = WKWebExtensionController(configuration: configuration)
        privateController = WKWebExtensionController(configuration: .nonPersistent())
        super.init()
        controller.delegate = self
        privateController.delegate = self
    }

    var isReadOnly: Bool { store.isReadOnly }

    // MARK: Loading

    /// Reads the registry and starts every enabled extension, once.
    public func prepare() async {
        if preparation == nil {
            preparation = Task { @MainActor [weak self] in
                guard let self else { return }
                store.load()
                records = store.records
                for record in records where record.isEnabled { await start(record.id) }
                changed()
            }
        }
        await preparation?.value
    }

    /// Call before `WebPage(configuration:)`.
    func attach(
        to configuration: inout WebPage.Configuration,
        mode: MobileBrowsingMode,
        usesDefaultWebsiteDataStore: Bool
    ) {
        if mode == .privateBrowsing {
            configuration.webExtensionController = privateController
        } else if usesDefaultWebsiteDataStore {
            configuration.webExtensionController = controller
        }
    }

    private func start(_ id: UUID) async {
        guard let record = store.record(id), record.isEnabled else { return }
        do {
            let folder = store.folder(for: id)
            let manifest = try MobileExtensionManifest.parse(
                Data(contentsOf: folder.appending(path: MobileExtensionPackage.manifestName)))
            let webExtension = try await WKWebExtension(resourceBaseURL: folder)
            // The user may have disabled or removed it while WebKit read it.
            guard let current = store.record(id), current.isEnabled else { return }
            manifests[id] = manifest
            webExtensions[id] = webExtension
            if contexts[id] == nil {
                contexts[id] = try load(current, into: controller, isPrivate: false)
            }
            if current.allowsPrivate, privateContexts[id] == nil {
                privateContexts[id] = try load(current, into: privateController, isPrivate: true)
            }
            loadFailures[id] = nil
        } catch {
            loadFailures[id] = MobileExtensionMessages.describe(error)
        }
    }

    private func load(
        _ record: MobileExtensionRecord,
        into controller: WKWebExtensionController,
        isPrivate: Bool
    ) throws -> WKWebExtensionContext {
        guard let webExtension = webExtensions[record.id] else { throw CocoaError(.fileNoSuchFile) }
        let context = WKWebExtensionContext(for: webExtension)
        let identifier = record.id.uuidString.lowercased()
        context.uniqueIdentifier = identifier
        if let base = URL(string: "webkit-extension://\(identifier)/") { context.baseURL = base }
        context.hasAccessToPrivateData = isPrivate
        apply(record, to: context, isPrivate: isPrivate)
        try controller.load(context)
        return context
    }

    /// The only place that grants anything: exactly the API permissions shown
    /// at installation and exactly the sites the user allowed.
    private func apply(_ record: MobileExtensionRecord, to context: WKWebExtensionContext, isPrivate: Bool) {
        let supported = Set(manifests[record.id]?.permissions ?? [])
        for permission in context.webExtension.requestedPermissions {
            context.setPermissionStatus(
                supported.contains(permission.rawValue) ? .grantedExplicitly : .deniedExplicitly,
                for: permission)
        }
        var decisions: [String: MobileExtensionSiteDecision] = [:]
        for site in record.allowedSites { decisions[site] = .allowed }
        for site in record.deniedSites { decisions[site] = .denied }
        if isPrivate { decisions.merge(privateDecisions[record.id] ?? [:]) { _, private_ in private_ } }
        var granted: [WKWebExtension.MatchPattern: Date] = [:]
        var denied: [WKWebExtension.MatchPattern: Date] = [:]
        for (site, decision) in decisions {
            guard let pattern = try? WKWebExtension.MatchPattern(scheme: "*", host: site, path: "/*") else {
                continue
            }
            if decision == .allowed { granted[pattern] = .distantFuture }
            if decision == .denied { denied[pattern] = .distantFuture }
        }
        context.grantedPermissionMatchPatterns = granted
        context.deniedPermissionMatchPatterns = denied
    }

    private func unload(_ context: WKWebExtensionContext?, from controller: WKWebExtensionController) {
        guard let context, context.isLoaded else { return }
        popup.close(ifShowing: context)
        do { try controller.unload(context) }
        catch { NSLog("Ahoi extension unload failed: %@", String(describing: error)) }
    }

    private func stop(_ id: UUID) {
        unload(contexts.removeValue(forKey: id), from: controller)
        unload(privateContexts.removeValue(forKey: id), from: privateController)
        loadFailures[id] = nil
    }

    // MARK: Installation

    /// Validates a user-selected folder or archive without installing it.
    func inspect(_ source: URL) async throws -> MobileExtensionCandidate {
        await prepare()
        let scoped = source.startAccessingSecurityScopedResource()
        defer { if scoped { source.stopAccessingSecurityScopedResource() } }
        let staging = store.newStagingFolder()
        let packageRoot = try await Task.detached(priority: .userInitiated) {
            try MobileExtensionPackage.stage(source, into: staging)
        }.value
        do {
            let manifestURL = packageRoot.appending(path: MobileExtensionPackage.manifestName)
            var data = try Data(contentsOf: manifestURL)
            _ = try MobileExtensionManifest.parse(data)
            if let adapted = MobileExtensionManifest.runningWorkerAsPage(data) {
                try adapted.write(to: manifestURL, options: .atomic)
                data = adapted
            }
            let manifest = try MobileExtensionManifest.parse(data)
            let webExtension = try await WKWebExtension(resourceBaseURL: packageRoot)
            return MobileExtensionCandidate(
                id: UUID(),
                name: webExtension.displayName ?? source.deletingPathExtension().lastPathComponent,
                version: webExtension.displayVersion ?? webExtension.version ?? "",
                summary: webExtension.displayDescription ?? "",
                manifest: manifest,
                warnings: webExtension.errors.map(\.localizedDescription),
                staging: staging,
                packageRoot: packageRoot)
        } catch {
            try? FileManager.default.removeItem(at: staging)
            throw error
        }
    }

    func install(_ candidate: MobileExtensionCandidate) async throws {
        let record = MobileExtensionRecord(
            id: candidate.id, name: candidate.name, version: candidate.version,
            summary: candidate.summary, isEnabled: true, allowsPrivate: false,
            allowedSites: [], deniedSites: [])
        defer { try? FileManager.default.removeItem(at: candidate.staging) }
        try store.install(record, from: candidate.packageRoot)
        records = store.records
        await start(record.id)
        changed(reload: true)
    }

    func discard(_ candidate: MobileExtensionCandidate) {
        try? FileManager.default.removeItem(at: candidate.staging)
    }

    // MARK: Management

    func setEnabled(_ enabled: Bool, for id: UUID) async throws {
        try mutate(id) { $0.isEnabled = enabled }
        if enabled { await start(id) } else { stop(id) }
        changed(reload: true)
    }

    func setAllowsPrivate(_ allowed: Bool, for id: UUID) async throws {
        try mutate(id) { $0.allowsPrivate = allowed }
        if allowed {
            await start(id)
        } else {
            unload(privateContexts.removeValue(forKey: id), from: privateController)
            privateDecisions[id] = nil
        }
        changed(reload: true)
    }

    /// Stops the extension and deletes its files, permissions and stored data.
    func remove(_ id: UUID) async throws {
        guard !store.isReadOnly, var record = store.record(id) else { throw CocoaError(.fileWriteNoPermission) }
        // WebKit hands out an extension's data only for a loaded context.
        record.isEnabled = true
        record.allowsPrivate = false
        record.allowedSites = []
        record.deniedSites = []
        if contexts[id] == nil {
            if webExtensions[id] == nil {
                webExtensions[id] = try? await WKWebExtension(resourceBaseURL: store.folder(for: id))
            }
            contexts[id] = try? load(record, into: controller, isPrivate: false)
        }
        let types = WKWebExtensionController.allExtensionDataTypes
        var data: WKWebExtension.DataRecord?
        if let context = contexts[id] {
            data = await controller.dataRecord(ofTypes: types, for: context)
        }
        stop(id)
        if let data { await controller.removeData(ofTypes: types, from: [data]) }
        try store.remove(id)
        records = store.records
        webExtensions[id] = nil
        manifests[id] = nil
        privateDecisions[id] = nil
        changed(reload: true)
    }

    private func mutate(_ id: UUID, _ change: (inout MobileExtensionRecord) -> Void) throws {
        guard var record = store.record(id) else { return }
        change(&record)
        try store.update(record)
        records = store.records
    }

    // MARK: Site permissions

    func decision(for id: UUID, site: String, isPrivate: Bool) -> MobileExtensionSiteDecision {
        if isPrivate, let decision = privateDecisions[id]?[site] { return decision }
        return store.record(id)?.decision(for: site) ?? .undecided
    }

    func setDecision(_ decision: MobileExtensionSiteDecision, for id: UUID, site: String, isPrivate: Bool) throws {
        // A refusal of something that never ran leaves the page as it is.
        let previous = self.decision(for: id, site: site, isPrivate: isPrivate)
        if isPrivate {
            privateDecisions[id, default: [:]][site] = decision
        } else {
            try mutate(id) { $0.set(decision, for: site) }
            if let record = store.record(id), let context = contexts[id] {
                apply(record, to: context, isPrivate: false)
            }
        }
        if let record = store.record(id), let context = privateContexts[id] {
            apply(record, to: context, isPrivate: true)
        }
        changed(reload: previous != decision && (previous == .allowed || decision == .allowed))
    }

    /// Whether the extension asks to read or change this page at all.
    func wantsAccess(_ id: UUID, to url: URL) -> Bool {
        webExtensions[id]?.allRequestedMatchPatterns.contains { $0.matches(url) } ?? false
    }

    /// Offers the next open question for the page on screen, or withdraws a
    /// question that no longer belongs to it.
    func updatePrompt(url: URL?, isPrivate: Bool) {
        var next: MobileExtensionSitePrompt?
        if let url, let site = MobileExtensionRecord.site(for: url) {
            let running = isPrivate ? privateContexts : contexts
            next = records.lazy
                .filter { running[$0.id] != nil && self.wantsAccess($0.id, to: url) }
                .filter { self.decision(for: $0.id, site: site, isPrivate: isPrivate) == .undecided }
                .map { MobileExtensionSitePrompt(extensionID: $0.id, name: $0.name, site: site, isPrivate: isPrivate) }
                .first { !self.postponedPrompts.contains($0.id) }
        }
        if sitePrompt != next { sitePrompt = next }
    }

    /// `.undecided` means "not now": nothing is stored, and the question
    /// stays away until the next launch.
    func answer(_ prompt: MobileExtensionSitePrompt, _ decision: MobileExtensionSiteDecision) {
        sitePrompt = nil
        guard decision != .undecided else {
            postponedPrompts.insert(prompt.id)
            return
        }
        do {
            try setDecision(decision, for: prompt.extensionID, site: prompt.site, isPrivate: prompt.isPrivate)
        } catch {
            loadFailures[prompt.extensionID] = MobileExtensionMessages.describe(error)
        }
    }

    // MARK: Page menu

    func running(isPrivate: Bool) -> [MobileExtensionRecord] {
        let running = isPrivate ? privateContexts : contexts
        return records.filter { running[$0.id] != nil }
    }

    func manifest(for id: UUID) -> MobileExtensionManifest? {
        if let manifest = manifests[id] { return manifest }
        guard let data = try? Data(contentsOf: store.folder(for: id)
            .appending(path: MobileExtensionPackage.manifestName)) else { return nil }
        return try? MobileExtensionManifest.parse(data)
    }

    func icon(for id: UUID) -> UIImage? {
        webExtensions[id]?.icon(for: CGSize(width: 32, height: 32))
    }

    func performAction(for id: UUID, isPrivate: Bool) {
        guard let context = (isPrivate ? privateContexts : contexts)[id] else { return }
        popup.expect(context)
        context.performAction(for: nil)
    }

    // MARK: Private session

    /// The private website data is gone; so is everything the extensions
    /// kept or were told during that session.
    func endPrivateSession() {
        for context in privateContexts.values { unload(context, from: privateController) }
        privateContexts = [:]
        privateDecisions = [:]
        postponedPrompts = postponedPrompts.filter { !$0.hasSuffix("|true") }
        privateController = WKWebExtensionController(configuration: .nonPersistent())
        privateController.delegate = self
        for record in records where record.isEnabled && record.allowsPrivate && webExtensions[record.id] != nil {
            privateContexts[record.id] = try? load(record, into: privateController, isPrivate: true)
        }
        changed()
    }

    private func changed(reload: Bool = false) {
        records = store.records
        revision &+= 1
        if reload { reloadRequest &+= 1 }
    }
}

/// Requests the extension starts itself are always refused: the only way to a
/// permission is the question Ahoi asks the user.
extension MobileExtensionCenter: WKWebExtensionControllerDelegate {
    public func webExtensionController(
        _ controller: WKWebExtensionController,
        promptForPermissions permissions: Set<WKWebExtension.Permission>,
        in tab: (any WKWebExtensionTab)?,
        for extensionContext: WKWebExtensionContext,
        completionHandler: @escaping (Set<WKWebExtension.Permission>, Date?) -> Void
    ) {
        completionHandler([], nil)
    }

    public func webExtensionController(
        _ controller: WKWebExtensionController,
        promptForPermissionToAccess urls: Set<URL>,
        in tab: (any WKWebExtensionTab)?,
        for extensionContext: WKWebExtensionContext,
        completionHandler: @escaping (Set<URL>, Date?) -> Void
    ) {
        completionHandler([], nil)
    }

    public func webExtensionController(
        _ controller: WKWebExtensionController,
        promptForPermissionMatchPatterns patterns: Set<WKWebExtension.MatchPattern>,
        in tab: (any WKWebExtensionTab)?,
        for extensionContext: WKWebExtensionContext,
        completionHandler: @escaping (Set<WKWebExtension.MatchPattern>, Date?) -> Void
    ) {
        completionHandler([], nil)
    }

    public func webExtensionController(
        _ controller: WKWebExtensionController,
        presentActionPopup action: WKWebExtension.Action,
        for context: WKWebExtensionContext,
        completionHandler: @escaping ((any Error)?) -> Void
    ) {
        popup.present(action, for: context, completionHandler: completionHandler)
    }
}
