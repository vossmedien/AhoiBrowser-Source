import SwiftUI

/// The first surface after creating a tab. It deliberately contains no search
/// field because the Harbor Deck owns that single browser address field.
struct MobileFocusVoyageView: View {
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    @Environment(\.mobileBrowserReduceMotionOverride) private var reduceMotionOverride
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @Environment(\.colorScheme) private var colorScheme
    @State private var illustrationDrifts = false

    let mode: MobileBrowsingMode
    let workspaceName: String?
    let workspaceSystemImage: String
    let content: MobileFocusVoyageContent
    let accentTint: Color
    let onOpen: (MobileFocusVoyageItem) -> Void
    let onPresent: (MobilePresentation) -> Void
    let workspaceMenu: AnyView?

    private var reduceMotion: Bool { reduceMotionOverride ?? systemReduceMotion }
    private var isPrivate: Bool { mode == .privateBrowsing }

    var body: some View {
        ScrollView {
            LazyVStack(alignment: .leading, spacing: 30) {
                header

                if isPrivate {
                    privateExplanation
                } else if content.journeyItems.isEmpty && content.savedItems.isEmpty {
                    normalEmptyState
                } else {
                    if !content.journeyItems.isEmpty {
                        itemSection(
                            title: CompanionL10n.string("browser.focus.journey", fallback: "Continue"),
                            items: content.journeyItems,
                            showsTitle: false
                        )
                    }
                    if !content.savedItems.isEmpty {
                        itemSection(
                            title: CompanionL10n.string("browser.focus.saved", fallback: "Saved"),
                            items: content.savedItems
                        )
                    }
                }
            }
            .frame(maxWidth: 720, alignment: .leading)
            .padding(.horizontal, 20)
            .padding(.top, 18)
            .padding(.bottom, 42)
            .frame(maxWidth: .infinity)
        }
        .scrollIndicators(.hidden)
        .background(background)
        .onAppear { illustrationDrifts = !reduceMotion }
        .onChange(of: reduceMotion) { _, isReduced in illustrationDrifts = !isReduced }
        .animation(reduceMotion ? nil : AhoiMotion.contentCrossfade(), value: content)
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .center, spacing: 12) {
                workspaceControl
                Spacer(minLength: 12)
                if !isPrivate {
                    Button { onPresent(.library) } label: {
                        Image(systemName: "book")
                            .font(.system(size: 19, weight: .semibold))
                            .frame(width: 44, height: 44)
                            .background(headerControlBackground, in: Circle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("browser.focus-voyage.library")
                    .accessibilityLabel(CompanionL10n.string("library.title", fallback: "Library"))
                }
            }

            if isPrivate {
                privateVoyageHeader
            } else {
                AhoiVoyageIllustration(
                    accentTint: accentTint,
                    drifts: illustrationDrifts,
                    reduceMotion: reduceMotion,
                    colorScheme: colorScheme
                )
                .frame(height: dynamicTypeSize.isAccessibilitySize ? 150 : 204)
                .padding(.horizontal, -20)
                .accessibilityHidden(true)

                Text(content.journeyItems.isEmpty ? CompanionL10n.string("browser.focus.start", fallback: "Quick access")
                    : CompanionL10n.string("browser.focus.journey", fallback: "Continue"))
                    .font(.system(.largeTitle, design: .rounded, weight: .bold))
                    .accessibilityAddTraits(.isHeader)
                    .accessibilityIdentifier("browser.focus-voyage.header")
            }
        }
    }

