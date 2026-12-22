import SwiftUI
import UniformTypeIdentifiers
import AhoiCloudKitSpike

/// User-facing import/export of the desktop portable Workspace file. Export
/// writes only the explicitly selected normal Workspaces; import previews new
/// and conflicting identities first and then commits one additive snapshot.
struct MobilePortableWorkspaceView: View {
    @ObservedObject private var model: CompanionAppModel
    @State private var selectedForExport: Set<WorkspaceID> = []
    @State private var includeTemporary = false
    @State private var includeArchives = true
    @State private var exportPreview: MobilePortableWorkspaceTransfer.Export?
    @State private var exportDocument: MobilePortableWorkspaceDocument?
    @State private var exporterPresented = false
    @State private var importerPresented = false
    @State private var importFile: ImportFile?
    @State private var importSelection: Set<WorkspaceID> = []
    @State private var status: String?
    @State private var failure: String?
    @State private var busy = false

    private struct ImportFile {
        let name: String
        let data: Data
        let bundle: MobilePortableWorkspaceTransfer.Bundle
    }

    init(model: CompanionAppModel) {
        self.model = model
    }

    var body: some View {
        Form {
            exportSection
            importSection
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .navigationTitle(CompanionL10n.string(
            "settings.portable.title", fallback: "Workspace File"))
        .navigationBarTitleDisplayMode(.inline)
        .onAppear {
            if selectedForExport.isEmpty {
                selectedForExport = Set(model.snapshot.visibleWorkspaces.map(\.id))
            }
        }
        .onChange(of: includeTemporary) { _, _ in exportPreview = nil }
        .onChange(of: includeArchives) { _, _ in exportPreview = nil }
        .fileExporter(
            isPresented: $exporterPresented,
            document: exportDocument,
            contentType: .json,
            defaultFilename: "Ahoi-Workspaces"
        ) { result in
            exportDocument = nil
            switch result {
            case .success: status = CompanionL10n.string(
                "settings.portable.export.done", fallback: "Workspace file saved.")
            case .failure(let error):
                failure = error.localizedDescription
            }
        }
        .fileImporter(
            isPresented: $importerPresented,
            allowedContentTypes: [.json],
            allowsMultipleSelection: false
        ) { result in
            load(result)
        }
    }

    private var exportSection: some View {
        Section {
            ForEach(model.snapshot.visibleWorkspaces) { workspace in
                Toggle(isOn: binding(for: workspace.id)) {
                    Text(workspace.name)
                }
                .accessibilityIdentifier("settings.portable.workspace.\(workspace.id.rawValue.uuidString)")
            }
            Toggle(CompanionL10n.string(
                "settings.portable.include_temporary",
                fallback: "Include temporary tabs"
            ), isOn: $includeTemporary)
            Toggle(CompanionL10n.string(
                "settings.portable.include_archives",
                fallback: "Include archives"
            ), isOn: $includeArchives)
            Button {
                prepareExport()
            } label: {
                Label(
                    CompanionL10n.string(
                        "settings.portable.export.prepare", fallback: "Create preview"),
                    systemImage: "doc.text.magnifyingglass"
                )
            }
            .disabled(selectedForExport.isEmpty)
            .accessibilityIdentifier("settings.portable.export.prepare")
            if let preview = exportPreview {
                LabeledContent(
                    CompanionL10n.string(
                        "settings.portable.export.summary", fallback: "Content"),
                    value: CompanionL10n.format(
                        "settings.portable.export.counts",
                        fallback: "%d Workspaces · %d pages · %d folders · %d archives",
                        preview.workspaceCount, preview.pageCount, preview.folderCount,
                        preview.archiveCount
                    )
                )
                if preview.excludedEntries > 0 {
                    Text(CompanionL10n.format(
                        "settings.portable.export.excluded",
                        fallback: "%d entries stay on this device (local-only targets, empty titles or foreign sort keys).",
                        preview.excludedEntries
                    ))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                }
                Button {
                    exportDocument = MobilePortableWorkspaceDocument(data: preview.data)
                    exporterPresented = true
                } label: {
                    Label(CompanionL10n.string(
                        "settings.portable.export.save", fallback: "Save file…"),
                        systemImage: "square.and.arrow.up")
                }
                .accessibilityIdentifier("settings.portable.export.save")
            }
        } header: {
            Text(CompanionL10n.string(
                "settings.portable.export.header", fallback: "Export"))
        } footer: {
            Text(CompanionL10n.string(
                "settings.portable.export.footer",
                fallback: "The file contains only Workspace structure and page addresses. Nothing is uploaded."))
        }
    }

    private var importSection: some View {
        Section {
            Button {
                importerPresented = true
            } label: {
                Label(CompanionL10n.string(
                    "settings.portable.import.check", fallback: "Check Workspace file…"),
                    systemImage: "doc.badge.plus")
            }
            .disabled(busy)
            .accessibilityIdentifier("settings.portable.import.check")
            if let importFile {
                Text(importFile.name)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                ForEach(importFile.bundle.workspaces, id: \.id) { workspace in
                    Toggle(isOn: importBinding(for: workspace.id)) {
                        Label(workspace.name, systemImage: "square.stack")
                    }
                    .disabled(busy)
                }
                if let analysis = importAnalysis {
                    importSummary(analysis)
                }
                Button {
                    commitImport()
                } label: {
                    Label(CompanionL10n.string(
                        "settings.portable.import.apply", fallback: "Import"),
                        systemImage: "square.and.arrow.down")
                }
                .disabled(busy || importSelection.isEmpty || importAnalysis?.hasConflicts != false)
                .accessibilityIdentifier("settings.portable.import.apply")
            }
        } header: {
            Text(CompanionL10n.string(
                "settings.portable.import.header", fallback: "Import"))
        } footer: {
            Text(CompanionL10n.string(
                "settings.portable.import.footer",
                fallback: "Only conflict-free additions are imported. Existing Workspaces, pages and archives are never overwritten."))
        }
    }

    @ViewBuilder
    private func importSummary(_ analysis: MobilePortableWorkspaceTransfer.Analysis) -> some View {
        ForEach(analysis.workspaces, id: \.id) { workspace in
            LabeledContent(workspace.name) {
                Text(destinationLabel(workspace.destination))
                    .foregroundStyle(workspace.destination == .conflict ? .red : .secondary)
            }
        }
        LabeledContent(
            CompanionL10n.string("settings.portable.import.nodes", fallback: "Pages and folders"),
            value: CompanionL10n.format(
                "settings.portable.import.node_counts",
                fallback: "%d new · %d unchanged · %d conflicting",
                analysis.newNodes, analysis.identicalNodes, analysis.conflictingNodes
            )
        )
        if analysis.hasConflicts {
            Text(CompanionL10n.string(
                "settings.portable.import.conflict",
                fallback: "The file changes data that already exists here. Nothing is imported; the existing data is kept."))
            .font(.caption)
            .foregroundStyle(.red)
            .accessibilityIdentifier("settings.portable.import.conflict")
        } else if !analysis.hasChanges {
            Text(CompanionL10n.string(
                "settings.portable.import.unchanged",
                fallback: "This file is already on this device. Importing changes nothing."))
            .font(.caption)
            .foregroundStyle(.secondary)
        }
    }

    private var importAnalysis: MobilePortableWorkspaceTransfer.Analysis? {
        guard let importFile else { return nil }
        let selected = importFile.bundle.workspaces.filter {
            importSelection.contains($0.id)
        }
        guard !selected.isEmpty else { return nil }
        let value = MobilePortableWorkspaceTransfer.Bundle(
            workspaces: selected,
            nodes: importFile.bundle.nodes.filter { importSelection.contains($0.workspaceID) },
            splits: importFile.bundle.splits.filter { importSelection.contains($0.workspaceID) },
            archives: importFile.bundle.archives.filter {
                importSelection.contains($0.snapshot.workspaceID)
            }
        )
        return MobilePortableWorkspaceTransfer.analyze(value, in: model.snapshot)
    }

    private func binding(for id: WorkspaceID) -> Binding<Bool> {
        Binding(
            get: { selectedForExport.contains(id) },
            set: { isOn in
                if isOn { selectedForExport.insert(id) } else { selectedForExport.remove(id) }
                exportPreview = nil
            }
        )
    }

    private func importBinding(for id: WorkspaceID) -> Binding<Bool> {
        Binding(
            get: { importSelection.contains(id) },
            set: { isOn in
                if isOn { importSelection.insert(id) } else { importSelection.remove(id) }
            }
        )
    }

    private func prepareExport() {
        failure = nil
        status = nil
        do {
            exportPreview = try MobilePortableWorkspaceTransfer.export(
                from: model.snapshot,
                workspaceIDs: Array(selectedForExport),
                includeTemporary: includeTemporary,
                includeArchives: includeArchives
            )
        } catch {
            exportPreview = nil
            failure = CompanionL10n.string(
                "settings.portable.export.failed",
                fallback: "The selected Workspaces cannot be written as a portable file.")
        }
    }

    private func load(_ result: Result<[URL], Error>) {
        failure = nil
        status = nil
        importFile = nil
        importSelection = []
        do {
            guard let url = try result.get().first else { return }
            let accessed = url.startAccessingSecurityScopedResource()
            defer { if accessed { url.stopAccessingSecurityScopedResource() } }
            let data = try Data(contentsOf: url)
            let bundle = try MobilePortableWorkspaceCodec.decode(data)
            importFile = ImportFile(name: url.lastPathComponent, data: data, bundle: bundle)
            importSelection = Set(bundle.workspaces.map(\.id))
        } catch {
            failure = CompanionL10n.string(
                "settings.portable.import.invalid",
                fallback: "This is not a valid Ahoi Workspace file.")
        }
    }

    private func commitImport() {
        guard let importFile else { return }
        busy = true
        failure = nil
        status = nil
        let selection = Array(importSelection)
        Task {
            do {
                let outcome = try await model.importPortableWorkspaceFile(
                    importFile.data, workspaceIDs: selection
                )
                status = outcome.changed
                    ? CompanionL10n.format(
                        "settings.portable.import.done",
                        fallback: "Imported %d Workspaces and %d pages or folders.",
                        outcome.workspaces, outcome.nodes)
                    : CompanionL10n.string(
                        "settings.portable.import.unchanged",
                        fallback: "This file is already on this device. Importing changes nothing.")
                self.importFile = nil
                importSelection = []
            } catch MobilePortableWorkspaceTransfer.Failure.conflict {
                failure = CompanionL10n.string(
                    "settings.portable.import.conflict",
                    fallback: "The file changes data that already exists here. Nothing is imported; the existing data is kept.")
            } catch {
                failure = CompanionL10n.string(
                    "settings.portable.import.failed",
                    fallback: "The Workspace file could not be imported.")
            }
            busy = false
        }
    }

    private func destinationLabel(
        _ destination: MobilePortableWorkspaceTransfer.Destination
    ) -> String {
        switch destination {
        case .new:
            return CompanionL10n.string("settings.portable.new", fallback: "New")
        case .identical:
            return CompanionL10n.string("settings.portable.identical", fallback: "Unchanged")
        case .conflict:
            return CompanionL10n.string("settings.portable.conflict", fallback: "Conflict")
        }
    }
}

struct MobilePortableWorkspaceDocument: FileDocument {
    static var readableContentTypes: [UTType] { [.json] }

    var data: Data

    init(data: Data) {
        self.data = data
    }

    init(configuration: ReadConfiguration) throws {
        data = configuration.file.regularFileContents ?? Data()
    }

    func fileWrapper(configuration: WriteConfiguration) throws -> FileWrapper {
        FileWrapper(regularFileWithContents: data)
    }
}
