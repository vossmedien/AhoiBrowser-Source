import SwiftUI
import UniformTypeIdentifiers

/// Settings > Extensions: install from Files, then manage each one.
struct MobileExtensionSettingsView: View {
    @ObservedObject var center: MobileExtensionCenter
    @State private var importerPresented = false
    @State private var candidate: MobileExtensionCandidate?
    @State private var checking = false
    @State private var failure: String?

    var body: some View {
        Form {
            Section {
                if center.records.isEmpty {
                    Text(CompanionL10n.string("extensions.empty", fallback: "No extensions installed."))
                        .foregroundStyle(.secondary)
                        .accessibilityIdentifier("extensions.empty")
                }
                ForEach(center.records) { record in
                    NavigationLink {
                        MobileExtensionDetailView(center: center, extensionID: record.id)
                    } label: {
                        row(record)
                    }
                    .accessibilityIdentifier("extensions.row.\(record.name)")
                }
            }
            Section {
                Button {
                    importerPresented = true
                } label: {
                    Label(
                        CompanionL10n.string("extensions.install_from_files", fallback: "Install from Files…"),
                        systemImage: "plus"
                    )
                }
                .disabled(checking || center.isReadOnly)
                .accessibilityIdentifier("extensions.install")
                if checking { ProgressView() }
            } footer: {
                Text(CompanionL10n.string(
                    "extensions.footer",
                    fallback: "Web extensions (Manifest V3) as a .zip file or unpacked folder. There is no store, and extensions are not synced. They never run in Workspaces with their own website sessions."
                ))
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .navigationTitle(CompanionL10n.string("extensions.title", fallback: "Extensions"))
        .navigationBarTitleDisplayMode(.inline)
        .task { await center.prepare() }
        .fileImporter(
            isPresented: $importerPresented,
            allowedContentTypes: [.zip, .folder]
        ) { result in
            switch result {
            case .success(let url): inspect(url)
            case .failure(let error): failure = error.localizedDescription
            }
        }
        .sheet(item: $candidate) { candidate in
            MobileExtensionReviewView(candidate: candidate) { confirmed in
                self.candidate = nil
                guard confirmed else { center.discard(candidate); return }
                Task {
                    do { try await center.install(candidate) }
                    catch { failure = MobileExtensionMessages.describe(error) }
                }
            }
            .interactiveDismissDisabled()
        }
        .alert(
            CompanionL10n.string("extensions.error.title", fallback: "Extension Not Installed"),
            isPresented: Binding(get: { failure != nil }, set: { if !$0 { failure = nil } })
        ) {
            Button(CompanionL10n.string("action.ok", fallback: "OK"), role: .cancel) {}
        } message: {
            Text(failure ?? "")
        }
    }

    private func row(_ record: MobileExtensionRecord) -> some View {
        Label {
            VStack(alignment: .leading, spacing: 2) {
                Text(record.name)
                Text(status(record))
                    .font(.caption)
                    .foregroundStyle(center.loadFailures[record.id] == nil ? Color.secondary : Color.orange)
            }
        } icon: {
            MobileExtensionIcon(center: center, extensionID: record.id)
        }
    }

    private func status(_ record: MobileExtensionRecord) -> String {
        if center.loadFailures[record.id] != nil {
            return CompanionL10n.string("extensions.status.failed", fallback: "Could not start")
        }
        return record.isEnabled
            ? CompanionL10n.string("extensions.status.on", fallback: "On")
            : CompanionL10n.string("extensions.status.off", fallback: "Off")
    }

    private func inspect(_ url: URL) {
        checking = true
        Task {
            defer { checking = false }
            do { candidate = try await center.inspect(url) }
            catch { failure = MobileExtensionMessages.describe(error) }
        }
    }
}

struct MobileExtensionIcon: View {
    let center: MobileExtensionCenter
    let extensionID: UUID

    var body: some View {
        if let icon = center.icon(for: extensionID) {
            Image(uiImage: icon).resizable().scaledToFit().frame(width: 24, height: 24)
        } else {
            Image(systemName: "puzzlepiece.extension")
        }
    }
}

/// What the extension may do and what it won't get, before it is installed.
private struct MobileExtensionReviewView: View {
    let candidate: MobileExtensionCandidate
    let finish: (Bool) -> Void

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent(candidate.name, value: candidate.version)
                    if !candidate.summary.isEmpty {
                        Text(candidate.summary).foregroundStyle(.secondary)
                    }
                }
                MobileExtensionAccessSections(manifest: candidate.manifest, warnings: candidate.warnings)
            }
            .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
            .accessibilityIdentifier("extensions.review")
            .navigationTitle(CompanionL10n.string("extensions.review.title", fallback: "Install?"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(CompanionL10n.string("action.cancel", fallback: "Cancel")) { finish(false) }
                        .accessibilityIdentifier("extensions.review.cancel")
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("extensions.review.install", fallback: "Install")) { finish(true) }
                        .accessibilityIdentifier("extensions.review.install")
                }
            }
        }
        .tint(MobileBrowserChromeTheme.lagoon)
    }
}

private struct MobileExtensionAccessSections: View {
    let manifest: MobileExtensionManifest
    var warnings: [String] = []

