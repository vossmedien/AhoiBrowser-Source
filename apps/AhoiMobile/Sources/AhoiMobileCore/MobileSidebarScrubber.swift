import SwiftUI

/// The gesture starts on the existing sidebar control. This leaves both
/// WebKit's screen-edge back gesture and the address bar's flick intact.
struct MobileSidebarScrubber: ViewModifier {
    let candidates: () -> [MobileTabRecord]
    let select: (UUID) -> Void
    let tint: Color
    @GestureState private var translation: CGSize = .zero
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Environment(\.dynamicTypeSize) private var textSize

    static func index(_ delta: CGSize, count: Int) -> Int? {
        guard delta.height <= -42, abs(delta.width) < 184 else { return nil }
        let row = Int((-delta.height - 42) / 52)
        return row < count ? row : nil
    }

    func body(content: Content) -> some View {
        let list = translation.height < -18 ? candidates() : []
        let highlight = Self.index(translation, count: list.count)
        content
            .simultaneousGesture(DragGesture(minimumDistance: 16)
                .updating($translation) { drag, value, _ in value = drag.translation }
                .onEnded { drag in
                    let current = candidates()
                    guard let row = Self.index(drag.translation, count: current.count),
                          list.indices.contains(row), current[row].id == list[row].id else { return }
                    select(current[row].id)
                }, including: textSize.isAccessibilitySize ? .subviews : .all)
            .overlay(alignment: .bottomLeading) {
                if !list.isEmpty {
                    VStack(alignment: .leading, spacing: 0) {
                        ForEach(list.indices.reversed(), id: \.self) { i in
                            HStack(spacing: 10) {
                                Image(systemName: i == highlight ? "arrow.forward.circle.fill" : "globe")
                                    .foregroundStyle(tint)
                                Text(list[i].effectiveTitle).lineLimit(1)
                                Spacer(minLength: 0)
                            }
                            .padding(.horizontal, 12).frame(height: 52)
                            .background(tint.opacity(i == highlight ? 0.15 : 0), in: RoundedRectangle(cornerRadius: 13))
                        }
                    }
                    .font(.subheadline)
                    .padding(5).frame(width: 248)
                    .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 18))
                    .shadow(color: .black.opacity(0.13), radius: 16, y: 6)
                    .offset(y: -52)
                    .allowsHitTesting(false)
                    .accessibilityHidden(true)
                    .transition(reduceMotion ? .identity : .opacity)
                    .animation(reduceMotion ? nil : .easeOut(duration: 0.09), value: highlight)
                }
            }
    }
}

extension AhoiMobileBrowserView {
    func scrubberCandidates() -> [MobileTabRecord] {
        guard scenePhase == .active, horizontalSizeClass == .compact,
              !privatePrivacyCoverPresented, !isAnyPresentationVisible,
              let selected = browser.selectedTab, selected.mode == .normal,
              !browser.isSeparatedWorkspace(selected.workspaceID) else { return [] }
        let eligible = browser.normalTabs.filter {
            $0.id != selected.id && $0.workspaceID == selected.workspaceID &&
            $0.url != nil && MobileTabSnoozeStore.shared.date(for: $0.id) == nil
        }
        return Array(eligible.sorted { $0.lastActiveAt > $1.lastActiveAt }.prefix(4))
    }
}
