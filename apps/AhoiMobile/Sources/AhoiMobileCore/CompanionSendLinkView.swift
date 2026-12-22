import SwiftUI
import AhoiCloudKitSpike

public struct CompanionSendLinkView: View {
    @ObservedObject private var model: CompanionAppModel
    @Environment(\.dismiss) private var dismiss
    @State private var url: String
    @State private var targetDeviceID: DeviceID?
    @State private var targetWorkspaceID: WorkspaceID?
    @State private var isSending = false
    @State private var sentLinks: [SentLink] = []

    private enum SendMode: Hashable {
        case link
        case download
    }

    @State private var sendMode: SendMode = .link

    private struct SentLink: Identifiable {
        let id: UUID
        let url: String
        let macName: String
        let mode: SendMode
    }

    /// `initialURL` is the page the sheet was opened from, if any.
    public init(model: CompanionAppModel, initialURL: URL? = nil) {
        self.model = model
        _url = State(initialValue: initialURL?.absoluteString ?? "")
    }

    public var body: some View {
        NavigationStack {
            Form {
                Section {
#if os(iOS)
                    TextField("https://example.com", text: $url)
                        .keyboardType(.URL)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
#else
                    TextField("https://example.com", text: $url)
#endif
                } header: {
                    Text(CompanionL10n.string(
                        "send_link.url",
                        fallback: "Link"
                    ))
                }

                Section {
                    if supportsDownload || sendMode == .download {
                        Picker(CompanionL10n.string("send_link.mode", fallback: "Action"), selection: $sendMode) {
                            Text(CompanionL10n.string("send_link.mode.link", fallback: "Send link")).tag(SendMode.link)
                            Text(CompanionL10n.string("send_link.mode.download", fallback: "Request Mac download"))
                                .tag(SendMode.download).disabled(!supportsDownload)
                        }
                        .accessibilityIdentifier("browser.send.mode")
                        if !supportsDownload {
                            Text(CompanionL10n.string("remote.download.unavailable", fallback: "This Mac does not support download requests."))
                                .foregroundStyle(.secondary)
                        }
                    }
                    Picker(
                        CompanionL10n.string(
                            "send_link.device",
                            fallback: "Mac"
                        ),
                        selection: $targetDeviceID
                    ) {
                        Text(CompanionL10n.string(
                            "send_link.select_device",
                            fallback: "Choose a Mac"
                        )).tag(DeviceID?.none)
                        ForEach(targetDevices) { device in
                            Text(device.name).tag(Optional(device.id))
                        }
                    }
                    .accessibilityIdentifier("browser.send.device")
                    if sendMode == .link {
                        Picker(
                            CompanionL10n.string(
                                "send_link.workspace",
                                fallback: "Workspace"
                            ),
                            selection: $targetWorkspaceID
                        ) {
                            Text(CompanionL10n.string(
                                "send_link.workspace.none",
                                fallback: "No specific workspace"
                            )).tag(WorkspaceID?.none)
                            ForEach(model.snapshot.visibleWorkspaces) { workspace in
                                Text(workspace.name).tag(Optional(workspace.id))
                            }
                        }
                    }
                } footer: {
                    Text(CompanionL10n.string(
                        "send_link.footer",
                        fallback: "Only HTTP and HTTPS links are accepted. The selected Mac must have approved this device."
                    ))
                }

                if let status = model.remoteCommandStatus {
                    Section {
                        Text(status)
                            .foregroundStyle(.secondary)
                    }
                }

                if !shelfItems.isEmpty {
                    Section {
                        MobileLinkShelf(items: shelfItems)
                    } header: {
                        Text(CompanionL10n.string(
                            "send_link.shelf.title",
                            fallback: "Link shelf"
                        ))
                    }
                }
            }
            .navigationTitle(CompanionL10n.string(
                "send_link.title",
                fallback: "Send link"
            ))
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(CompanionL10n.string(
                        "action.cancel",
                        fallback: "Cancel"
                    )) {
                        dismiss()
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string(
                        "action.send",
                        fallback: "Send"
                    )) {
                        send()
                    }
                    .disabled(!canSend || isSending)
                }
            }
            .onAppear {
                targetDeviceID = targetDeviceID ?? targetDevices.first?.id
            }
        }
    }

    private var targetDevices: [Device] {
        model.snapshot.devices.filter {
            $0.kind == .mac && !$0.isDeleted && !$0.isRevoked
        }.sorted {
            $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending
        }
    }

    private var supportsDownload: Bool {
        guard let targetDeviceID else { return false }
        return MobileLinkShelfPolicy.supportsDownload(targetDeviceID, capabilities: model.snapshot.deviceCapabilities)
    }

    private var canSend: Bool {
        targetDevices.contains { $0.id == targetDeviceID } && (sendMode == .link || supportsDownload)
            && MobileLinkShelfPolicy.acceptedURL(url) != nil
    }

    private var shelfItems: [MobileLinkShelfItem] {
        sentLinks.compactMap { link in
            let status = model.recentRemoteCommands.first { $0.id == link.id }
            return MobileLinkShelfItem(
                id: link.id,
                urlString: link.url,
                macName: link.macName,
                kind: link.mode == .download ? .download : .link,
                state: shelfState(for: status, mode: link.mode)
            )
        }
    }

    private func shelfState(
        for status: CompanionRemoteCommandStatusItem?,
        mode: SendMode
    ) -> MobileLinkShelfItem.State {
        switch status?.status {
        case .delivered:
            mode == .download ? .awaitingMacConfirmation : .delivered
        case .executed:
            mode == .download ? .downloadStarted : .opened
        case .failed:
            .rejected
        case .queued, .none:
            .queued
        }
    }

    private func send() {
        guard let targetDeviceID,
              let safeURL = MobileLinkShelfPolicy.acceptedURL(url),
              let target = targetDevices.first(where: { $0.id == targetDeviceID }) else {
            return
        }
        isSending = true
        Task { [sendMode, targetWorkspaceID] in
            let state: CompanionRemoteCommandStatusItem?
            switch sendMode {
            case .link:
                state = await model.sendLink(
                    safeURL.absoluteString,
                    to: targetDeviceID,
                    workspaceID: targetWorkspaceID
                )
            case .download:
                state = await model.requestDownload(
                    safeURL.absoluteString,
                    to: targetDeviceID
                )
            }
            if let state {
                sentLinks.removeAll { $0.id == state.id }
                sentLinks.append(.init(
                    id: state.id,
                    url: safeURL.absoluteString,
                    macName: target.name,
                    mode: sendMode
                ))
            }
            isSending = false
        }
    }
}
