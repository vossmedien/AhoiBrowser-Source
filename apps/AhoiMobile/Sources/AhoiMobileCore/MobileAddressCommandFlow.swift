import AhoiCloudKitSpike
import Foundation
import SwiftUI
import UIKit

extension MobileAddressCommandEditor {
    func currencyRefreshRow() -> MobileCommandItem {
        .init("browser.command.currency.refresh", .all,
              CompanionL10n.string("browser.command.currency.refresh", fallback: "Fetch current exchange rates"),
              "arrow.clockwise", CompanionL10n.string("browser.command.currency.source", fallback: "ECB · explicitly requested")) {
            Task { @MainActor in
                do {
                    currencyRates = try await currencyCache.refresh()
                    browser.dismissError()
                } catch {
                    browser.lastError = CompanionL10n.string("browser.command.currency.failed", fallback: "Exchange rates could not be fetched.")
                }
            }
        }
    }

    func directiveCommand(_ directive: MobileCommandDirective) -> MobileCommandItem? {
        switch directive {
        case .workspace(let term):
            guard !term.isEmpty, let workspace = companionModel.snapshot.visibleWorkspaces.first(where: {
                $0.name.localizedCaseInsensitiveContains(term)
            }) else { return nil }
            return .init("browser.command.workspace." + workspace.id.rawValue.uuidString, .all, workspace.name,
                         "square.stack.3d.up", CompanionL10n.string("browser.command.workspace", fallback: "Workspace")) {
                finish { open(workspace: workspace) }
            }
        case .command(let term):
            let command = term.lowercased().trimmingCharacters(in: .whitespacesAndNewlines)
            let definition: (String, String, String, MobilePresentation, Bool)? = switch command {
            case "downloads", "download": ("downloads", "browser.downloads", "Downloads", .downloads, false)
            case "settings", "einstellungen": ("settings", "settings.title", "Settings", .settings, false)
            case "library", "mediathek": ("library", "library.title", "Library", .library, true)
            case "history", "verlauf": ("history", "browser.history.title", "History", .history, true)
            default: nil
            }
            guard let definition, !definition.4 || allowsLibrary else { return nil }
            return .init("browser.command." + definition.0, .all,
                         CompanionL10n.string(definition.1, fallback: definition.2), "command") {
                finish { actions.present(definition.3); return true }
            }
        }
    }

    func open(workspace: Workspace) -> Bool {
        if let tab = browser.normalTabs.filter({ $0.workspaceID == workspace.id }).max(by: { $0.lastActiveAt < $1.lastActiveAt }) {
            browser.select(tab.id)
        } else { _ = browser.createTab(workspaceID: workspace.id) }
        return true
    }

    func navigate(to text: String) -> Bool { actions.navigate(text) }

    func openResult(_ result: CompanionSearchResult) -> Bool {
        if result.kind == .bookmark {
            guard let bookmark = companionModel.snapshot.visibleBookmarks.first(where: {
                $0.id.rawValue == result.id && $0.kind == .url
            }), let url = URL(string: bookmark.url),
                (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else {
                browser.lastError = CompanionL10n.string(
                    "bookmark.unsupported.message",
                    fallback: "The address remains saved as bookmark metadata, but iPhone and iPad open only web addresses here."
                )
                return false
            }
            _ = browser.createTab(url: url)
            return true
        }
        if result.kind == .savedPage {
            actions.openTreeNode(TreeNodeID(rawValue: result.id))
            return true
        }
        if let value = result.url {
            addressText = value
            return navigate(to: value)
        }
        let workspace: Workspace?
        switch result.kind {
        case .workspace:
            workspace = companionModel.snapshot.visibleWorkspaces.first { $0.id.rawValue == result.id }
        case .folder:
            let node = companionModel.snapshot.presentedTreeNodes.first { $0.id.rawValue == result.id }
            workspace = node.flatMap { node in
                companionModel.snapshot.visibleWorkspaces.first { $0.id == node.workspaceID }
            }
        case .savedPage, .bookmark, .remoteTab, .history:
            workspace = nil
        }
        guard let workspace else { return false }
        return open(workspace: workspace)
    }
}