    @ViewBuilder
    private var workspaceControl: some View {
        if let workspaceMenu {
            workspaceMenu.tint(accentTint)
        } else {
            Button { onPresent(.tabs) } label: {
                Label {
                    Text(isPrivate ? CompanionL10n.string("browser.tabs.title", fallback: "Tabs") : (workspaceName ?? "Ahoi"))
                        .font(.headline.weight(.semibold))
                        .lineLimit(1).minimumScaleFactor(0.7)
                } icon: {
                    Image(systemName: isPrivate || workspaceName == nil ? "sidebar.left" : workspaceSystemImage)
                        .font(.system(size: 20, weight: .medium))
                        .foregroundStyle(isPrivate ? MobileBrowserChromeTheme.privateAccent : accentTint)
                }
                .frame(minHeight: 44, alignment: .leading).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("browser.focus-voyage.workspace")
        }
    }

    private var privateVoyageHeader: some View {
        Text(CompanionL10n.string("browser.focus.private.subtitle", fallback: "Private browsing"))
            .font(.title2.weight(.bold))
            .accessibilityAddTraits(.isHeader)
            .accessibilityIdentifier("browser.focus-voyage.private")
    }

    private func itemSection(
        title: String,
        items: [MobileFocusVoyageItem],
        showsTitle: Bool = true
    ) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            if showsTitle {
                Text(title)
                    .font(.title3.weight(.bold))
                    .padding(.horizontal, 4)
            }

            VStack(spacing: 0) {
                ForEach(Array(items.enumerated()), id: \.element.id) { index, item in
                    Button { onOpen(item) } label: { itemRow(item) }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("browser.focus-voyage.item.\(item.id)")
                        .accessibilityHint(CompanionL10n.string("browser.history.open_hint", fallback: "Opens this page in the current tab"))
                    if index < items.count - 1 { Divider().padding(.leading, 66) }
                }
            }
        }
    }

    private func itemRow(_ item: MobileFocusVoyageItem) -> some View {
        HStack(spacing: 13) {
            Image(systemName: item.systemImage)
                .font(.body.weight(.semibold))
                .foregroundStyle(accentTint)
                .frame(width: 38, height: 38)
                .background(accentTint.opacity(0.11), in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 3) {
                Text(item.title).font(.body.weight(.medium)).foregroundStyle(.primary).lineLimit(1)
                if !item.subtitle.isEmpty && item.subtitle != item.title {
                    Text(item.subtitle).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                }
            }
            Spacer(minLength: 8)
            Image(systemName: "arrow.up.right").font(.body.weight(.semibold)).foregroundStyle(.secondary).accessibilityHidden(true)
        }
        .frame(maxWidth: .infinity, minHeight: 62, alignment: .leading)
        .padding(.horizontal, 4)
        .contentShape(Rectangle())
    }

    private var privateExplanation: some View {
        Label {
            Text(CompanionL10n.string("browser.focus.private.message", fallback: "Private tabs, searches and site data stay out of Continue and Ahoi Sync."))
                .font(.subheadline).foregroundStyle(.secondary)
        } icon: { Image(systemName: "lock.shield.fill").foregroundStyle(MobileBrowserChromeTheme.privateAccent) }
        .padding(18).frame(maxWidth: .infinity, alignment: .leading)
        .background(cardBackground, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
        .accessibilityIdentifier("browser.focus-voyage.private-explanation")
    }

    private var normalEmptyState: some View {
        VStack(spacing: 0) {
            shortcut(.tabs, "sidebar.left", "browser.tabs.title", "Tabs")
            Divider().padding(.leading, 50)
            shortcut(.history, "clock", "browser.history.title", "History")
            Divider().padding(.leading, 50)
            shortcut(.downloads, "arrow.down.circle", "browser.downloads", "Downloads")
        }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("browser.focus-voyage.empty")
    }

    private func shortcut(_ route: MobilePresentation, _ symbol: String, _ key: String, _ fallback: String) -> some View {
        Button { onPresent(route) } label: {
            HStack(spacing: 14) {
                Image(systemName: symbol).font(.system(size: 20, weight: .medium)).frame(width: 36, height: 36).foregroundStyle(accentTint)
                    .background(accentTint.opacity(0.09), in: RoundedRectangle(cornerRadius: 10))
                Text(CompanionL10n.string(key, fallback: fallback)).font(.body.weight(.medium))
                    .fixedSize(horizontal: false, vertical: true).layoutPriority(1)
                Spacer(minLength: 0)
                Image(systemName: "chevron.forward").font(.caption.bold()).foregroundStyle(.secondary)
            }
            .padding(.vertical, 10).frame(minHeight: 60).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier("browser.focus-voyage." + route.rawValue)
    }

    private var background: some View {
        (isPrivate ? MobileBrowserChromeTheme.privateBackground : Color(uiColor: .systemBackground))
            .ignoresSafeArea()
    }

    private var headerControlBackground: AnyShapeStyle {
        reduceTransparency ? AnyShapeStyle(Color(uiColor: .secondarySystemBackground)) : AnyShapeStyle(.thinMaterial)
    }

    private var cardBackground: AnyShapeStyle {
        reduceTransparency ? AnyShapeStyle(Color(uiColor: .secondarySystemBackground)) : AnyShapeStyle(.thinMaterial)
    }
}

struct AhoiVoyageIllustration: View {
    let accentTint: Color
    let drifts: Bool
    let reduceMotion: Bool
    let colorScheme: ColorScheme

    private var timeOfDay: MobileVoyageTimeOfDay { .current }

    var body: some View {
        GeometryReader { proxy in
            let w = proxy.size.width
            let h = proxy.size.height
            let tide = h - 58
            ZStack(alignment: .topLeading) {
                Rectangle().fill(timeOfDay.sky(for: colorScheme))
                Circle().fill(timeOfDay.beacon)
                    .frame(width: 34, height: 34).position(x: w * 0.73, y: 29)
                gulls.position(x: w * 0.27, y: 46)
                headlands(w, tide)
                lighthouse.position(x: w * 0.89, y: tide - 43)
                wave(w, tide - 4, crest: 14, color: foam)
                wave(w, tide + 9, crest: -18, color: sea)
                sailboat.position(x: w * 0.53, y: tide - 18)
                    .offset(x: drifts ? 5 : -2, y: drifts ? -3 : 1)
                    .animation(reduceMotion ? nil : .easeInOut(duration: 5).repeatForever(autoreverses: true), value: drifts)
                wave(w, tide + 18, crest: 16, color: deep)
                wave(w, tide + 36, crest: -19, color: sea)
                wave(w, tide + 50, crest: 13, color: Color(uiColor: .systemBackground))
            }
            .frame(width: w, height: h).clipped()
        }
    }

    private let sea = Color(red: 0.02, green: 0.48, blue: 0.48)
    private let deep = Color(red: 0.02, green: 0.31, blue: 0.33)
    private var foam: Color {
        colorScheme == .dark ? Color(red: 0.16, green: 0.44, blue: 0.46)
            : Color(red: 0.67, green: 0.87, blue: 0.84)
    }

    private func headlands(_ w: CGFloat, _ y: CGFloat) -> some View {
        ZStack {
            Path { p in
                p.move(to: CGPoint(x: 0, y: y - 53))
                p.addCurve(to: CGPoint(x: w * 0.46, y: y - 3),
                           control1: CGPoint(x: w * 0.24, y: y - 44), control2: CGPoint(x: w * 0.18, y: y - 10))
                p.addLine(to: CGPoint(x: w * 0.60, y: y - 2))
                p.addCurve(to: CGPoint(x: w, y: y - 37),
                           control1: CGPoint(x: w * 0.8, y: y - 6), control2: CGPoint(x: w * 0.8, y: y - 30))
                p.addLine(to: CGPoint(x: w, y: y + 14))
                p.addLine(to: CGPoint(x: 0, y: y + 14))
                p.closeSubpath()
            }.fill(sea)
            Path { p in
                p.move(to: CGPoint(x: 0, y: y - 53))
                p.addLine(to: CGPoint(x: w * 0.14, y: y - 13))
                p.addLine(to: CGPoint(x: w * 0.2, y: y - 14))
                p.addLine(to: CGPoint(x: w * 0.32, y: y + 4))
                p.addLine(to: CGPoint(x: 0, y: y + 6))
                p.closeSubpath()
                p.move(to: CGPoint(x: w * 0.71, y: y + 2))
                p.addLine(to: CGPoint(x: w * 0.87, y: y - 19))
                p.addLine(to: CGPoint(x: w * 0.94, y: y - 16))
                p.addLine(to: CGPoint(x: w, y: y - 28))
                p.addLine(to: CGPoint(x: w, y: y + 12))
                p.closeSubpath()
            }.fill(deep)
        }
    }

    private func wave(_ w: CGFloat, _ y: CGFloat, crest: CGFloat, color: Color) -> some View {
        let surface = Path { path in
            path.move(to: CGPoint(x: -1, y: y))
            path.addCurve(to: CGPoint(x: w * 0.52, y: y),
                          control1: CGPoint(x: w * 0.18, y: y - crest),
                          control2: CGPoint(x: w * 0.3, y: y + crest))
            path.addCurve(to: CGPoint(x: w + 1, y: y + 2),
                          control1: CGPoint(x: w * 0.75, y: y - crest),
                          control2: CGPoint(x: w * 0.8, y: y + crest))
        }
        var body = surface
        body.addLine(to: CGPoint(x: w + 1, y: y + 72))
        body.addLine(to: CGPoint(x: -1, y: y + 72))
        body.closeSubpath()
        return body.fill(color).overlay(surface.stroke(Color(uiColor: .systemBackground), lineWidth: 2))
    }

    private var gulls: some View {
        Path { p in
            for (x, y) in [(0.0, 20.0), (39.0, 1.0)] {
                p.move(to: CGPoint(x: x, y: y))
                p.addQuadCurve(to: CGPoint(x: x + 12, y: y + 4), control: CGPoint(x: x + 8, y: y - 2))
                p.addQuadCurve(to: CGPoint(x: x + 25, y: y), control: CGPoint(x: x + 15, y: y - 2))
            }
        }
        .stroke(accentTint, style: StrokeStyle(lineWidth: 1.5, lineCap: .round))
        .frame(width: 64, height: 26)
    }

    private var lighthouse: some View {
        ZStack(alignment: .bottom) {
            RoundedRectangle(cornerRadius: 2).fill(.white).frame(width: 9, height: 25)
                .overlay(RoundedRectangle(cornerRadius: 2).stroke(deep, lineWidth: 1.5))
            Rectangle().fill(MobileBrowserChromeTheme.brandMoment).frame(width: 9, height: 6).offset(y: -11)
            Rectangle().fill(deep).frame(width: 14, height: 3).offset(y: -24)
            Rectangle().fill(.orange).frame(width: 6, height: 5).offset(y: -27)
            Capsule().fill(deep).frame(width: 10, height: 3).offset(y: -32)
        }
        .frame(width: 18, height: 36)
    }

    private var sailboat: some View {
        Path { p in
            p.move(to: CGPoint(x: 36, y: 0))
            p.addQuadCurve(to: CGPoint(x: 57, y: 49), control: CGPoint(x: 68, y: 27))
            p.addLine(to: CGPoint(x: 28, y: 49))
            p.addQuadCurve(to: CGPoint(x: 36, y: 0), control: CGPoint(x: 41, y: 29))
            p.move(to: CGPoint(x: 32, y: 7))
            p.addLine(to: CGPoint(x: 3, y: 48))
            p.addLine(to: CGPoint(x: 23, y: 48))
            p.addQuadCurve(to: CGPoint(x: 32, y: 7), control: CGPoint(x: 34, y: 26))
            p.move(to: CGPoint(x: 0, y: 53))
            p.addLine(to: CGPoint(x: 61, y: 53))
            p.addQuadCurve(to: CGPoint(x: 49, y: 64), control: CGPoint(x: 57, y: 62))
            p.addLine(to: CGPoint(x: 12, y: 64))
            p.closeSubpath()
        }
        .fill(MobileBrowserChromeTheme.brandMoment).frame(width: 62, height: 64)
    }
}
