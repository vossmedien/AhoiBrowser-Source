import Foundation
import SwiftUI
import WebKit
import AhoiCloudKitSpike

/// The web surface: the selected page, or on the iPad a split synced from the
/// Mac (#34, design draft docs/design/ios-2026-11-16-tab-uebersicht-archiv-split)
/// with every member page side by side (or stacked) at the Mac's axis and
/// divider position. The selected tab is the framed pane and owns the chrome;
/// tapping another pane selects it. "Dissolve split" removes it on every device.
///
/// Single page and split are one view on purpose: each page keeps its view
/// identity (its tab ID) across the switch. A `WebPage` can be shown by one
/// `WebView` at a time, and a separate split view made WebKit trap when the
/// split went away and the single view showed the selected page again before
/// the pane's `WebView` was torn down.
struct MobilePageDeck: View {
    let layout: MobileSplitLayout?
    @ObservedObject var browser: MobileBrowserController
    @ObservedObject var companionModel: CompanionAppModel
    @Binding var findNavigatorPresented: Bool
    @Binding var chromeCollapsed: Bool
    let chromeResetGeneration: UInt64
    let onMetadataChange: () -> Void
    private let spacing: CGFloat = 6

    /// Members already open on this device; the task opens the others.
    private var tabIDs: [UUID] {
        guard let layout else { return browser.selectedTabID.map { [$0] } ?? [] }
        return layout.memberNodeIDs.compactMap { nodeID in
            guard let id = browser.localTabID(for: nodeID),
                  browser.tabs.first(where: { $0.id == id })?.url != nil else { return nil }
            return id
        }
    }

    var body: some View {
        let ids = tabIDs
        let inset: CGFloat = layout == nil ? 0 : 6
        VStack(spacing: inset) {
            if let layout {
                header(layout)
            } else {
                MobileSplitStrip(browser: browser, snapshot: companionModel.snapshot)
            }
            MobilePaneLayout(
                horizontal: layout?.axis != .vertical,
                fractions: fractions(count: ids.count),
                spacing: spacing
            ) {
                ForEach(Array(ids.enumerated()), id: \.element) { index, id in
                    pane(id, index: index)
                }
            }
        }
        .padding(.horizontal, inset)
        .padding(.top, inset)
        .task(id: layout) {
            if let layout { _ = companionModel.activateSplitMembers(layout, browser: browser) }
        }
    }

    /// The Mac's divider for two panes; equal parts for three and four.
    private func fractions(count: Int) -> [CGFloat] {
        guard let layout, count == 2 else {
            return Array(repeating: 1 / CGFloat(max(1, count)), count: count)
        }
        return [CGFloat(layout.primaryFraction), CGFloat(1 - layout.primaryFraction)]
    }

    private func header(_ layout: MobileSplitLayout) -> some View {
        HStack(spacing: 10) {
            Image(systemName: layout.axis == .vertical ? "rectangle.split.1x2" : "rectangle.split.2x1")
                .accessibilityHidden(true)
            Text(CompanionL10n.string("browser.split.title", fallback: "Split from Mac"))
                .font(.subheadline.weight(.semibold))
                .accessibilityIdentifier("browser.split")
            Button(CompanionL10n.string("browser.split.dissolve", fallback: "Dissolve Split")) {
                Task { await companionModel.dissolveSplit(layout.splitID) }
            }
            .buttonStyle(.bordered)
            .buttonBorderShape(.capsule)
            .frame(minHeight: 44)
            .accessibilityIdentifier("browser.split.dissolve")
        }
        .padding(.leading, 14)
        .padding(.trailing, 4)
        .background(.bar, in: Capsule())
    }

    @ViewBuilder
    private func pane(_ id: UUID, index: Int) -> some View {
        let selected = browser.selectedTabID == id
        let framed = layout != nil
        Group {
            if let page = browser.page(for: id),
               let coordinator = browser.linkInteractionCoordinators[id] {
                MobileWebPageView(
                    page: page,
                    scrollCoordinator: coordinator,
                    findNavigatorPresented: selected ? $findNavigatorPresented : .constant(false),
                    chromeCollapsed: selected ? $chromeCollapsed : .constant(false),
                    chromeResetGeneration: chromeResetGeneration,
                    onRefresh: {
                        if browser.selectedTabID != id { browser.select(id) }
                        browser.reload()
                    },
                    onMetadataChange: selected ? onMetadataChange : {}
                )
            } else if framed {
                ProgressView()
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                Color.clear
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: framed ? 12 : 0))
        .overlay {
            RoundedRectangle(cornerRadius: framed ? 12 : 0)
                .strokeBorder(framed && selected ? Color.accentColor : Color.clear, lineWidth: 2)
                .allowsHitTesting(false)
        }
        // Pane identity for assistive technology and UI tests only in a split;
        // an identifier on the pane itself would replace those of the page's
        // own controls, and toggling a modifier would change the view identity.
        .overlay {
            if framed {
                Color.clear
                    .allowsHitTesting(false)
                    .accessibilityElement()
                    .accessibilityLabel(browser.tabs.first { $0.id == id }?.displayTitle ?? "")
                    .accessibilityValue(Text(selected
                        ? CompanionL10n.string("browser.tabs.selected", fallback: "Selected")
                        : ""))
                    .accessibilityIdentifier("browser.split.pane.\(index)")
                    // VoiceOver activation selects the pane instead of tapping
                    // into the page under it.
                    .accessibilityAddTraits(.isButton)
                    .accessibilityAction { if browser.selectedTabID != id { browser.select(id) } }
            }
        }
        .simultaneousGesture(TapGesture().onEnded {
            if framed, browser.selectedTabID != id { browser.select(id) }
        }, including: framed ? .all : .subviews)
    }
}

/// Places the panes side by side (or stacked) at the given fractions. With a
/// single pane it hands the whole proposal to it, like a plain container.
struct MobilePaneLayout: Layout {
    let horizontal: Bool
    let fractions: [CGFloat]
    let spacing: CGFloat

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        proposal.replacingUnspecifiedDimensions()
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        guard !subviews.isEmpty else { return }
        let total = (horizontal ? bounds.width : bounds.height) - spacing * CGFloat(subviews.count - 1)
        var offset = horizontal ? bounds.minX : bounds.minY
        for (index, subview) in subviews.enumerated() {
            let fraction = index < fractions.count ? fractions[index] : 1 / CGFloat(subviews.count)
            let length = max(0, total * fraction)
            let size = horizontal
                ? CGSize(width: length, height: bounds.height)
                : CGSize(width: bounds.width, height: length)
            let origin = horizontal
                ? CGPoint(x: offset, y: bounds.minY)
                : CGPoint(x: bounds.minX, y: offset)
            subview.place(at: origin, proposal: ProposedViewSize(size))
            offset += length + spacing
        }
    }
}
