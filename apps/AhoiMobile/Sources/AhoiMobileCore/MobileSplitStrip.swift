import SwiftUI
import AhoiCloudKitSpike

/// Changes only local selection. Only a deliberate selection may wake a
/// dormant member and the web view keeps its own history swipe recognizer.
struct MobileSplitStrip: View {
    @ObservedObject var browser: MobileBrowserController
    let snapshot: CompanionSnapshot
    @Environment(\.horizontalSizeClass) private var width
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    private var members: [TreeNode] {
        guard width == .compact, let tab = browser.selectedTab, tab.mode == .normal,
              !browser.isSeparatedWorkspace(tab.workspaceID),
              let id = tab.treeNodeID,
              let group = MobileSplitLayout.live(containing: id, in: snapshot),
              group.workspaceID == tab.workspaceID else { return [] }
        let ids = group.topology.memberIDs
        guard (2...4).contains(ids.count), Set(ids).count == ids.count else { return [] }
        let visible = snapshot.presentedTreeNodes
        let nodes = ids.compactMap { id in
            visible.first { $0.id == id && $0.workspaceID == group.workspaceID }
        }
        guard nodes.count == ids.count,
              nodes.allSatisfy({ browser.validatedSharedTarget(for: $0)?.kind == .web }) else { return [] }
        return nodes
    }

    var body: some View {
        let pages = members
        if let index = pages.firstIndex(where: { $0.id == browser.selectedTab?.treeNodeID }) {
            HStack(spacing: 4) {
                ForEach(Array(pages.enumerated()), id: \.element.id) { offset, page in
                    let current = index == offset
                    Button { choose(page) } label: {
                        HStack(spacing: 6) {
                            Text("\(offset + 1)").font(.caption.monospacedDigit().bold())
                            Text(page.title.isEmpty ? (URL(string: page.url ?? "")?.host ?? "Tab") : page.title)
                                .font(.subheadline).lineLimit(1)
                        }
                        .frame(maxWidth: .infinity, minHeight: 44)
                        .background(Color.accentColor.opacity(current ? 0.13 : 0), in: Capsule())
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(current ? .isSelected : [])
                    .accessibilityIdentifier("browser.split.member.\(offset + 1)")
                }
            }
            .padding(.horizontal, 8)
            .accessibilityElement(children: .contain)
            .accessibilityIdentifier("browser.split.stack")
            .simultaneousGesture(DragGesture(minimumDistance: 24).onEnded { drag in
                let delta = drag.translation
                guard abs(delta.width) > abs(delta.height) * 1.5 else { return }
                let next = index + (delta.width < 0 ? 1 : -1)
                if pages.indices.contains(next) { choose(pages[next]) }
            })
            .animation(reduceMotion ? nil : .easeOut(duration: 0.16), value: index)
        }
    }

    private func choose(_ page: TreeNode) {
        guard members.contains(page), browser.selectedTab?.treeNodeID != page.id else { return }
        if let id = browser.localTabID(for: page.id),
           browser.tabs.contains(where: { $0.id == id && $0.mode == .normal && $0.url != nil }) {
            browser.select(id)
        } else {
            _ = browser.openSharedPage(page)
        }
    }
}