    var body: some View {
        Section {
            ForEach(manifest.permissions, id: \.self) { permission in
                Label(MobileExtensionMessages.permission(permission), systemImage: "checkmark.shield")
            }
            if !manifest.siteAccess.isEmpty {
                Label {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(CompanionL10n.string(
                            "extensions.access.sites",
                            fallback: "Read and change websites, after you allow each one"))
                        Text(MobileExtensionMessages.sites(manifest.siteAccess))
                            .font(.caption).foregroundStyle(.secondary)
                    }
                } icon: { Image(systemName: "globe") }
            }
            if manifest.permissions.isEmpty && manifest.siteAccess.isEmpty {
                Text(CompanionL10n.string("extensions.access.none", fallback: "Nothing"))
            }
        } header: {
            Text(CompanionL10n.string("extensions.access.header", fallback: "It can"))
        }
        if !unavailable.isEmpty {
            Section {
                Label(unavailable.joined(separator: ", "), systemImage: "exclamationmark.triangle")
                    .accessibilityIdentifier("extensions.access.unsupported")
            } header: {
                Text(CompanionL10n.string("extensions.unsupported.header", fallback: "Not available in Ahoi"))
            } footer: {
                Text(CompanionL10n.string(
                    "extensions.unsupported.footer",
                    fallback: "Parts of the extension that rely on these won't work. Extensions also can't see or control your tabs."
                ))
            }
        }
        if manifest.runsWorkerAsPage || !warnings.isEmpty {
            Section(CompanionL10n.string("extensions.notes.header", fallback: "Notes")) {
                if manifest.runsWorkerAsPage {
                    Text(CompanionL10n.string(
                        "extensions.notes.worker",
                        fallback: "Its background service worker runs as a background page. Worker-only functions may not work."))
                    .accessibilityIdentifier("extensions.notes.worker")
                }
                ForEach(warnings, id: \.self) { Text($0).font(.caption) }
            }
        }
    }

    private var unavailable: [String] {
        manifest.unsupportedPermissions + manifest.unsupportedFeatures
    }
}

struct MobileExtensionDetailView: View {
    @ObservedObject var center: MobileExtensionCenter
    let extensionID: UUID
    @State private var confirmRemoval = false
    @State private var failure: String?
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        Form {
            if let record = center.records.first(where: { $0.id == extensionID }) {
                content(record)
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .navigationTitle(center.records.first { $0.id == extensionID }?.name ?? "")
        .navigationBarTitleDisplayMode(.inline)
        .alert(
            CompanionL10n.string("extensions.error.change", fallback: "Extension Not Changed"),
            isPresented: Binding(get: { failure != nil }, set: { if !$0 { failure = nil } })
        ) {
            Button(CompanionL10n.string("action.ok", fallback: "OK"), role: .cancel) {}
        } message: {
            Text(failure ?? "")
        }
    }

    @ViewBuilder
    private func content(_ record: MobileExtensionRecord) -> some View {
        Section {
            Toggle(CompanionL10n.string("extensions.enabled", fallback: "Enabled"), isOn: Binding(
                get: { record.isEnabled },
                set: { value in perform { try await center.setEnabled(value, for: extensionID) } }
            ))
            .accessibilityIdentifier("extensions.detail.enabled")
            Toggle(
                CompanionL10n.string("extensions.private", fallback: "Allow in Private Browsing"),
                isOn: Binding(
                    get: { record.allowsPrivate },
                    set: { value in perform { try await center.setAllowsPrivate(value, for: extensionID) } }
                ))
            .accessibilityIdentifier("extensions.detail.private")
        } footer: {
            VStack(alignment: .leading, spacing: 4) {
                if !record.summary.isEmpty { Text(record.summary) }
                Text(CompanionL10n.format("extensions.version", fallback: "Version %@", record.version))
                if let problem = center.loadFailures[extensionID] {
                    Text(problem).foregroundStyle(.orange)
                }
            }
        }
        if let manifest = center.manifest(for: extensionID) {
            MobileExtensionAccessSections(manifest: manifest)
        }
        siteSection(record)
        Section {
            Button(CompanionL10n.string("extensions.remove", fallback: "Remove Extension"), role: .destructive) {
                confirmRemoval = true
            }
            .accessibilityIdentifier("extensions.detail.remove")
            .confirmationDialog(
                CompanionL10n.format("extensions.remove.title", fallback: "Remove “%@”?", record.name),
                isPresented: $confirmRemoval, titleVisibility: .visible
            ) {
                Button(CompanionL10n.string("extensions.remove", fallback: "Remove Extension"), role: .destructive) {
                    perform {
                        try await center.remove(extensionID)
                        dismiss()
                    }
                }
            } message: {
                Text(CompanionL10n.string(
                    "extensions.remove.message",
                    fallback: "Its files, permissions and stored data are deleted from this device."))
            }
        }
    }

    @ViewBuilder
    private func siteSection(_ record: MobileExtensionRecord) -> some View {
        let sites = record.allowedSites.union(record.deniedSites).sorted()
        if !sites.isEmpty {
            Section {
                ForEach(sites, id: \.self) { site in
                    LabeledContent(
                        site,
                        value: record.allowedSites.contains(site)
                            ? CompanionL10n.string("extensions.site.allowed", fallback: "Allowed")
                            : CompanionL10n.string("extensions.site.denied", fallback: "Not allowed")
                    )
                    .swipeActions {
                        Button(CompanionL10n.string("extensions.site.forget", fallback: "Ask Again")) {
                            perform {
                                try center.setDecision(
                                    .undecided, for: extensionID, site: site, isPrivate: false)
                            }
                        }
                    }
                    .accessibilityIdentifier("extensions.detail.site.\(site)")
                }
            } header: {
                Text(CompanionL10n.string("extensions.sites.header", fallback: "Websites"))
            } footer: {
                Text(CompanionL10n.string("extensions.sites.footer", fallback: "Swipe to be asked again."))
            }
        }
    }

    private func perform(_ work: @escaping @MainActor () async throws -> Void) {
        Task {
            do { try await work() }
            catch { failure = MobileExtensionMessages.describe(error) }
        }
    }
}
