import SwiftUI
import AhoiCloudKitSpike

extension MobileBrowserActionsSheet {
    var selectedSavedPage: TreeNode? {
        guard let tab = browser.selectedTab, tab.mode == .normal, tab.isSaved,
              tab.sharedBindingState == .current, let id = tab.treeNodeID else { return nil }
        return companionModel.snapshot.presentedTreeNodes.first {
            $0.id == id && $0.kind == .savedPage && !$0.isTemporary
        }
    }

    @ViewBuilder
    func savedPageHomeActions(_ node: TreeNode) -> some View {
        if let home = node.homeTarget, home.kind == .web, let url = URL(string: home.url) {
            let differs = currentPageTarget != home
            Button {
                guard pageActionsAllowed, selectedSavedPage?.id == node.id,
                      selectedSavedPage?.homeTarget == home else { return }
                browser.navigate(url.absoluteString)
                isPresented = false
            } label: {
                Label(
                    CompanionL10n.string(
                        "browser.home.return",
                        fallback: "Go to Home Address"
                    ),
                    systemImage: differs ? "house.fill" : "house"
                )
            }
            .disabled(!pageActionsAllowed || !differs)
            .accessibilityIdentifier("browser.actions.home-return")
            Text(CompanionL10n.string(differs ? "browser.home.away" : "browser.home.current",
                                     fallback: differs ? "Away from Home Address" : "At Home Address"))
                .font(.caption).foregroundStyle(.secondary)
                .accessibilityIdentifier("browser.actions.home-state")
        } else if node.homeTarget?.kind == .localOnly {
            Text(CompanionL10n.string(
                "browser.home.local",
                fallback: "This Home Address is local to its original device."
            ))
                .font(.caption).foregroundStyle(.secondary)
        }
        Button {
            guard pageActionsAllowed, !homeUpdateInFlight, let tab = browser.selectedTab,
                  tab.treeNodeID == node.id, let target = currentPageTarget else { return }
            let expectedHome = node.homeTarget
            homeUpdateInFlight = true
            Task { @MainActor in
                let committed = await companionModel.setSavedPageHome(
                    tab,
                    expectedHome: expectedHome,
                    target: target
                )
                homeUpdateInFlight = false
                if committed == nil, isPresented {
                    pageActionAlert = .homeUpdateFailed
                }
            }
        } label: {
            if homeUpdateInFlight {
                HStack {
                    ProgressView()
                    Text(CompanionL10n.string(
                        "browser.home.updating",
                        fallback: "Updating Home Address…"
                    ))
                }
            } else {
                Label(
                    CompanionL10n.string(
                        "browser.home.set",
                        fallback: "Use Current Page as Home Address"
                    ),
                    systemImage: "house.badge.plus"
                )
            }
        }
        .disabled(
            !pageActionsAllowed || homeUpdateInFlight || browser.selectedPage?.isLoading != false ||
                currentPageTarget == nil || currentPageTarget == node.homeTarget
        )
        .accessibilityIdentifier("browser.actions.home-set")
        Text(CompanionL10n.string(
            "browser.home.help",
            fallback: "A Home Address is this saved page's fixed starting point. Browsing in the tab doesn't change it; “Go to Home Address” takes you back."
        ))
            .font(.caption).foregroundStyle(.secondary)
            .accessibilityIdentifier("browser.actions.home-help")
    }

    private var currentPageTarget: SharedTabTarget? {
        guard let url = MobilePageLink.safeURL(browser.selectedPage?.url) else { return nil }
        return try? SharedTabTarget(kind: .web, url: url.absoluteString)
    }
}
