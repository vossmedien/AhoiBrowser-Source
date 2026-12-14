import SwiftUI
import UIKit
import UniformTypeIdentifiers

/// "Ahoi" in the share sheet (#76). The extension never opens the app, reads
/// no sync data and holds no Keychain group: it validates one web link and
/// appends it to the App Group's share inbox. The app opens it as a new
/// normal tab in the last active Workspace when it next becomes active.
final class ShareViewController: UIViewController {
    private let model = ShareSheetModel()

    override func viewDidLoad() {
        super.viewDidLoad()
        model.cancel = { [weak self] in
            self?.extensionContext?.cancelRequest(
                withError: NSError(domain: NSCocoaErrorDomain, code: NSUserCancelledError)
            )
        }
        model.finish = { [weak self] in
            self?.extensionContext?.completeRequest(returningItems: nil)
        }
        let host = UIHostingController(rootView: ShareSheetView(model: model))
        addChild(host)
        host.view.frame = view.bounds
        host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(host.view)
        host.didMove(toParent: self)
        let items = extensionContext?.inputItems.compactMap { $0 as? NSExtensionItem } ?? []
        Task { await model.load(from: items) }
    }
}

@MainActor
final class ShareSheetModel: ObservableObject {
    enum Failure: Equatable { case unavailable, full }

    enum Phase: Equatable {
        case loading
        case ready(url: URL, title: String?)
        case noWebLink
        case done(host: String)
        case failed(Failure)
    }

    @Published private(set) var phase: Phase = .loading
    /// The last active Workspace's name from the app's local excerpt.
    let workspaceName: String?
    var cancel: () -> Void = {}
    var finish: () -> Void = {}
    private let containerURL: URL?

    init(containerURL: URL? = AhoiSystemAppGroup.containerURL()) {
        self.containerURL = containerURL
        workspaceName = containerURL.flatMap(AhoiSystemExcerpt.read)?.lastWorkspaceName
    }

    func load(from items: [NSExtensionItem]) async {
        for item in items {
            for provider in item.attachments ?? []
            where provider.hasItemConformingToTypeIdentifier(UTType.url.identifier) {
                guard let url = await Self.loadURL(provider),
                      let safe = AhoiSystemAppGroup.acceptableWebURL(url) else { continue }
                let title = (item.attributedTitle ?? item.attributedContentText)?.string
                    .trimmingCharacters(in: .whitespacesAndNewlines)
                phase = .ready(url: safe, title: title.flatMap { $0.isEmpty ? nil : String($0.prefix(200)) })
                return
            }
        }
        phase = .noWebLink
    }

    func handOver() {
        guard case let .ready(url, _) = phase else { return }
        guard let containerURL else {
            phase = .failed(.unavailable)
            return
        }
        do {
            try AhoiShareInbox(containerURL: containerURL).enqueue(url)
            phase = .done(host: url.host() ?? url.absoluteString)
        } catch AhoiShareInbox.Failure.full {
            phase = .failed(.full)
        } catch {
            phase = .failed(.unavailable)
        }
    }

    private static func loadURL(_ provider: NSItemProvider) async -> URL? {
        await withCheckedContinuation { (continuation: CheckedContinuation<URL?, Never>) in
            _ = provider.loadObject(ofClass: URL.self) { url, _ in
                continuation.resume(returning: url)
            }
        }
    }
}
