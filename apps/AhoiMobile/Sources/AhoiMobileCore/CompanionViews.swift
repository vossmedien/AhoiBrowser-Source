import Foundation
import SwiftUI
import AhoiCloudKitSpike

public struct CompanionRootView: View {
    @ObservedObject private var model: CompanionAppModel
    @Environment(\.openURL) private var systemOpenURL
    private let overriddenOpenURL: OpenURLAction?
    private let onOpenTreeNode: ((TreeNodeID) -> Void)?
    private let libraryBrowser: MobileBrowserController?
    private let accentTint: Color
    private let onHistory: (() -> Void)?
    private let onDownloads: (() -> Void)?
    private let onDone: (() -> Void)?
    // Read at the sheet root, outside NavigationSplitView, so it dismisses the
    // library sheet itself rather than popping a pushed detail column.
    @Environment(\.dismiss) private var dismissLibrary
    @State private var selectedWorkspaceID: WorkspaceID?
    @State private var query = ""
    @State private var draftTitle = ""
    @State private var draftURL = ""
    @State private var creationKind: CreationKind?
    @State private var creationWorkspaceID: WorkspaceID?
    @State private var workspacePendingDeletion: WorkspaceID?
    @State private var workspacePendingRename: Workspace?
    @State private var workspacePendingMerge: WorkspaceMergeRequest?
    @State private var renameDraft = ""
    @State private var selectedRemoteDeviceID: DeviceID?
    @State private var settingsPresented = false
    @State private var sendLinkPresented = false
    @State private var bookmarksPresented = false
    @State private var favoritesFailure: MobileWorkspaceFavorites.Failure?
    @Binding private var syncEnabled: Bool

    public init(
        model: CompanionAppModel,
        syncEnabled: Binding<Bool>,
        openURL: OpenURLAction? = nil,
        onOpenTreeNode: ((TreeNodeID) -> Void)? = nil,
        libraryBrowser: MobileBrowserController? = nil,
        accentTint: Color = .accentColor,
        onHistory: (() -> Void)? = nil,
        onDownloads: (() -> Void)? = nil,
        onDone: (() -> Void)? = nil
    ) {
        self.model = model
        self._syncEnabled = syncEnabled
        self.overriddenOpenURL = openURL
        self.onOpenTreeNode = onOpenTreeNode
        self.libraryBrowser = libraryBrowser
        self.accentTint = accentTint
        self.onHistory = onHistory
        self.onDownloads = onDownloads
        self.onDone = onDone
    }

    private var openURL: OpenURLAction { overriddenOpenURL ?? systemOpenURL }

