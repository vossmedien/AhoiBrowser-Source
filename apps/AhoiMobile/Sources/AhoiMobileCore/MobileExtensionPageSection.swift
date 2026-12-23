import SwiftUI
import WebKit

/// The page menu's "Extensions" rows: run the action, decide about this site.
struct MobileExtensionPageSection: View {
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var center: MobileExtensionCenter
    let onRunAction: @MainActor (UUID, Bool) -> Void

    private var isPrivate: Bool { browser.selectedTab?.mode == .privateBrowsing }

    var body: some View {
        if let tab = browser.selectedTab, !browser.isSeparatedWorkspace(tab.workspaceID) {
            let running = center.running(isPrivate: isPrivate)
            if !running.isEmpty {
                Section(CompanionL10n.string("extensions.title", fallback: "Extensions")) {
                    ForEach(running) { row($0) }
                }
            }
        }
    }

    private func row(_ record: MobileExtensionRecord) -> some View {
        let url = browser.selectedPage?.url
        let site = MobileExtensionRecord.site(for: url)
        let wantsSite = url.map { center.wantsAccess(record.id, to: $0) } ?? false
        let decision = site.map { center.decision(for: record.id, site: $0, isPrivate: isPrivate) } ?? .undecided
        let manifest = center.manifest(for: record.id)
        return HStack {
            Button {
                onRunAction(record.id, isPrivate)
            } label: {
                Label {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(record.name)
                        if let caption = caption(
                            site: wantsSite ? site : nil, decision: decision, manifest: manifest) {
                            Text(caption).font(.caption).foregroundStyle(.secondary)
                        }
                    }
                } icon: {
                    MobileExtensionIcon(center: center, extensionID: record.id)
                }
                .menuRowHitArea()
            }
            .buttonStyle(.borderless)
            .disabled(manifest?.hasActionPopup != true)
            .accessibilityIdentifier("browser.actions.extension.\(record.name)")
            if let site, wantsSite {
                Menu {
                    Button(CompanionL10n.string("extensions.prompt.allow", fallback: "Allow on This Site"),
                           systemImage: "checkmark") { decide(.allowed, record.id, site) }
                    Button(CompanionL10n.string("extensions.prompt.deny", fallback: "Don't Allow"),
                           systemImage: "nosign") { decide(.denied, record.id, site) }
                } label: {
                    Image(systemName: "ellipsis.circle").frame(minWidth: 44, minHeight: 44)
                }
                .buttonStyle(.borderless)
                .accessibilityLabel(CompanionL10n.format(
                    "extensions.site.menu", fallback: "Access of “%@” to %@", record.name, site))
                .accessibilityIdentifier("browser.actions.extension-site.\(record.name)")
            }
        }
    }

    private func caption(
        site: String?,
        decision: MobileExtensionSiteDecision,
        manifest: MobileExtensionManifest?
    ) -> String? {
        if let site {
            switch decision {
            case .allowed:
                return CompanionL10n.format("extensions.site.allowed_on", fallback: "Allowed on %@", site)
            case .denied:
                return CompanionL10n.format("extensions.site.denied_on", fallback: "Not allowed on %@", site)
            case .undecided:
                return CompanionL10n.format("extensions.site.undecided_on", fallback: "No access to %@ yet", site)
            }
        }
        if manifest?.hasAction == true, manifest?.hasActionPopup != true {
            return CompanionL10n.string(
                "extensions.action.unsupported", fallback: "Actions without a popup aren't supported")
        }
        return nil
    }

    private func decide(_ decision: MobileExtensionSiteDecision, _ id: UUID, _ site: String) {
        try? center.setDecision(decision, for: id, site: site, isPrivate: isPrivate)
    }
}

/// Asks the per-site question for the page on screen and reloads that page
/// when what runs on it changed.
struct MobileExtensionPromptModifier: ViewModifier {
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var center: MobileExtensionCenter
    let isObscured: Bool
    @Environment(\.scenePhase) private var scenePhase

    private struct Context: Equatable {
        var url: URL?
        var isPrivate: Bool
        var revision: Int
    }

    private var context: Context {
        var url: URL?
        if let tab = browser.selectedTab, !browser.isSeparatedWorkspace(tab.workspaceID),
           let page = browser.pages[tab.id], !page.isLoading {
            url = page.url
        }
        return Context(url: url, isPrivate: browser.selectedTab?.mode == .privateBrowsing,
                       revision: center.revision)
    }

    func body(content: Content) -> some View {
        content
            .task(id: context) {
                center.updatePrompt(url: context.url, isPrivate: context.isPrivate)
            }
            .onChange(of: center.reloadRequest) { _, _ in
                if MobileExtensionRecord.site(for: browser.selectedPage?.url) != nil { browser.reload() }
            }
            .onChange(of: browser.selectedTabID) { _, _ in center.popup.close() }
            .onChange(of: scenePhase) { _, phase in if phase == .background { center.popup.close() } }
            .alert(
                title,
                isPresented: Binding(
                    get: { center.sitePrompt != nil && !isObscured },
                    // Only a button answers; a covering sheet must not.
                    set: { _ in }
                ),
                presenting: center.sitePrompt
            ) { prompt in
                Button(CompanionL10n.string("extensions.prompt.allow", fallback: "Allow on This Site")) {
                    center.answer(prompt, .allowed)
                }
                .accessibilityIdentifier("extensions.prompt.allow")
                Button(CompanionL10n.string("extensions.prompt.deny", fallback: "Don't Allow")) {
                    center.answer(prompt, .denied)
                }
                .accessibilityIdentifier("extensions.prompt.deny")
                Button(CompanionL10n.string("extensions.prompt.later", fallback: "Not Now"), role: .cancel) {
                    center.answer(prompt, .undecided)
                }
                .accessibilityIdentifier("extensions.prompt.later")
            } message: { prompt in
                Text(prompt.isPrivate
                    ? CompanionL10n.string(
                        "extensions.prompt.message_private",
                        fallback: "It can read and change what you see there, including what you type. This choice lasts for this private session.")
                    : CompanionL10n.string(
                        "extensions.prompt.message",
                        fallback: "It can read and change what you see there, including what you type."))
            }
    }

    private var title: String {
        guard let prompt = center.sitePrompt else { return "" }
        return CompanionL10n.format(
            "extensions.prompt.title", fallback: "Allow “%@” on %@?", prompt.name, prompt.site)
    }
}
