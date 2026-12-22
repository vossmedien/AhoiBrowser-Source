import SwiftUI
import UIKit

/// The drag state of a recent-tab flick on the address control. The same
/// thresholds decide whether a drag shows a preview and whether lifting
/// the finger switches tabs, so the preview never promises a switch that
/// does not happen.
struct MobileRecentTabFlickState: Equatable {
    static let previewDistance: CGFloat = 28
    static let commitDistance: CGFloat = 72
    static let dominance: CGFloat = 1.35

    let tab: MobileTabRecord
    let direction: Int
    let willCommit: Bool
    /// Progress from the first visible preview through the commit threshold.
    /// It powers the subtle progress rail instead of making a second promise
    /// with a separate gesture threshold.
    let thresholdProgress: CGFloat
    /// How far the card follows the finger.
    let offset: CGFloat

    init(tab: MobileTabRecord, direction: Int, translation: CGSize) {
        self.tab = tab
        self.direction = direction
        willCommit = Self.direction(of: translation, committing: true)
            == direction
        let travel = abs(translation.width)
        thresholdProgress = min(
            1,
            max(0, (travel - Self.previewDistance) /
                (Self.commitDistance - Self.previewDistance))
        )
        // Keep the preview attached to the finger without allowing it to
        // drift over the browser content. The cap preserves the established
        // geometry contract for a far flick.
        offset = max(-40, min(40, translation.width * 0.42))
    }

    /// 1 for a rightward drag (older tab), -1 for leftward, nil when the
    /// drag is too short or not horizontal enough.
    static func direction(of translation: CGSize, committing: Bool) -> Int? {
        let horizontal = translation.width
        let needed = committing ? commitDistance : previewDistance
        guard abs(horizontal) >= needed,
              abs(horizontal) > abs(translation.height) * dominance
        else { return nil }
        return horizontal > 0 ? 1 : -1
    }
}

/// The neighbor tab a recent-tab flick would reach, shown above the
/// Harbor Deck's address control while the finger is still down
/// (ADR 0012 section 3, MOB-FLICK-01). It names the page by favicon,
/// title and host and follows the finger a little; lifting the finger
/// past the commit distance switches to it, anything shorter keeps the
/// current tab.
struct MobileRecentTabFlickPreview: View {
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    let tab: MobileTabRecord
    /// 1: an older tab (rightward drag), -1: back toward newer tabs.
    let direction: Int
    /// Whether the drag has passed the commit distance.
    let willCommit: Bool
    let thresholdProgress: CGFloat
    let accentTint: Color
    /// A bounded, in-memory tab-grid picture. Private tabs deliberately have
    /// no picture, even if a caller accidentally provides one.
    let thumbnail: UIImage?

    var body: some View {
        VStack(spacing: 0) {
            previewPicture
                .frame(height: dynamicTypeSize.isAccessibilitySize ? 112 : 156)
                .clipped()
            HStack(spacing: 9) {
                if direction > 0 { chevron("chevron.backward") }
                icon
                VStack(alignment: .leading, spacing: 1) {
                    Text(title)
                        .font(.subheadline.weight(.semibold))
                        .lineLimit(1)
                    if let host {
                        Text(host)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                }
                Spacer(minLength: 0)
                if direction < 0 { chevron("chevron.forward") }
            }
            .padding(.horizontal, 12)
            .padding(.top, 10)
            progressRail
                .padding(.horizontal, 12)
                .padding(.top, 9)
                .padding(.bottom, 10)
        }
        .frame(maxWidth: 334)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 20, style: .continuous))
        .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
        .overlay {
            RoundedRectangle(cornerRadius: 20, style: .continuous).stroke(
                accentTint.opacity(willCommit ? 0.55 : 0.22),
                lineWidth: willCommit ? 1.5 : 1
            )
        }
        .shadow(color: .black.opacity(0.14), radius: 12, y: 5)
        .accessibilityElement(children: .ignore)
        .accessibilityIdentifier("browser.tabs.flick-preview")
        .accessibilityLabel(title)
        .accessibilityValue(tab.mode == .normal ? (tab.url ?? "") : "")
    }

    private var host: String? {
        guard tab.mode == .normal else { return nil }
        return tab.url.flatMap(URL.init(string:))?.host()
    }

    private var title: String {
        guard tab.mode == .normal else {
            return CompanionL10n.string("browser.private", fallback: "Private")
        }
        return tab.displayTitle
    }

    private var progressRail: some View {
        GeometryReader { proxy in
            Capsule()
                .fill(accentTint.opacity(0.16))
                .overlay(alignment: .leading) {
                    Capsule()
                        .fill(accentTint)
                        .frame(width: max(4, proxy.size.width * thresholdProgress))
                }
        }
        .frame(height: 3)
        .accessibilityHidden(true)
    }

    @ViewBuilder
    private var previewPicture: some View {
        if tab.mode == .normal, let thumbnail {
            Image(uiImage: thumbnail)
                .resizable()
                .scaledToFill()
                .accessibilityHidden(true)
        } else if tab.mode == .privateBrowsing {
            ZStack {
                MobileBrowserChromeTheme.privateBackground
                Image(systemName: "hand.raised.fill")
                    .font(.system(size: 30, weight: .semibold))
                    .foregroundStyle(MobileBrowserChromeTheme.privateAccent)
            }
            .accessibilityHidden(true)
        } else {
            // No fabricated page content: this calm placeholder is used only
            // until the existing tab-grid preview cache receives a snapshot.
            VStack(alignment: .leading, spacing: 9) {
                Capsule().fill(accentTint.opacity(0.42)).frame(width: 72, height: 9)
                Capsule().fill(.secondary.opacity(0.16)).frame(maxWidth: .infinity, minHeight: 7)
                Capsule().fill(.secondary.opacity(0.12)).frame(width: 180, height: 7)
                Spacer(minLength: 0)
            }
            .padding(18)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(accentTint.opacity(0.08))
            .accessibilityHidden(true)
        }
    }

    private func chevron(_ name: String) -> some View {
        Image(systemName: name)
            .font(.caption.weight(.bold))
            .foregroundStyle(accentTint)
    }

    @ViewBuilder
    private var icon: some View {
        MobileSiteIconView(
            pageURL: tab.mode == .normal ? tab.url : nil,
            localData: tab.mode == .normal ? tab.faviconData : nil,
            size: 20,
            cornerRadius: 5
        )
    }
}
