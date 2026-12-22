import SwiftUI

/// Who the page menu speaks about (board V06): the site, its connection and,
/// in a private tab, the word "Private".
struct MobilePageMenuHeader: View {
    let tab: MobileTabRecord?
    let title: String
    let url: URL
    let hasOnlySecureContent: Bool

    var body: some View {
        HStack(spacing: 12) {
            Group {
                if tab?.mode == .privateBrowsing {
                    Image(systemName: "hand.raised.fill")
                        .foregroundStyle(MobileBrowserChromeTheme.privateAccent)
                } else {
                    MobileSiteIconView(
                        pageURL: url.absoluteString,
                        localData: tab?.faviconData,
                        size: 32,
                        cornerRadius: 8
                    )
                }
            }
            .frame(width: 32, height: 32)
            .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(title.isEmpty ? host : title)
                    .font(.headline)
                    .lineLimit(1)
                if !title.isEmpty {
                    Text(host)
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                // Not a Label: a list row would move its icon to the row's
                // icon column.
                HStack(spacing: 4) {
                    Image(systemName: isSecure ? "lock.fill" : "lock.open")
                    Text(securityState)
                }
                .font(.caption)
                .foregroundStyle(.secondary)
            }
            Spacer(minLength: 8)
            Image(systemName: isSecure ? "checkmark.seal.fill" : "exclamationmark.triangle.fill")
                .foregroundStyle(isSecure ? MobileBrowserChromeTheme.lagoon : Color.orange)
                .accessibilityHidden(true)
        }
        .padding(.vertical, 4)
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("browser.actions.site")
    }

    private var host: String { url.host() ?? url.absoluteString }

    private var isSecure: Bool {
        url.scheme?.lowercased() == "https" && hasOnlySecureContent
    }

    private var connection: String {
        let state = isSecure
            ? CompanionL10n.format(
                "browser.actions.site.secure", fallback: "%@ · secure connection", host
            )
            : CompanionL10n.format(
                "browser.actions.site.insecure", fallback: "%@ · not secure", host
            )
        guard tab?.mode == .privateBrowsing else { return state }
        return CompanionL10n.string("browser.private", fallback: "Private") + " · " + state
    }

    private var securityState: String {
        let separator = " · "
        guard let last = connection.components(separatedBy: separator).last else { return connection }
        guard tab?.mode == .privateBrowsing else { return last }
        return CompanionL10n.string("browser.private", fallback: "Private") + separator + last
    }
}

/// Text size of the open page as one row with both directions (board V06).
/// WebKit's `WebPage` has no zoom factor, so this stays a text scale and lasts
/// until the page loads again.
struct MobilePageTextSizeRow: View {
    @ObservedObject var browser: MobileBrowserController
    @State private var percent = 100

    var body: some View {
        HStack(spacing: 4) {
            Label(
                CompanionL10n.string("browser.text_size", fallback: "Text Size"),
                systemImage: "textformat.size"
            )
            Spacer()
            step(
                -10, systemImage: "textformat.size.smaller",
                label: CompanionL10n.string("browser.text_smaller", fallback: "Smaller Text"),
                disabled: percent <= MobileBrowserController.textScaleRange.lowerBound
            )
            .accessibilityIdentifier("browser.actions.text-smaller")
            Text(verbatim: "\(percent) %")
                .font(.subheadline.monospacedDigit())
                .frame(minWidth: 52)
                .accessibilityIdentifier("browser.actions.text-size")
            step(
                10, systemImage: "textformat.size.larger",
                label: CompanionL10n.string("browser.text_larger", fallback: "Larger Text"),
                disabled: percent >= MobileBrowserController.textScaleRange.upperBound
            )
            .accessibilityIdentifier("browser.actions.text-larger")
        }
        .task(id: browser.selectedTabID) { percent = await browser.adjustTextScale(by: 0) }
    }

    private func step(
        _ delta: Int, systemImage: String, label: String, disabled: Bool
    ) -> some View {
        Button {
            Task { percent = await browser.adjustTextScale(by: delta) }
        } label: {
            Image(systemName: systemImage)
                .frame(width: 44, height: 44)
                .contentShape(Rectangle())
        }
        .buttonStyle(.borderless)
        .disabled(disabled)
        .accessibilityLabel(label)
    }
}
