import SwiftUI

/// Short-lived, local browser work displayed above the Harbor Deck. The root
/// maps runtime state into this value and omits private work entirely.
enum MobileHarborDeckActivity: Equatable {
    case download(name: String, progress: Double?)
    case media(title: String, detail: String, progress: Double?, isPlaying: Bool)
    case reading
}

struct MobileHarborDeckActivityView: View {
    let activity: MobileHarborDeckActivity
    let accentTint: Color
    let onActivate: (MobileHarborDeckActivity) -> Void

    var body: some View {
        Button { onActivate(activity) } label: {
            HStack(spacing: 12) {
                Image(systemName: symbol)
                    .font(.body.weight(.semibold))
                    .foregroundStyle(accentTint)
                    .frame(width: 38, height: 38)
                    .background(accentTint.opacity(0.13), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                VStack(alignment: .leading, spacing: 5) {
                    Text(title).font(.subheadline.weight(.semibold)).lineLimit(1)
                    if let subtitle {
                        Text(subtitle).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                    }
                    if let progress {
                        GeometryReader { proxy in
                            Capsule().fill(accentTint.opacity(0.18)).overlay(alignment: .leading) {
                                Capsule().fill(accentTint).frame(width: proxy.size.width * progress)
                            }
                        }
                        .frame(height: 3)
                    }
                }
                Spacer(minLength: 0)
            }
        }
        .buttonStyle(.plain)
        .padding(12)
        .frame(maxWidth: 360)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
        .overlay { RoundedRectangle(cornerRadius: 18, style: .continuous).stroke(accentTint.opacity(0.18), lineWidth: 1) }
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("browser.harbor-deck.activity")
        .accessibilityHint(CompanionL10n.string(
            "browser.history.open_hint", fallback: "Opens this page"
        ))
    }

    private var symbol: String {
        switch activity {
        case .download: "arrow.down"
        case let .media(_, _, _, isPlaying): isPlaying ? "pause.fill" : "play.fill"
        case .reading: "doc.text"
        }
    }

    private var title: String {
        switch activity {
        case let .download(name, _): name
        case let .media(title, _, _, _): title
        case .reading: CompanionL10n.string("browser.reader.preparing", fallback: "Preparing Reader…")
        }
    }

    private var subtitle: String? {
        switch activity {
        case let .download(_, progress): progress.map { "\(Int(($0 * 100).rounded())) %" }
        case let .media(_, detail, _, _): detail
        case .reading: nil
        }
    }

    private var progress: CGFloat? {
        switch activity {
        case let .download(_, progress), let .media(_, _, progress, _):
            progress.map { CGFloat(min(max($0, 0), 1)) }
        case .reading: nil
        }
    }
}
