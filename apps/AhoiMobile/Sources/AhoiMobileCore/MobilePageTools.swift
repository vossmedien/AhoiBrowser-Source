import SwiftUI
import WebKit

struct MobilePageTools: View {
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var model: CompanionAppModel
    let hasSendTarget: Bool
    @State private var showCapture = false
    @State private var showReading = false
    @State private var preview: MobileContinueReadingPreview?
    @State private var preparing = false
    @State private var unavailable = false
    @Environment(\.scenePhase) private var phase

    private var page: WebPage? {
        guard let tab = browser.selectedTab, tab.mode == .normal,
              !browser.isSeparatedWorkspace(tab.workspaceID),
              let page = browser.selectedPage, !page.isLoading,
              MobilePageLink.safeURL(page.url) != nil else { return nil }
        return page
    }

    var body: some View {
        Section {
            Button { showCapture = true } label: {
                Label(CompanionL10n.string("browser.tools.capture", fallback: "Offline Pages & Screenshots"),
                      systemImage: "doc.viewfinder")
            }
            .accessibilityIdentifier("browser.tools.capture")
            .sheet(isPresented: $showCapture) { MobilePageCaptureView(page: page) }
            if let page {
                NavigationLink {
                    MobilePageInspectorView(page: page)
                } label: {
                    Label(CompanionL10n.string("browser.tools.inspect", fallback: "Compare & Hide Elements"),
                          systemImage: "rectangle.dashed")
                }
                .badge(changeCount(page))
                .accessibilityIdentifier("browser.tools.inspect")
                if hasSendTarget || !MobileContinueReadingRecipient.available(
                    from: model.snapshot.devices, excluding: model.repository.localDeviceID
                ).isEmpty {
                    Button { prepare(page) } label: {
                        Label(CompanionL10n.string("browser.tools.read", fallback: "Continue on Another Device"),
                              systemImage: MobileContinueReading.menuSystemImage)
                    }
                    .disabled(preparing)
                    .accessibilityIdentifier("browser.tools.read")
                    .sheet(isPresented: $showReading, onDismiss: { preview = nil }) {
                        if let preview { MobileContinueReadingSendView(model: model, preview: preview) }
                    }
                    .alert(CompanionL10n.string("browser.tools.none", fallback: "No shareable passage found."),
                           isPresented: $unavailable) {
                        Button(CompanionL10n.string("action.done", fallback: "Done")) {}
                    }
                }
            }
        }
        .onChange(of: browser.selectedTabID) { _, _ in
            showReading = false
            showCapture = false
            preview = nil
        }
    }

    private func changeCount(_ page: WebPage) -> Int {
        let inspector = MobilePageInspector.shared
        let origin = MobilePageInspector.canonicalOrigin(page.url?.absoluteString)
        return inspector.baselines(for: origin).filter { inspector.changedBaselines.contains($0.id) }.count
    }

    private func prepare(_ source: WebPage) {
        guard !preparing, phase == .active else { return }
        let url = source.url
        preparing = true
        Task {
            defer { preparing = false }
            let draft = await MobileContinueReading.preview(from: source, isPrivate: false)
            guard phase == .active, page === source, source.url == url else { return }
            guard let draft else { unavailable = true; return }
            preview = draft
            showReading = true
        }
    }
}
