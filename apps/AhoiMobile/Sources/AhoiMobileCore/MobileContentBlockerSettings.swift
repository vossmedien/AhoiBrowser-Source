import SwiftUI

/// Keep preparation and unavailable builds distinct from active protection.
struct MobileContentBlockerSettingsSection: View {
    @ObservedObject var blocker: MobileContentBlocker

    var body: some View {
        if blocker.status == .active {
            NavigationLink {
                MobileContentBlockerExceptionsView(blocker: blocker)
            } label: {
                LabeledContent { Text(summary) } label: { title }
            }
            .accessibilityIdentifier("settings.content-blocker")
        } else {
            LabeledContent {
                Text(blocker.status == .preparing
                     ? CompanionL10n.string("blocker.preparing", fallback: "Preparing…")
                     : CompanionL10n.string("blocker.unavailable", fallback: "Unavailable"))
            } label: { title }
            .accessibilityIdentifier("settings.content-blocker.status")
        }
    }

    private var title: some View {
        Label(CompanionL10n.string("settings.content_blocker.title", fallback: "Content Blocker"), systemImage: "shield")
    }

    private var summary: String {
        let count = blocker.normalExceptionHosts.count
        switch count {
        case 0:
            return CompanionL10n.string("settings.content_blocker.on", fallback: "On")
        case 1:
            return CompanionL10n.string(
                "settings.content_blocker.exceptions.one", fallback: "On · 1 exception"
            )
        default:
            return CompanionL10n.format(
                "settings.content_blocker.exceptions", fallback: "On · %d exceptions", count
            )
        }
    }
}

private struct MobileContentBlockerExceptionsView: View {
    @ObservedObject var blocker: MobileContentBlocker

    var body: some View {
        let hosts = blocker.normalExceptionHosts
        List {
            Section {
                if hosts.isEmpty {
                    Text(CompanionL10n.string(
                        "settings.content_blocker.empty",
                        fallback: "No exceptions. You can allow a website in the page menu."
                    ))
                    .foregroundStyle(.secondary)
                }
                ForEach(hosts, id: \.self) { Text(verbatim: $0) }
                    .onDelete { offsets in
                        for index in offsets {
                            _ = blocker.setBlocking(true, for: hosts[index], mode: .normal)
                        }
                    }
            } header: {
                Text(CompanionL10n.string("settings.content_blocker.list", fallback: "Allowed Websites"))
            } footer: {
                Text(CompanionL10n.string(
                    "settings.content_blocker.footer",
                    fallback: "The blocker works again on a removed website the next time it loads. Exceptions in private tabs are not listed or saved."
                ))
            }
        }
        .scrollContentBackground(.hidden).background(MobileBrowserChromeTheme.mist)
        .accessibilityIdentifier("settings.content-blocker.exceptions")
        .navigationTitle(CompanionL10n.string("settings.content_blocker.title", fallback: "Content Blocker"))
        .navigationBarTitleDisplayMode(.inline)
        .toolbar { if !hosts.isEmpty { EditButton() } }
    }
}