    public var body: some View {
        NavigationSplitView {
            if query.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            List(selection: $selectedWorkspaceID) {
                if let libraryBrowser {
                    MobileLibraryShortcuts(onSaved: { bookmarksPresented = true },
                                           onHistory: onHistory, onDownloads: onDownloads)
                    MobileSidebarFavoritesMount(
                        model: model,
                        browser: libraryBrowser,
                        accentTint: accentTint,
                        showsEmptyFavorites: true,
                        failure: $favoritesFailure,
                        onOpenTreeNode: { onOpenTreeNode?($0) }
                    ) { _ in EmptyView() }
                    MobileLibrarySiteGroupsSection(
                        model: model,
                        browser: libraryBrowser,
                        accentTint: accentTint
                    )
                }

                if !model.snapshot.visibleWorkspaces.isEmpty ||
                    !model.separatedWorkspaces.entries.isEmpty {
                    Section(L("root.workspaces", "Workspaces")) {
                    ForEach(model.snapshot.visibleWorkspaces) { workspace in
                        HStack(spacing: 8) {
                            WorkspaceIcon(workspace: workspace)
                            Text(workspace.name)
                        }
                        .tag(workspace.id)
                        .accessibilityIdentifier(
                            "browser.library.workspace.\(stableUUID(workspace.id.rawValue))"
                        )
                        .contextMenu {
                            Button(L("action.rename", "Rename")) {
                                renameDraft = workspace.name
                                workspacePendingRename = workspace
                            }
                            .accessibilityIdentifier(
                                "browser.library.workspace.rename.\(stableUUID(workspace.id.rawValue))"
                            )
                            mergeMenu(for: workspace)
                            Button(L("workspace.delete", "Delete workspace"), role: .destructive) {
                                workspacePendingDeletion = workspace.id
                            }
                            .accessibilityIdentifier(
                                "browser.library.workspace.delete.\(stableUUID(workspace.id.rawValue))"
                            )
                        }
                    }
                    SeparatedWorkspaceRows(
                        coordinator: model.separatedWorkspaces,
                        accentTint: .accentColor,
                        onOpen: nil
                    )
                    }
                }

                if !model.snapshot.visibleBookmarks.isEmpty {
                    Section(CompanionL10n.string("library.saved", fallback: "Saved")) {
                        CompanionBookmarkLibraryEntry { bookmarksPresented = true }
                    }
                }

                if !model.tabsFromOtherDevices.isEmpty {
                    Section {
                        ForEach(filteredRemoteTabs) { tab in
                            remoteTabRow(tab)
                                // The rows carry their own device label and
                                // spacing; the stock hairlines only add noise.
                                .listRowSeparator(.hidden)
                        }
                    } header: {
                        HStack {
                            Text(CompanionL10n.string(
                                "library.other_devices",
                                fallback: "Other Devices"
                            ))
                            Spacer()
                            Menu {
                                Button(CompanionL10n.string(
                                    "device_filter.all",
                                    fallback: "All devices"
                                )) {
                                    selectedRemoteDeviceID = nil
                                }
                                ForEach(remoteDevices) { device in
                                    Button(device.name) {
                                        selectedRemoteDeviceID = device.id
                                    }
                                }
                            } label: {
                                Image(systemName: selectedRemoteDeviceID == nil
                                      ? "line.3.horizontal.decrease.circle"
                                      : "line.3.horizontal.decrease.circle.fill")
                                    .accessibilityLabel(CompanionL10n.string(
                                        "device_filter.accessibility",
                                        fallback: "Filter device tabs"
                                    ))
                            }
                        }
                    }
                }
            }
            .scrollContentBackground(.hidden)
            .background(MobileBrowserChromeTheme.mist)
            .accessibilityIdentifier("browser.library.root")
            .navigationTitle(CompanionL10n.string(
                "library.title",
                fallback: "Library"
            ))
            .modifier(LibraryDoneToolbar(onDone: libraryDoneAction))
            .toolbar {
                ToolbarItem(placement: .automatic) {
                    Menu {
                        Button(L("workspace.title", "Workspace")) { beginCreation(.workspace) }
                            .accessibilityIdentifier("browser.library.create.workspace")
                        Button(L("folder.title", "Folder")) { beginCreation(.folder) }
                            .disabled(model.snapshot.visibleWorkspaces.isEmpty)
                            .accessibilityIdentifier("browser.library.create.folder")
                        Button(L("saved_page.title", "Saved page")) { beginCreation(.savedPage) }
                            .disabled(model.snapshot.visibleWorkspaces.isEmpty)
                            .accessibilityIdentifier("browser.library.create.saved-page")
                        if libraryBrowser == nil {
                            Button(L("library.saved", "Saved")) { bookmarksPresented = true }
                        }
                        Divider()
                        Toggle(L("settings.sync.enabled", "Sync with iCloud"), isOn: $syncEnabled)
                        if syncEnabled && !model.isSyncConfigured {
                            Text(L(
                                "settings.sync.configuration_short",
                                "Apple configuration or encryption key is missing"
                            ))
                        }
                    } label: {
                        Label(L("action.manage", "Manage"), systemImage: "plus.circle")
                    }
                    .accessibilityIdentifier("browser.library.manage")
                }
                ToolbarItem(placement: .automatic) {
                    Button {
                        Task { await model.sync() }
                    } label: {
                        Label(L("action.sync_now", "Sync now"), systemImage: "arrow.triangle.2.circlepath")
                    }
                    .accessibilityHint(L(
                        "sync.action.hint",
                        "Starts a CloudKit sync when a provider is configured."
                    ))
                    .disabled(!model.isSyncConfigured)
                }
                ToolbarItemGroup(placement: .automatic) {
                    Button {
                        sendLinkPresented = true
                    } label: {
                        Label(L("send_link.title", "Send link"), systemImage: "paperplane")
                    }
                    .disabled(!model.isRemoteControlAvailable || remoteDevices.isEmpty)

                    Button {
                        settingsPresented = true
                    } label: {
                        Label(L("settings.title", "Settings"), systemImage: "gearshape")
                    }
                }
            }
            .overlay {
                if libraryBrowser == nil && model.snapshot.visibleWorkspaces.isEmpty && model.tabsFromOtherDevices.isEmpty {
                    Text(L("root.empty", "No synced data yet"))
                        .foregroundStyle(.secondary)
                        .padding()
                }
            }
            } else {
                CompanionSearchResultsView(
                    results: model.searchResults,
                    openURL: openURL,
                    onOpenTreeNode: onOpenTreeNode
                )
            }
        } detail: {
            Group {
            if let workspace = model.snapshot.visibleWorkspaces.first(where: { $0.id == selectedWorkspaceID }) {
                WorkspaceDetailView(
                    workspace: workspace,
                    nodes: model.snapshot.presentedTreeNodes.filter { $0.workspaceID == workspace.id },
                    tabs: model.visibleTabs(for: workspace.id),
                    moveTargets: CompanionMoveTargetBuilder.targets(
                        snapshot: model.snapshot
                    ),
                    actionableTabIDs: model.actionableRemoteTabIDs,
                    openURL: openURL,
                    onOpenTreeNode: onOpenTreeNode,
                    remoteControlAvailable: model.isRemoteControlAvailable,
                    onRemoteOpen: { tab in
                        Task { await model.remotelyOpen(tab) }
                    },
                    onRemoteFocus: { tab in
                        Task { await model.remotelyFocus(tab) }
                    },
                    onRemoteClose: { tab in
                        Task { await model.remotelyClose(tab) }
                    },
                    onDeleteNode: { node in
                        Task { await model.deleteTreeNode(node.id) }
                    },
                    onRenameNode: { node, title in
                        Task { await model.renameTreeNode(node.id, title: title) }
                    },
                    onMoveNode: { node, target in
                        Task {
                            await model.moveTreeNode(
                                node.id,
                                workspaceID: target.workspaceID,
                                parentID: target.parentID
                            )
                        }
                    },
                    onReorderNode: { node, successorID in
                        Task {
                            await model.reorderTreeNode(
                                node.id,
                                before: successorID
                            )
                        }
                    }
                )
            } else {
                ContentUnavailableView(
                    L("workspace.select", "Select a workspace"),
                    systemImage: "sidebar.left",
                    description: Text(L(
                        "workspace.select.description",
                        "Workspaces, saved pages and normal device tabs remain available locally."
                    ))
                )
            }
            }
            // The detail carries its own Done in both widths: a pushed compact
            // detail hides the sidebar's, and on the iPad the sidebar column of
            // a split view drops a `confirmationAction` item entirely, which
            // left the library sheet without any explicit dismissal.
            .modifier(LibraryDoneToolbar(onDone: libraryDoneAction))
        }
        .tint(accentTint)
        .favoritesFailureAlert($favoritesFailure)
        .sheet(isPresented: $bookmarksPresented) {
            BookmarkLibraryView(model: model, openURL: openURL)
        }
        .searchable(
            text: $query,
            placement: .sidebar,
            prompt: L("search.prompt", "Workspaces, tabs, history")
        )
        .accessibilityIdentifier("browser.library.search")
        .onChange(of: query) { _, value in
            Task { await model.refreshSearch(query: value) }
        }
        .task {
            await model.load()
            await model.sync()
        }
        // A small form sheet instead of a text-field alert: an alert presentation
        // could outlive the pushed Workspace detail and resurface after the
        // library closed, blocking Done and the browser underneath.
        .sheet(isPresented: creationPresented) {
            NavigationStack {
                Form {
                    if creationKind == .folder || creationKind == .savedPage {
                        Picker(L("workspace.title", "Workspace"), selection: $creationWorkspaceID) {
                            ForEach(model.snapshot.visibleWorkspaces) { Text($0.name).tag(Optional($0.id)) }
                        }.accessibilityIdentifier("browser.library.create.target")
                    }
                    TextField(L("field.name", "Name"), text: $draftTitle)
                        .accessibilityIdentifier("browser.library.create.name")
                    if creationKind == .savedPage {
                        TextField("https://…", text: $draftURL)
                            .keyboardType(.URL)
                            .textInputAutocapitalization(.never)
                            .accessibilityIdentifier("browser.library.create.url")
                    }
                }
                .navigationTitle(creationTitle)
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .cancellationAction) {
                        Button(L("action.cancel", "Cancel")) { resetCreation() }
                            .accessibilityIdentifier("browser.library.create.cancel")
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        Button(L("action.create", "Create")) { commitCreation() }
                            .disabled(draftTitle.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty ||
                                      (creationKind != .workspace && !model.snapshot.visibleWorkspaces.contains { $0.id == creationWorkspaceID }))
                            .accessibilityIdentifier("browser.library.create.confirm")
                    }
                }
            }
            .presentationDetents([.medium])
        }
        .confirmationDialog(
            L("workspace.delete.confirmation", "Delete workspace and its tree?"),
            isPresented: Binding(
                get: { workspacePendingDeletion != nil },
                set: { if !$0 { workspacePendingDeletion = nil } }
            ),
            titleVisibility: .visible
        ) {
            Button(L("action.delete", "Delete"), role: .destructive) {
                guard let id = workspacePendingDeletion else { return }
                Task { await model.deleteWorkspace(id) }
                workspacePendingDeletion = nil
            }
            .accessibilityIdentifier("browser.library.workspace.delete.confirm")
            Button(L("action.cancel", "Cancel"), role: .cancel) {
                workspacePendingDeletion = nil
            }
            .accessibilityIdentifier("browser.library.workspace.delete.cancel")
        }
        .confirmationDialog(
            mergeConfirmationTitle,
            isPresented: Binding(
                get: { workspacePendingMerge != nil },
                set: { if !$0 { workspacePendingMerge = nil } }
            ),
            titleVisibility: .visible,
            presenting: workspacePendingMerge
        ) { request in
            Button(L("workspace.merge.as_folder", "Merge as folder")) {
                merge(request, intoFolder: true)
            }
            .accessibilityIdentifier("browser.library.workspace.merge.folder")
            Button(L("workspace.merge.flat", "Merge without folder")) {
                merge(request, intoFolder: false)
            }
            .accessibilityIdentifier("browser.library.workspace.merge.flat")
            Button(L("action.cancel", "Cancel"), role: .cancel) {
                workspacePendingMerge = nil
            }
        } message: { request in
            Text(mergeConfirmationMessage(request))
        }
        .alert(
            L("workspace.rename", "Rename workspace"),
            isPresented: Binding(
                get: { workspacePendingRename != nil },
                set: { if !$0 { workspacePendingRename = nil } }
            )
        ) {
            TextField(L("field.name", "Name"), text: $renameDraft)
                .accessibilityIdentifier("browser.library.workspace.rename.field")
            Button(L("action.cancel", "Cancel"), role: .cancel) {
                workspacePendingRename = nil
            }
            .accessibilityIdentifier("browser.library.workspace.rename.cancel")
            Button(L("action.save", "Save")) {
                guard let workspace = workspacePendingRename else { return }
                Task { await model.renameWorkspace(workspace.id, name: renameDraft) }
                workspacePendingRename = nil
            }
            .accessibilityIdentifier("browser.library.workspace.rename.save")
        }
        .sheet(isPresented: $settingsPresented) {
            CompanionSettingsView(model: model, syncEnabled: $syncEnabled, contentBlocker: libraryBrowser?.contentBlocker)
        }
        .sheet(isPresented: $sendLinkPresented) {
            CompanionSendLinkView(model: model)
        }
        .safeAreaInset(edge: .top) {
            if let message = model.loadError {
                CompanionOperationErrorBanner(message: message, dismiss: model.dismissLoadError)
            }
        }
        .safeAreaInset(edge: .bottom) {
            if let receipt = model.pendingWorkspaceMergeUndo {
                WorkspaceMergeUndoBanner(
                    message: CompanionL10n.format(
                        "workspace.merge.done",
                        fallback: "“%1$@” merged into “%2$@”.",
                        receipt.previousSourceName,
                        workspaceName(receipt.targetID)
                    ),
                    undo: { Task { await model.undoWorkspaceMerge() } },
                    dismiss: model.dismissWorkspaceMergeUndo
                )
            }
        }
    }

    @ViewBuilder
    private func mergeMenu(for workspace: Workspace) -> some View {
        let targets = model.snapshot.visibleWorkspaces.filter {
            model.canMergeWorkspace(workspace.id, into: $0.id)
        }
        if !targets.isEmpty {
            Menu(L("workspace.merge", "Merge into…")) {
                ForEach(targets) { target in
                    Button(target.name) { requestMerge(workspace, into: target) }
                        .accessibilityIdentifier(
                            "browser.library.workspace.merge.\(stableUUID(workspace.id.rawValue)).\(stableUUID(target.id.rawValue))"
                        )
                }
            }
        }
    }

    /// ADR 0012: an empty Workspace merges without asking.
    private func requestMerge(_ source: Workspace, into target: Workspace) {
        let request = WorkspaceMergeRequest(source: source, target: target)
        if mergeCounts(request).pages + mergeCounts(request).folders == 0 {
            merge(request, intoFolder: true)
        } else {
            workspacePendingMerge = request
        }
    }

    private func merge(_ request: WorkspaceMergeRequest, intoFolder: Bool) {
        workspacePendingMerge = nil
        if selectedWorkspaceID == request.source.id { selectedWorkspaceID = request.target.id }
        Task {
            await model.mergeWorkspace(
                request.source.id,
                into: request.target.id,
                intoFolder: intoFolder
            )
        }
    }

    private func mergeCounts(_ request: WorkspaceMergeRequest) -> (pages: Int, folders: Int) {
        let nodes = model.snapshot.visibleTreeNodes.filter { $0.workspaceID == request.source.id }
        return (nodes.filter { $0.kind == .savedPage }.count, nodes.filter { $0.kind == .folder }.count)
    }

    private var mergeConfirmationTitle: String {
        guard let request = workspacePendingMerge else { return "" }
        return CompanionL10n.format(
            "workspace.merge.confirmation",
            fallback: "Merge “%1$@” into “%2$@”?",
            request.source.name,
            request.target.name
        )
    }

    private func mergeConfirmationMessage(_ request: WorkspaceMergeRequest) -> String {
        let counts = mergeCounts(request)
        return CompanionL10n.format(
            "workspace.merge.message",
            fallback: "%1$d pages and %2$d folders move to “%3$@”, and “%4$@” is removed. You can undo this right afterwards.",
            counts.pages,
            counts.folders,
            request.target.name,
            request.source.name
        )
    }

    private func workspaceName(_ id: WorkspaceID) -> String {
        model.snapshot.visibleWorkspaces.first { $0.id == id }?.name ?? ""
    }

    private func remoteTabRow(_ tab: RemoteTab) -> some View {
        RemoteTabRow(
            tab: tab,
            openURL: openURL,
            remoteControlAvailable: model.isRemoteControlAvailable &&
                model.actionableRemoteTabIDs.contains(tab.id),
            onRemoteOpen: { Task { await model.remotelyOpen(tab) } },
            onRemoteFocus: { Task { await model.remotelyFocus(tab) } },
            onRemoteClose: { Task { await model.remotelyClose(tab) } },
            accentTint: accentTint
        )
    }

    private var filteredRemoteTabs: [RemoteTab] {
        model.tabsFromOtherDevices.filter { tab in
            selectedRemoteDeviceID.map { $0 == tab.deviceID } ?? true
        }
    }

    private var remoteDevices: [Device] {
        let remoteDeviceIDs = Set(model.tabsFromOtherDevices.map(\.deviceID))
        return model.snapshot.devices.filter {
            remoteDeviceIDs.contains($0.id) && !$0.isDeleted && !$0.isRevoked
        }.sorted {
            $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
        }
    }

    /// Updates the caller's binding and dismisses the sheet directly: after a
    /// Workspace push the binding alone could leave the sheet on screen.
    private var libraryDoneAction: (() -> Void)? {
        guard let onDone else { return nil }
        return {
            onDone()
            dismissLibrary()
        }
    }

    private var creationPresented: Binding<Bool> {
        Binding(
            get: { creationKind != nil },
            set: { if !$0 { resetCreation() } }
        )
    }

    private var creationTitle: String {
        switch creationKind {
        case .workspace: L("workspace.new", "New workspace")
        case .folder: L("folder.new", "New folder")
        case .savedPage: L("saved_page.new", "New saved page")
        case nil: L("action.new", "New")
        }
    }

    private func beginCreation(_ kind: CreationKind) {
        draftTitle = ""
        draftURL = ""
        let spaces = model.snapshot.visibleWorkspaces
        let target = selectedWorkspaceID ?? libraryBrowser?.selectedTab?.workspaceID
        creationWorkspaceID = spaces.first { $0.id == target }?.id ?? spaces.first?.id
        // Called from the Manage menu: presenting while that menu is still
        // closing leaves its popover dismiss region behind, which then
        // swallows taps such as Done after the Workspace is created.
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(350))
            creationKind = kind
        }
    }

    private func resetCreation() {
        creationKind = nil
        draftTitle = ""
        draftURL = ""
    }

    private func commitCreation() {
        let (kind, title, url, target) = (creationKind, draftTitle, draftURL, creationWorkspaceID)
        resetCreation()
        Task {
            switch kind {
            case .workspace:
                if let workspace = await model.createWorkspace(name: title) {
                    // Push the new detail only after the form sheet has closed.
                    try? await Task.sleep(for: .milliseconds(450))
                    selectedWorkspaceID = workspace.id
                }
            case .folder:
                guard let target else { return }
                await model.createFolder(workspaceID: target, title: title)
            case .savedPage:
                guard let target else { return }
                await model.createSavedPage(workspaceID: target, title: title, url: url)
            case nil:
                break
            }
        }
    }

    private enum CreationKind { case workspace, folder, savedPage }
}
