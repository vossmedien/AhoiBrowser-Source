import SwiftUI

/// The share sheet's content (design: docs/design/ios-2026-11-18-systemintegration).
struct ShareSheetView: View {
    @ObservedObject var model: ShareSheetModel

    var body: some View {
        NavigationStack {
            content
                .padding(.horizontal, 20)
                .padding(.bottom, 24)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
                .background(Color(.systemGroupedBackground))
                .navigationTitle("Ahoi")
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    if showsCancel {
                        ToolbarItem(placement: .cancellationAction) {
                            Button("Cancel") { model.cancel() }
                                .accessibilityIdentifier("share.cancel")
                        }
                    }
                }
        }
        .onChange(of: model.phase) { _, phase in
            if case let .done(host) = phase {
                AccessibilityNotification.Announcement(
                    String(localized: "Handed over to Ahoi. Open Ahoi to see \(host) as a new tab.")
                ).post()
            }
        }
    }

    private var showsCancel: Bool {
        switch model.phase {
        case .done: false
        default: true
        }
    }

    @ViewBuilder
    private var content: some View {
        switch model.phase {
        case .loading:
            ProgressView("Loading link…")
                .padding(.top, 48)
        case let .ready(url, title):
            ready(url: url, title: title)
        case .noWebLink:
            message("Ahoi can only take over web links (http and https).", systemImage: "link.badge.plus")
        case .failed(.full):
            message("Ahoi has too many links waiting. Open Ahoi first.", systemImage: "tray.full")
        case .failed(.unavailable):
            message("The link could not be handed over.", systemImage: "exclamationmark.triangle")
        case let .done(host):
            done(host: host)
        }
    }

    private func ready(url: URL, title: String?) -> some View {
        let host = url.host() ?? url.absoluteString
        return VStack(alignment: .leading, spacing: 18) {
            HStack(spacing: 14) {
                Image(systemName: "globe")
                    .font(.title2)
                    .foregroundStyle(.tint)
                    .frame(width: 44, height: 44)
                    .background(.tint.opacity(0.14), in: RoundedRectangle(cornerRadius: 12))
                    .accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 2) {
                    Text(title ?? host)
                        .font(.headline)
                        .lineLimit(2)
                    Text(host)
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 0)
            }
            .padding(16)
            .background(Color(.secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: 20))
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(Text("Shared page: \(title ?? host), \(host)"))
            .accessibilityIdentifier("share.page")

            VStack(spacing: 0) {
                row(label: "Opens as", value: Text("New Tab"))
                Divider().padding(.leading, 16)
                row(label: "Workspace", value: workspaceValue)
            }
            .background(Color(.secondarySystemGroupedBackground), in: RoundedRectangle(cornerRadius: 20))

            Text("The tab appears as soon as you open Ahoi. Private tabs stay untouched.")
                .font(.subheadline)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            Spacer(minLength: 12)

            Button {
                model.handOver()
            } label: {
                Text("Hand Over to Ahoi")
                    .font(.headline)
                    .frame(maxWidth: .infinity, minHeight: 52)
            }
            .buttonStyle(.borderedProminent)
            .buttonBorderShape(.roundedRectangle(radius: 16))
            .accessibilityIdentifier("share.handover")
        }
        .padding(.top, 8)
    }

    private var workspaceValue: Text {
        if let name = model.workspaceName {
            Text("\(name) (last active)")
        } else {
            Text("Last active")
        }
    }

    private func row(label: LocalizedStringKey, value: Text) -> some View {
        HStack {
            Text(label).foregroundStyle(.secondary)
            Spacer()
            value.fontWeight(.medium).multilineTextAlignment(.trailing)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 14)
        .accessibilityElement(children: .combine)
    }

    private func done(host: String) -> some View {
        VStack(spacing: 18) {
            Image(systemName: "checkmark")
                .font(.system(size: 30, weight: .semibold))
                .foregroundStyle(.tint)
                .frame(width: 72, height: 72)
                .background(.tint.opacity(0.14), in: Circle())
                .accessibilityHidden(true)
                .padding(.top, 40)
            Text("Handed Over to Ahoi")
                .font(.title2.weight(.semibold))
                .multilineTextAlignment(.center)
                .accessibilityAddTraits(.isHeader)
                .accessibilityIdentifier("share.done.title")
            Text("Open Ahoi to see \(host) as a new tab.")
                .font(.body)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
            Spacer(minLength: 12)
            Button {
                model.finish()
            } label: {
                Text("Done")
                    .font(.headline)
                    .frame(maxWidth: .infinity, minHeight: 52)
            }
            .buttonStyle(.bordered)
            .buttonBorderShape(.roundedRectangle(radius: 16))
            .accessibilityIdentifier("share.done")
        }
    }

    private func message(_ text: LocalizedStringKey, systemImage: String) -> some View {
        VStack(spacing: 18) {
            Image(systemName: systemImage)
                .font(.system(size: 30))
                .foregroundStyle(.secondary)
                .accessibilityHidden(true)
                .padding(.top, 40)
            Text(text)
                .font(.body)
                .multilineTextAlignment(.center)
                .accessibilityIdentifier("share.message")
            Spacer(minLength: 12)
            Button {
                model.cancel()
            } label: {
                Text("Close")
                    .font(.headline)
                    .frame(maxWidth: .infinity, minHeight: 52)
            }
            .buttonStyle(.bordered)
            .buttonBorderShape(.roundedRectangle(radius: 16))
            .accessibilityIdentifier("share.close")
        }
    }
}
