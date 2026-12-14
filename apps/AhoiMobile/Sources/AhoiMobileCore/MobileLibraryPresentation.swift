import SwiftUI
import AhoiCloudKitSpike

/// Library-only rendering of the existing SITEGROUPS projection. The selected
/// normal Workspace bounds the input, so private and separated data cannot
/// appear as a fallback in the shared library.
struct MobileLibrarySiteGroupsSection: View {
    @ObservedObject private var store = MobileSiteGroupStore.shared
    @ObservedObject var model: CompanionAppModel
    @ObservedObject var browser: MobileBrowserController
    let accentTint: Color
    @State private var prompt: MobileSiteGroupPrompt?
    @State private var settingsPresented = false

    var body: some View {
        let groups = store.project(scopedTabs).groups
        if !groups.isEmpty {
            Section(CompanionL10n.string("library.website_groups", fallback: "Website Groups")) {
                ForEach(groups) { group in
                    MobileSiteGroupHeaderRow(
                        store: store,
                        prompt: $prompt,
                        settingsPresented: $settingsPresented,
                        group: group,
                        spaceName: nil
                    ) {
                        Task { await store.closeAll(group, in: browser, model: model) }
                    }
                }
            }
            .tint(accentTint)
            .siteGroupPrompts(
                store,
                prompt: $prompt,
                settingsPresented: $settingsPresented,
                workspaces: model.snapshot.visibleWorkspaces
            )
        }
    }

    private var scopedTabs: [MobileTabRecord] {
        guard let tab = browser.selectedTab,
              tab.mode == .normal,
              let workspaceID = tab.workspaceID,
              !browser.isSeparatedWorkspace(workspaceID) else { return [] }
        return browser.normalTabs.filter { $0.workspaceID == workspaceID }
    }
}

struct LibraryDoneToolbar: ViewModifier {
    let onDone: (() -> Void)?

    func body(content: Content) -> some View {
        if let onDone {
            content.toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("action.done", fallback: "Done"), action: onDone)
                        .accessibilityIdentifier("browser.library.done")
                }
            }
        } else {
            content
        }
    }
}

struct WorkspaceMergeRequest: Identifiable, Equatable {
    let source: Workspace
    let target: Workspace
    var id: String { "\(source.id.rawValue).\(target.id.rawValue)" }
}

/// The one-step undo offered right after a Workspace merge (ADR 0012).
struct WorkspaceMergeUndoBanner: View {
    let message: String
    let undo: () -> Void
    let dismiss: () -> Void

    var body: some View {
        HStack(spacing: 12) {
            Text(message)
                .font(.callout)
                .frame(maxWidth: .infinity, alignment: .leading)
            Button(L("action.undo", "Undo"), action: undo)
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier("browser.library.workspace.merge.undo")
            Button(action: dismiss) {
                Image(systemName: "xmark")
            }
            .accessibilityLabel(L("action.close", "Close"))
            .accessibilityIdentifier("browser.library.workspace.merge.undo.dismiss")
        }
        .padding(12)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14))
        .padding(.horizontal, 16)
        .padding(.bottom, 8)
    }
}
